// Vita3K emulator project
// Copyright (C) 2026 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// Top-down 64 KiB page allocator carved off fake_heap_end on Switch32. Keeps large buffers
// (>= 256 KiB) and GPU allocations (Deko3D, GuestMirror, Vulkan NVK, OpenGL nvc0) completely
// separate from newlib's dlmalloc so small allocations never fragment contiguous GPU blocks.

#if defined(__SWITCH__) && defined(VITA3K_SWITCH32)

#include <util/big_page_map.h>
#include <util/horizon_big_heap.h>
#include <util/horizon_big_heap_wrap.h>

#include <algorithm>
#include <atomic>
#include <malloc.h>
#include <reent.h>
#include <switch.h>
#include <unistd.h>

extern "C" {
extern char *fake_heap_start;
extern char *fake_heap_end;
void __malloc_lock(struct _reent *);
void __malloc_unlock(struct _reent *);
void _start();
}

namespace horizon_heap {

namespace {

constexpr std::size_t MiB = 1024 * 1024;
/// Headroom always left for newlib's dlmalloc below BigHeap's low edge.
constexpr std::size_t SmallRoom = 16 * MiB;
/// Free pages at BigHeap's low edge before giving surplus back to dlmalloc.
constexpr std::size_t GiveBackAbove = 64 * MiB;
constexpr std::size_t KeepAtEdge = 32 * MiB;

// constinit: allocations arrive before C++ static constructors run.
constinit Mutex g_lock{};
constinit BigPageMap g_map{};
std::atomic<std::uintptr_t> g_low{ 0 };
std::uintptr_t g_top{};

class Locked {
public:
    Locked() {
        mutexLock(&g_lock);
    }
    ~Locked() {
        mutexUnlock(&g_lock);
    }
};

class MallocStopped {
public:
    MallocStopped() {
        __malloc_lock(_REENT);
    }
    ~MallocStopped() {
        __malloc_unlock(_REENT);
    }
};

void MoveHeapEnd() {
    g_low.store(g_map.Low(), std::memory_order_release);
    fake_heap_end = reinterpret_cast<char *>(g_map.Low());
}

bool GrowLocked(std::uint32_t pages) {
    if (g_map.Pages() + pages > BigPageMap::MaxPages) {
        return false;
    }
    const MallocStopped stopped;
    const auto brk = reinterpret_cast<std::uintptr_t>(sbrk(0));
    const std::size_t bytes = static_cast<std::size_t>(pages) * BigPageMap::PageSize;
    if (brk == static_cast<std::uintptr_t>(-1) || g_map.Low() < bytes
        || g_map.Low() - bytes < brk + SmallRoom) {
        return false;
    }
    g_map.Grow(pages);
    MoveHeapEnd();
    return true;
}

void ShrinkLocked(std::size_t keep) {
    const std::uint32_t edge = g_map.FreeAtLowEdge();
    const std::uint32_t kept = BigPageMap::PagesFor(keep);
    if (edge <= kept) {
        return;
    }
    const MallocStopped stopped;
    g_map.Shrink(edge - kept);
    MoveHeapEnd();
}

/// Checks whether [at, at + bytes) has neither GPU device mappings nor uncached attributes left
/// (re-caching any uncached span it finds).
std::size_t CheckHeld(std::uintptr_t at, std::size_t bytes, bool &released) {
    std::size_t done = 0;
    while (done < bytes) {
        MemoryInfo info{};
        u32 page_info{};
        if (R_FAILED(svcQueryMemory(&info, &page_info, at + done)) || info.size == 0) {
            break;
        }
        const std::size_t size = static_cast<std::size_t>(
            std::min<u64>(info.addr + info.size - (at + done), bytes - done));
        const bool cached = !(info.attr & MemAttr_IsUncached)
            || R_SUCCEEDED(svcSetMemoryAttribute(reinterpret_cast<void *>(at + done), size,
                MemAttr_IsUncached, 0));
        const bool free = cached && !(info.attr & MemAttr_IsDeviceMapped);
        if (done == 0) {
            released = free;
        } else if (free != released) {
            break;
        }
        done += size;
    }
    if (done == 0) {
        released = false;
        return bytes;
    }
    return done;
}

void *AllocateInternal(std::size_t size, std::size_t align, bool gpu, std::uint32_t owner) {
    if (size == 0 || size > std::size_t{ BigPageMap::MaxPages } * BigPageMap::PageSize
        || (align & (align - 1)) != 0) {
        return nullptr;
    }
    align = std::max(align, BigPageMap::PageSize);
    const std::uint32_t pages = BigPageMap::PagesFor(size);
    const Locked lock;
    if (!g_map.Started()) {
        g_top = reinterpret_cast<std::uintptr_t>(fake_heap_end) & ~(BigPageMap::PageSize - 1);
        g_map.Start(g_top);
    }
    std::uintptr_t at = g_map.Take(pages, align, gpu, owner);
    if (at == 0) {
        if (!gpu) {
            // Re-check any GPU-held pages that have since been unmapped by nvdrv.
            g_map.ReleaseHeld(&CheckHeld);
            at = g_map.Take(pages, align, false, owner);
        }
        if (at == 0) {
            const std::uint32_t missing = g_map.MissingFor(pages, align, gpu);
            bool grown = GrowLocked(missing);
            if (!grown) {
                malloc_trim(0);
                grown = GrowLocked(missing);
            }
            if (grown) {
                at = g_map.Take(pages, align, gpu, owner);
            }
        }
    }
    return reinterpret_cast<void *>(at);
}

} // namespace

namespace BigHeap {

bool Owns(const void *memory) {
    const std::uintptr_t low = g_low.load(std::memory_order_acquire);
    const auto address = reinterpret_cast<std::uintptr_t>(memory);
    return low != 0 && address >= low && address < g_top;
}

void *Allocate(std::size_t size, std::size_t align, void *caller) {
    const auto base = reinterpret_cast<std::uintptr_t>(&_start);
    const auto offset = caller ? static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(caller) - base) : 0u;
    return AllocateInternal(size, align, false, offset);
}

void *AllocateGpuAligned(std::size_t size, std::size_t align) {
    return AllocateInternal(size, align, true, 0);
}

void Free(void *memory) {
    const auto address = reinterpret_cast<std::uintptr_t>(memory);
    const Locked lock;
    bool held = false;
    if (g_map.IsGpu(address)) {
        bool released = false;
        const std::size_t size = g_map.SizeOf(address);
        held = CheckHeld(address, size, released) < size || !released;
    }
    g_map.Give(address, held);
    if (!held && static_cast<std::size_t>(g_map.FreeAtLowEdge()) * BigPageMap::PageSize >= GiveBackAbove) {
        ShrinkLocked(KeepAtEdge);
    }
}

std::size_t SizeOf(const void *memory) {
    const Locked lock;
    return g_map.SizeOf(reinterpret_cast<std::uintptr_t>(memory));
}

bool MakeRoomForSmall() {
    const Locked lock;
    if (g_map.FreeAtLowEdge() == 0) {
        g_map.ReleaseHeld(&CheckHeld);
    }
    if (g_map.FreeAtLowEdge() == 0) {
        return false;
    }
    ShrinkLocked(0);
    return true;
}

} // namespace BigHeap

bool IsBigAllocation(const void *memory) {
    return BigHeap::Owns(memory);
}

void *AllocateForGpu(std::size_t size, std::size_t align) {
    return AllocateInternal(size, align, true, 0);
}

bool FreeFromGpu(void *memory) {
    const auto address = reinterpret_cast<std::uintptr_t>(memory);
    const Locked lock;
    bool released = false;
    const std::size_t size = g_map.SizeOf(address);
    const bool held = CheckHeld(address, size, released) < size || !released;
    g_map.Give(address, held);
    if (!held && static_cast<std::size_t>(g_map.FreeAtLowEdge()) * BigPageMap::PageSize >= GiveBackAbove) {
        ShrinkLocked(KeepAtEdge);
    }
    return held;
}

std::size_t ReleaseHeldMemory() {
    const Locked lock;
    return g_map.ReleaseHeld(&CheckHeld);
}

HeapUse GetHeapUse() {
    HeapUse use;
    const struct mallinfo info = mallinfo();
    use.small_used = static_cast<std::size_t>(info.uordblks);
    use.small_free = static_cast<std::size_t>(info.fordblks);
    const Locked lock;
    const auto brk = reinterpret_cast<std::uintptr_t>(sbrk(0));
    const auto end = reinterpret_cast<std::uintptr_t>(fake_heap_end);
    const std::size_t room = end > brk ? end - brk : 0;
    const BigPageMap::Stats big = g_map.GetStats();
    use.total = (g_map.Started() ? g_top : end) - reinterpret_cast<std::uintptr_t>(fake_heap_start);
    use.big_used = big.used;
    use.big_gpu = big.used_gpu;
    use.big_peak = big.peak;
    use.held = big.held;
    use.free = use.small_free + room + (big.region - big.used);
    use.largest = std::max(big.largest_gpu, big.edge_gpu + (room > SmallRoom ? room - SmallRoom : 0));
    return use;
}

} // namespace horizon_heap

#endif // defined(__SWITCH__) && defined(VITA3K_SWITCH32)
