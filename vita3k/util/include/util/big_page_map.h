// Vita3K emulator project
// Copyright (C) 2026 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// 64 KiB page map for top-down big & GPU allocations on Switch32 (util/horizon_big_heap).

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace horizon_heap {

/// A region of 64 KiB pages that starts at a fixed top and grows downwards. Page 0 is the topmost
/// one; an allocation covers pages [index - n + 1, index], and `index` (its lowest address) names
/// it. Free pages are merged by construction.
template <std::uint32_t Pages_>
class PageMap {
public:
    static constexpr std::size_t PageSize = 64 * 1024;
    static constexpr std::uint32_t MaxPages = Pages_;

    /// Who may use a free page: a page the GPU still had mapped when it was freed is held for the
    /// GPU's own allocations (the kernel refuses such memory for thread stacks and IPC buffers).
    enum class Page : std::uint8_t { Free, Used, GpuOnly };

    struct Entry {
        std::uint32_t pages = 0; ///< at both ends of an allocation
        std::uint32_t owner = 0;
        bool gpu = false;
    };

    void Start(std::uintptr_t top_) {
        top = top_;
    }
    [[nodiscard]] bool Started() const {
        return top != 0;
    }
    [[nodiscard]] std::uintptr_t Top() const {
        return top;
    }
    [[nodiscard]] std::uintptr_t Low() const {
        return top - static_cast<std::uintptr_t>(count) * PageSize;
    }
    [[nodiscard]] std::uint32_t Pages() const {
        return count;
    }
    [[nodiscard]] static std::uint32_t PagesFor(std::size_t bytes) {
        return static_cast<std::uint32_t>((bytes + PageSize - 1) / PageSize);
    }

    /// Adds pages below the region.
    void Grow(std::uint32_t pages) {
        for (std::uint32_t i = count; i < count + pages; ++i) {
            state[i] = Page::Free;
        }
        count += pages;
    }

    /// Free pages at the region's low edge (any thread's, not the GPU's).
    [[nodiscard]] std::uint32_t FreeAtLowEdge() const {
        std::uint32_t n = 0;
        while (n < count && state[count - 1 - n] == Page::Free) {
            ++n;
        }
        return n;
    }
    /// Takes free pages off the region's low edge.
    void Shrink(std::uint32_t pages) {
        count -= std::min(pages, FreeAtLowEdge());
    }

    /// Pages to add below so that a run of `pages` aligned to `align` fits at the low edge.
    [[nodiscard]] std::uint32_t MissingFor(std::uint32_t pages, std::size_t align, bool gpu) const {
        std::uint32_t edge = 0;
        while (edge < count && Usable(state[count - 1 - edge], gpu)) {
            ++edge;
        }
        const std::uint64_t wanted = static_cast<std::uint64_t>(count - edge) + pages;
        const std::uint64_t wanted_bytes = wanted * PageSize;
        if (wanted_bytes > top) {
            return MaxPages + 1;
        }
        const std::uint64_t mask = static_cast<std::uint64_t>(std::max(align, PageSize)) - 1;
        const std::uint64_t low = (static_cast<std::uint64_t>(top) - wanted_bytes) & ~mask;
        const std::uint64_t total = (static_cast<std::uint64_t>(top) - low) / PageSize;
        if (total > MaxPages) {
            return MaxPages + 1;
        }
        return total > count ? static_cast<std::uint32_t>(total - count) : 0;
    }

    /// A run of `pages` whose address is a multiple of `align`, from the top down; 0 without one.
    /// For the GPU, pages held for it come first: they are of no use to anything else.
    std::uintptr_t Take(std::uint32_t pages, std::size_t align, bool gpu, std::uint32_t owner) {
        if (pages == 0 || pages > count) {
            return 0;
        }
        std::int64_t index = gpu ? Find(pages, align, [](Page p) { return p == Page::GpuOnly; }) : -1;
        if (index < 0) {
            index = Find(pages, align, [gpu](Page p) { return Usable(p, gpu); });
        }
        if (index < 0) {
            return 0;
        }
        const auto low = static_cast<std::uint32_t>(index);
        const std::uint32_t high = low - pages + 1;
        std::fill(state.begin() + high, state.begin() + low + 1, Page::Used);
        entries[low] = entries[high] = Entry{ pages, owner, gpu };
        used += pages;
        peak = std::max(peak, used);
        if (gpu) {
            used_gpu += pages;
        }
        return top - static_cast<std::uintptr_t>(low + 1) * PageSize;
    }

    [[nodiscard]] bool Contains(std::uintptr_t address) const {
        return count != 0 && address >= Low() && address < top;
    }
    /// The size of the allocation at `address`, in bytes.
    [[nodiscard]] std::size_t SizeOf(std::uintptr_t address) const {
        return static_cast<std::size_t>(entries[IndexOf(address)].pages) * PageSize;
    }
    /// True if the allocation at `address` was requested for GPU use.
    [[nodiscard]] bool IsGpu(std::uintptr_t address) const {
        return entries[IndexOf(address)].gpu;
    }

    /// Frees the allocation at `address`: for anything, or (`held`) for the GPU alone until
    /// ReleaseHeld says otherwise.
    void Give(std::uintptr_t address, bool held) {
        const std::uint32_t low = IndexOf(address);
        const Entry entry = entries[low];
        const std::uint32_t high = low - entry.pages + 1;
        std::fill(state.begin() + high, state.begin() + low + 1, held ? Page::GpuOnly : Page::Free);
        entries[low] = entries[high] = Entry{};
        used -= entry.pages;
        if (entry.gpu) {
            used_gpu -= entry.pages;
        }
    }

    /// Goes over the stretches held for the GPU: `check(address, bytes, &released)` looks at the
    /// start of one and returns how many bytes its answer is for. Returns the bytes let go.
    template <typename Check>
    std::size_t ReleaseHeld(Check &&check) {
        std::size_t freed = 0;
        for (std::uint32_t i = count; i-- > 0;) {
            if (state[i] != Page::GpuOnly) {
                continue;
            }
            std::uint32_t end = i;
            while (end > 0 && state[end - 1] == Page::GpuOnly) {
                --end;
            }
            const std::uint32_t stretch = i - end + 1;
            bool released = false;
            const std::size_t answered = check(top - static_cast<std::uintptr_t>(i + 1) * PageSize,
                static_cast<std::size_t>(stretch) * PageSize, released);
            std::uint32_t pages = static_cast<std::uint32_t>(std::min<std::size_t>(answered / PageSize, stretch));
            if (pages == 0) {
                pages = 1;
                released = false;
            }
            if (released) {
                std::fill(state.begin() + (i - pages + 1), state.begin() + i + 1, Page::Free);
                freed += static_cast<std::size_t>(pages) * PageSize;
            }
            i -= pages - 1;
        }
        return freed;
    }

    struct Stats {
        std::size_t region = 0;
        std::size_t used = 0;
        std::size_t used_gpu = 0;
        std::size_t held = 0;
        std::size_t peak = 0;
        std::size_t largest = 0;
        std::size_t largest_gpu = 0;
        std::size_t edge = 0;
        std::size_t edge_gpu = 0;
    };
    [[nodiscard]] Stats GetStats() const {
        Stats s;
        std::uint32_t run = 0, run_gpu = 0, best = 0, best_gpu = 0, held = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            run = state[i] == Page::Free ? run + 1 : 0;
            run_gpu = state[i] != Page::Used ? run_gpu + 1 : 0;
            best = std::max(best, run);
            best_gpu = std::max(best_gpu, run_gpu);
            held += state[i] == Page::GpuOnly ? 1 : 0;
        }
        const auto bytes = [](std::uint32_t pages) {
            return static_cast<std::size_t>(pages) * PageSize;
        };
        s.region = bytes(count);
        s.used = bytes(used);
        s.used_gpu = bytes(used_gpu);
        s.held = bytes(held);
        s.peak = bytes(peak);
        s.largest = bytes(best);
        s.largest_gpu = bytes(best_gpu);
        s.edge = bytes(run);
        s.edge_gpu = bytes(run_gpu);
        return s;
    }

private:
    static bool Usable(Page page, bool gpu) {
        return page == Page::Free || (gpu && page == Page::GpuOnly);
    }

    [[nodiscard]] std::uint32_t IndexOf(std::uintptr_t address) const {
        return static_cast<std::uint32_t>((top - address) / PageSize) - 1;
    }

    template <typename Match>
    std::int64_t Find(std::uint32_t pages, std::size_t align, Match &&match) const {
        std::uint32_t run = 0;
        for (std::uint32_t i = 0; i < count;) {
            if (state[i] == Page::Used) {
                i += entries[i].pages;
                run = 0;
                continue;
            }
            run = match(state[i]) ? run + 1 : 0;
            if (run >= pages) {
                const std::uintptr_t address = top - static_cast<std::uintptr_t>(i + 1) * PageSize;
                if ((address & (align - 1)) == 0) {
                    return i;
                }
            }
            ++i;
        }
        return -1;
    }

    std::uintptr_t top = 0;
    std::uint32_t count = 0;
    std::uint32_t used = 0;
    std::uint32_t used_gpu = 0;
    std::uint32_t peak = 0;
    std::array<Page, MaxPages> state{};
    std::array<Entry, MaxPages> entries{};
};

/// Covers the full 1664 MiB vita32 heap region (26624 pages of 64 KiB) with margin up to 1.75 GiB.
using BigPageMap = PageMap<28672>;

} // namespace horizon_heap
