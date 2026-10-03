// Vita3K emulator project
// Copyright (C) 2025 Vita3K team
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Do not include <switch.h> here: its Mutex and Semaphore names collide with
// Vita3K kernel types. The implementation owns the libnx dependency.
#ifdef __SWITCH__
void switch_pin_to_app_cores(const char *what);
// Honour a guest thread's CPU affinity. The Vita's three user cores live in
// bits 16..18 of the mask and map one to one onto the application cores here.
// A game that deliberately pins two threads to one core is relying on them
// never running at the same instant; ignoring that invents concurrency the
// game was never written for. A default or fully open mask changes nothing.
void switch_apply_guest_thread_affinity(int32_t affinity_mask);

// Places a light, periodic, latency-sensitive thread on the core Horizon keeps for
// the OS, when the running NPDM grants it. Never use it for sustained or spinning
// work: starving core 3 hard-locks the console. Falls back to the app cores.
bool switch_pin_to_helper_core(const char *what, int32_t helper_priority);
// Widens a background worker to all four cores so it can absorb the helper
// core's slack, without pinning it there. Its tenants keep a higher priority,
// so this never delays vblank or audio.
void switch_allow_helper_core(const char *what);
// For emulator threads the guest treats as hardware (render, display queue,
// fence processing). Raises them above the guest priority band so busy guest
// threads cannot starve the very work they are waiting on.
void switch_pin_to_hardware_priority(const char *what, int32_t helper_priority);
// Applies a guest thread's Vita priority to the calling Horizon thread. Without
// it every guest thread runs at the process default, level with the render and
// audio threads, so a busy game can hold off the 5 ms audio deadline and the
// game's own priority ordering is ignored entirely.
void switch_apply_guest_thread_priority(int vita_priority);
// The Horizon priority a Vita priority maps to, or -1 if it is not a user
// priority. Horizon schedules strictly by priority, so on the three cores the
// guest gets, a spinning thread starves every lower-priority one outright.
int switch_mapped_guest_priority(int vita_priority);

// CPU time per thread, for the periodic performance line in the log. A thread
// registers itself under a name (again to rename itself) and unregisters before
// it exits; a thread that exits without unregistering is dropped when its
// handle stops answering.
void switch_perf_register(const char *name);
void switch_perf_unregister();
// The registered threads' CPU use since the previous call, busiest first, as
// "name 12%" items (at most max_items; the rest summed as "others"), over a
// window of window_ticks system ticks. *listed_ticks gets the ticks they used.
std::string switch_perf_thread_report(uint64_t window_ticks, size_t max_items, uint64_t *listed_ticks);
// The busiest registered thread in the last report other than `exclude` (a
// handle, 0 for none): its handle, name and CPU ticks in that window. False if
// none ran.
bool switch_perf_busiest_thread(uint32_t &handle, std::string &name, uint64_t &ticks, uint32_t exclude = 0);
// A registered thread's handle by name (the first with that name).
bool switch_perf_find_thread(const char *name, uint32_t &handle);
// Import calls per guest thread, for the performance line: counted on every
// call (lock-free) and taken, with the counts reset, by the report.
struct SwitchImportCount {
    uint32_t nid;
    int32_t thread_id;
    uint32_t count;
};
void switch_perf_count_import(uint32_t nid, int32_t thread_id);
std::vector<SwitchImportCount> switch_perf_take_import_counts();

// Holds Horizon's FastLoad boost for a phase that is CPU bound and draws
// nothing. It raises the CPU clock and drops the GPU to its minimum, so it must
// never cover a phase that renders the game.
class SwitchCpuBoost {
public:
    explicit SwitchCpuBoost(const char *what);
    ~SwitchCpuBoost();
    SwitchCpuBoost(const SwitchCpuBoost &) = delete;
    SwitchCpuBoost &operator=(const SwitchCpuBoost &) = delete;

private:
    bool m_held = false;
};
#else
inline void switch_pin_to_app_cores(const char *) {}
inline void switch_apply_guest_thread_affinity(int32_t) {}
inline bool switch_pin_to_helper_core(const char *, int32_t) { return false; }
inline void switch_allow_helper_core(const char *) {}
inline void switch_pin_to_hardware_priority(const char *, int32_t) {}
inline void switch_apply_guest_thread_priority(int) {}
inline int switch_mapped_guest_priority(int) { return -1; }
inline void switch_perf_register(const char *) {}
inline void switch_perf_unregister() {}
inline void switch_perf_count_import(uint32_t, int32_t) {}

class SwitchCpuBoost {
public:
    explicit SwitchCpuBoost(const char *) {}
};
#endif
