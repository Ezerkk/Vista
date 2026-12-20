// Vita3K emulator project
// Copyright (C) 2026 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// Internal interface between private_heap.cpp (--wrap=malloc/memalign/free) and horizon_big_heap.cpp.

#pragma once

#include <cstddef>

namespace horizon_heap::BigHeap {

/// Smallest allocation routed out of newlib's dlmalloc into BigHeap (256 KiB).
constexpr std::size_t MinSize = 256 * 1024;

bool Owns(const void *memory);
void *Allocate(std::size_t size, std::size_t align, void *caller);
void *AllocateGpuAligned(std::size_t size, std::size_t align);
void Free(void *memory);
std::size_t SizeOf(const void *memory);
/// Called when dlmalloc has no room left: returns free pages at BigHeap's low edge to dlmalloc.
bool MakeRoomForSmall();

} // namespace horizon_heap::BigHeap
