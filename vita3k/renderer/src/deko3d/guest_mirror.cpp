// Vita3K emulator project
// Copyright (C) 2026 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, write to the Free Software Foundation, Inc.,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

#include <renderer/deko3d/guest_mirror.h>
#include <renderer/deko3d/memory.h>

#include <mem/functions.h>
#include <mem/state.h>
#include <util/log.h>

#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>

#include <malloc.h>

namespace renderer::deko3d {

// writes after which a page is no longer protected
static constexpr uint8_t HOT_WRITES = 3;
// A write makes all the pages that were protected together writable.
static constexpr uint32_t PROTECTED_TOGETHER = 16;

enum PageState : uint8_t {
    Unknown,
    // since it was copied
    Written,
    Copying,
    // the same as guest memory, and protected
    Clean,
    // written so often that it is copied each time, without a protection
    Hot,
};

struct GuestMirror::Window {
    // also used by the threads that write
    struct Tracking {
        Tracking() {
            for (auto &offset : fault_offset)
                offset.store(PAGE_SIZE, std::memory_order_relaxed);
        }
        std::array<std::atomic<uint8_t>, PAGE_COUNT> state{};
        // exact byte offset within a page where a write fault landed, or PAGE_SIZE if none
        std::array<std::atomic<uint16_t>, PAGE_COUNT> fault_offset{};
    };
    using Page = std::array<uint8_t, PAGE_SIZE>;

    NvMap map{};
    uint8_t *memory = nullptr;
    std::shared_ptr<Tracking> tracking = std::make_shared<Tracking>();
    std::array<uint8_t, PAGE_COUNT> writes{};
    // of the pages that the GPU writes to: guest memory when it was last copied
    std::array<std::unique_ptr<Page>, PAGE_COUNT> copied;
    // byte span [gpu_begin, gpu_end) on each page that the GPU may have written
    std::array<uint16_t, PAGE_COUNT> gpu_begin{};
    std::array<uint16_t, PAGE_COUNT> gpu_end{};
};

// guest addresses are host addresses
static uint8_t *host(const Address address) {
    return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(address));
}

GuestMirror::GuestMirror() = default;
GuestMirror::~GuestMirror() = default;

bool GuestMirror::init(const DkDevice device) {
    address_space = dkDeviceGetAddrSpace(device);
    const Result result = nvAddressSpaceAlloc(address_space, false, SIZE, &addresses);
    if (R_FAILED(result)) {
        LOG_WARN("No GPU addresses for the copy of guest memory (0x{:X})", result);
        addresses = 0;
    }
    return addresses != 0;
}

void GuestMirror::destroy() {
    for (uint32_t index = 0; index < windows.size(); index++)
        destroy_window(index);
    no_memory.fill(false);
    if (addresses)
        nvAddressSpaceFree(address_space, addresses, SIZE);
    addresses = 0;
}

bool GuestMirror::create_window(const uint32_t index) {
    if (no_memory[index])
        return false;

    auto window = std::make_unique<Window>();
    window->memory = static_cast<uint8_t *>(memalign(std::max<size_t>(PAGE_SIZE, address_space->page_size), WINDOW_SIZE));
    Result result = window->memory ? 0 : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    if (R_SUCCEEDED(result))
        result = nvMapCreate(&window->map, window->memory, WINDOW_SIZE, address_space->page_size, NvKind_Pitch, false);
    if (R_SUCCEEDED(result)) {
        result = nvAddressSpaceMapFixed(address_space, nvMapGetHandle(&window->map), true, NvKind_Pitch, addresses + index * WINDOW_SIZE);
        if (R_FAILED(result))
            nvMapClose(&window->map);
    }
    if (R_FAILED(result)) {
        LOG_ERROR("No copy of guest memory at {} (0x{:X}): it is copied for each draw", log_hex(BASE + index * WINDOW_SIZE), result);
        if (window->memory)
            free_gpu_pages(window->memory, WINDOW_SIZE);
        no_memory[index] = true;
        return false;
    }
    windows[index] = std::move(window);
    return true;
}

void GuestMirror::destroy_window(const uint32_t index) {
    if (!windows[index])
        return;
    nvAddressSpaceUnmap(address_space, addresses + index * WINDOW_SIZE);
    nvMapClose(&windows[index]->map);
    free_gpu_pages(windows[index]->memory, WINDOW_SIZE);
    windows[index].reset();
}

DkGpuAddr GuestMirror::find(const Address address, const uint32_t size) {
    if (!addresses || !contains(address, size))
        return 0;
    const uint32_t offset = address - BASE;
    for (uint32_t index = offset / WINDOW_SIZE; index <= (offset + size - 1) / WINDOW_SIZE; index++) {
        if (!windows[index] && !create_window(index))
            return 0;
    }
    return addresses + offset;
}

void GuestMirror::copy(Window &window, const Address begin, const Address end) {
    const uint32_t offset = (begin - BASE) % WINDOW_SIZE;
    const uint32_t page = offset / PAGE_SIZE;
    const uint32_t page_off = offset % PAGE_SIZE;
    const uint8_t *const source = host(begin);
    uint8_t *const destination = window.memory + offset;
    const uint32_t size = end - begin;
    Window::Page *const copied = window.copied[page].get();
    if (!copied) {
        memcpy(destination, source, size);
        return;
    }

    const uint32_t g_lo = window.gpu_begin[page];
    const uint32_t g_hi = window.gpu_end[page];
    const uint32_t r_lo = page_off;
    const uint32_t r_hi = page_off + size;
    const uint32_t ov_lo = std::max(r_lo, g_lo);
    const uint32_t ov_hi = std::min(r_hi, g_hi);
    uint8_t *const before = copied->data() + page_off;

    // Check whether the CPU wrote into the GPU-written span [g_lo, g_hi) on this page.
    bool cpu_overwrote_gpu = false;
    if (ov_lo < ov_hi) {
        const uint16_t fault = window.tracking->fault_offset[page].exchange(PAGE_SIZE, std::memory_order_relaxed);
        if (memcmp(copied->data() + ov_lo, host(begin - page_off + ov_lo), ov_hi - ov_lo) != 0)
            cpu_overwrote_gpu = true;
        else if (fault >= ov_lo && fault < ov_hi)
            cpu_overwrote_gpu = true;
    }

    if (cpu_overwrote_gpu) {
        // The CPU overwrote memory that previously held GPU shader stores (e.g. a reused
        // heap allocation or memset). Copy the entire range from guest RAM so chunks whose
        // new bytes happen to match the pre-store snapshot do not keep stale GPU output.
        memcpy(destination, source, size);
        if (r_lo <= g_lo && r_hi >= g_hi) {
            window.copied[page].reset();
            window.gpu_begin[page] = 0;
            window.gpu_end[page] = 0;
        } else {
            memcpy(before, source, size);
        }
        return;
    }

    // The GPU-written span [g_lo, g_hi) was not touched by the CPU: copy only the bytes
    // outside it and keep the GPU's output intact.
    if (r_lo < g_lo) {
        const uint32_t part = std::min(r_hi, g_lo) - r_lo;
        memcpy(before, source, part);
        memcpy(destination, source, part);
    }
    if (r_hi > g_hi) {
        const uint32_t start = std::max(r_lo, g_hi) - r_lo;
        const uint32_t part = size - start;
        memcpy(before + start, source + start, part);
        memcpy(destination + start, source + start, part);
    }
}

void GuestMirror::update_window(MemState &mem, Window &window, const Address begin, const Address end) {
    const Address window_begin = begin - (begin - BASE) % WINDOW_SIZE;
    const uint32_t first_page = (begin - window_begin) / PAGE_SIZE;
    const uint32_t last_page = (end - 1 - window_begin) / PAGE_SIZE;
    auto &states = window.tracking->state;

    // protected before they are copied, so that a write during the copy is not missed
    uint32_t protected_begin = 0;
    uint32_t protected_count = 0;
    const auto protect = [&]() {
        if (protected_count == 0)
            return;
        add_protect(mem, window_begin + protected_begin * PAGE_SIZE, protected_count * PAGE_SIZE, MemPerm::ReadOnly,
            [tracking = window.tracking, from = protected_begin, to = protected_begin + protected_count, window_begin](Address addr, bool) {
                if (addr >= window_begin + from * PAGE_SIZE && addr < window_begin + to * PAGE_SIZE) {
                    const uint32_t hit_page = (addr - window_begin) / PAGE_SIZE;
                    tracking->fault_offset[hit_page].store(static_cast<uint16_t>(addr & (PAGE_SIZE - 1)), std::memory_order_relaxed);
                }
                for (uint32_t page = from; page < to; page++)
                    tracking->state[page].store(Written, std::memory_order_relaxed);
                return true;
            });
        protected_count = 0;
    };
    for (uint32_t page = first_page; page <= last_page; page++) {
        const uint8_t state = states[page].load(std::memory_order_relaxed);
        if (state == Clean || state == Hot) {
            protect();
            continue;
        }
        if (state == Written && !window.copied[page] && ++window.writes[page] >= HOT_WRITES) {
            states[page].store(Hot, std::memory_order_relaxed);
            protect();
            continue;
        }
        states[page].store(Copying, std::memory_order_relaxed);
        if (window.copied[page]) {
            // Protect GPU-written pages individually so a CPU write to another page
            // in the same 64 KiB group does not falsely fault this page.
            protect();
            protected_begin = page;
            protected_count = 1;
            protect();
            continue;
        }
        if (page % PROTECTED_TOGETHER == 0)
            protect();
        if (protected_count++ == 0)
            protected_begin = page;
    }
    protect();

    for (uint32_t page = first_page; page <= last_page; page++) {
        uint8_t state = states[page].load(std::memory_order_relaxed);
        if (state == Clean)
            continue;
        const Address page_begin = window_begin + page * PAGE_SIZE;
        if (state == Hot) {
            copy(window, std::max(begin, page_begin), std::min(end, page_begin + PAGE_SIZE));
            continue;
        }
        copy(window, page_begin, page_begin + PAGE_SIZE);
        state = Copying;
        states[page].compare_exchange_strong(state, Clean, std::memory_order_relaxed);
    }
}

bool GuestMirror::is_current(const Address address, const uint32_t size) const {
    if (!contains(address, size))
        return false;
    const uint32_t offset = address - BASE;
    const Window *const window = windows[offset / WINDOW_SIZE].get();
    const uint32_t end = offset % WINDOW_SIZE + size;
    if (!window || end > WINDOW_SIZE)
        return false;
    const auto &states = window->tracking->state;
    for (uint32_t page = offset % WINDOW_SIZE / PAGE_SIZE; page <= (end - 1) / PAGE_SIZE; page++) {
        if (states[page].load(std::memory_order_relaxed) != Clean)
            return false;
    }
    return true;
}

bool GuestMirror::is_hot(const Address address, const uint32_t size) {
    if (!contains(address, size))
        return false;
    bool hot = false;
    const Address end = address + size;
    for (Address begin = address; begin < end;) {
        const uint32_t offset = begin - BASE;
        const uint32_t index = offset / WINDOW_SIZE;
        const Address window_begin = BASE + index * WINDOW_SIZE;
        const Address part_end = std::min(end, window_begin + WINDOW_SIZE);
        if (Window *const window = windows[index].get()) {
            const uint32_t first_page = (begin - window_begin) / PAGE_SIZE;
            const uint32_t last_page = (part_end - 1 - window_begin) / PAGE_SIZE;
            auto &states = window->tracking->state;
            for (uint32_t page = first_page; page <= last_page; page++) {
                // Pages written by GPU shader stores live in the mirror, not guest RAM.
                if (window->copied[page])
                    return false;
                const uint8_t state = states[page].load(std::memory_order_relaxed);
                if (state == Hot) {
                    hot = true;
                } else if (state == Written && window->writes[page] + 1 >= HOT_WRITES) {
                    window->writes[page]++;
                    states[page].store(Hot, std::memory_order_relaxed);
                    hot = true;
                }
            }
        }
        begin = part_end;
    }
    return hot;
}

void GuestMirror::update(MemState &mem, const Address address, const uint32_t size) {
    if (!contains(address, size))
        return;
    const Address end = address + size;
    for (Address begin = address; begin < end;) {
        const Address part_end = std::min(end, begin - (begin - BASE) % WINDOW_SIZE + WINDOW_SIZE);
        if (Window *const window = windows[(begin - BASE) / WINDOW_SIZE].get())
            update_window(mem, *window, begin, part_end);
        begin = part_end;
    }
}

void GuestMirror::keep_gpu_writes(MemState &mem, const Address address, const uint32_t size) {
    if (!contains(address, size))
        return;
    const Address end = address + size;
    for (Address page_addr = address & ~(PAGE_SIZE - 1); page_addr < end; page_addr += PAGE_SIZE) {
        Window *const window = windows[(page_addr - BASE) / WINDOW_SIZE].get();
        if (!window)
            continue;
        const uint32_t offset = (page_addr - BASE) % WINDOW_SIZE;
        const uint32_t page = offset / PAGE_SIZE;
        const uint16_t lo = static_cast<uint16_t>(page_addr < address ? address - page_addr : 0);
        const uint16_t hi = static_cast<uint16_t>(end < page_addr + PAGE_SIZE ? end - page_addr : PAGE_SIZE);
        auto &copied = window->copied[page];
        auto &states = window->tracking->state;
        if (copied && states[page].load(std::memory_order_relaxed) != Clean) {
            window->writes[page] = 0;
            if (states[page].load(std::memory_order_relaxed) == Hot)
                states[page].store(Written, std::memory_order_relaxed);
            update_window(mem, *window, page_addr, page_addr + PAGE_SIZE);
        }
        if (!copied) {
            window->writes[page] = 0;
            copied = std::make_unique<Window::Page>();
            if (states[page].load(std::memory_order_relaxed) != Clean) {
                // Re-arm individual 4 KiB protection if this page was Hot or Written, so a
                // future CPU overwrite (including memset(0)) traps cleanly instead of silently
                // matching the snapshot without faulting.
                window->tracking->fault_offset[page].store(PAGE_SIZE, std::memory_order_relaxed);
                states[page].store(Copying, std::memory_order_relaxed);
                add_protect(mem, page_addr, PAGE_SIZE, MemPerm::ReadOnly,
                    [tracking = window->tracking, page, page_addr](Address addr, bool) {
                        if (addr >= page_addr && addr < page_addr + PAGE_SIZE)
                            tracking->fault_offset[page].store(static_cast<uint16_t>(addr - page_addr), std::memory_order_relaxed);
                        tracking->state[page].store(Written, std::memory_order_relaxed);
                        return true;
                    });
                memcpy(copied->data(), host(page_addr), PAGE_SIZE);
                memcpy(window->memory + offset, copied->data(), PAGE_SIZE);
                uint8_t expected = Copying;
                states[page].compare_exchange_strong(expected, Clean, std::memory_order_relaxed);
            } else {
                memcpy(copied->data(), host(page_addr), PAGE_SIZE);
            }
            window->gpu_begin[page] = lo;
            window->gpu_end[page] = hi;
        } else {
            window->gpu_begin[page] = std::min(window->gpu_begin[page], lo);
            window->gpu_end[page] = std::max(window->gpu_end[page], hi);
        }
    }
}

void GuestMirror::forget(const Address address, const uint32_t size) {
    if (!contains(address, size))
        return;
    const Address end = address + size;
    for (Address page = address & ~(PAGE_SIZE - 1); page < end; page += PAGE_SIZE) {
        if (Window *const window = windows[(page - BASE) / WINDOW_SIZE].get()) {
            const uint32_t page_index = (page - BASE) % WINDOW_SIZE / PAGE_SIZE;
            window->tracking->state[page_index].store(Unknown, std::memory_order_relaxed);
            window->tracking->fault_offset[page_index].store(PAGE_SIZE, std::memory_order_relaxed);
            window->writes[page_index] = 0;
            window->copied[page_index].reset();
            window->gpu_begin[page_index] = 0;
            window->gpu_end[page_index] = 0;
        }
    }
    for (uint32_t index = (address - BASE) / WINDOW_SIZE; index <= (end - 1 - BASE) / WINDOW_SIZE; index++) {
        no_memory[index] = false;
        if (windows[index] && std::ranges::all_of(windows[index]->tracking->state, [](const auto &state) { return state.load(std::memory_order_relaxed) == Unknown; }))
            destroy_window(index);
    }
}


} // namespace renderer::deko3d
