// Vita3K emulator project
// Copyright (C) 2026 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// Dedicated top-of-heap 64 KiB page allocator for Switch32 so large allocations (>= 256 KiB)
// and GPU blocks (Deko3D, GuestMirror, Vulkan NVK, OpenGL) never fragment newlib's dlmalloc.

#pragma once

#include <cstddef>
#include <cstdint>

namespace horizon_heap {

struct HeapUse {
    std::size_t total = 0;
    std::size_t small_used = 0;
    std::size_t small_free = 0;
    std::size_t big_used = 0;
    std::size_t big_gpu = 0;
    std::size_t big_peak = 0;
    std::size_t held = 0;
    std::size_t free = 0;
    std::size_t largest = 0;
};

#if defined(__SWITCH__) && defined(VITA3K_SWITCH32)

HeapUse GetHeapUse();

/// Memory for a block the GPU will map (64 KiB pages, reusing GPU-held pages first).
void *AllocateForGpu(std::size_t size, std::size_t align);
/// Frees memory from AllocateForGpu. Returns true if the GPU still held the pages mapped
/// (they stay reserved for GPU blocks only until ReleaseHeldMemory finds them unmapped).
bool FreeFromGpu(void *memory);
/// Re-checks GPU-held pages and returns bytes released back to general use.
std::size_t ReleaseHeldMemory();
/// True if `memory` came from BigHeap.
bool IsBigAllocation(const void *memory);

#else

inline HeapUse GetHeapUse() {
    return {};
}

#endif

} // namespace horizon_heap
