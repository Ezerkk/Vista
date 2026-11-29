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

#pragma once

// The 32-bit build's start-up support (switch32_support.c).

#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

// What __appInit brought up (Result codes; 0 = success).
typedef struct {
    bool window_reserved;
    Result applet, hid, time, fs, sdmc;
} Switch32InitResults;

extern Switch32InitResults g_switch32_init;

// Appends one line to sd:/switch/vista/boot.log.
void switch32_boot_note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Arms (1, from the main thread) or disarms (0) the start-up watchdog: while
// armed, 5 s without a boot note writes where the main thread is to boot.log.
void switch32_boot_watch(int on);

// 1: the icon's NRO carries another build and the override was removed, so
// a restart runs the launcher. 0: nothing to do.
int switch32_update_from_nro(void);

// A HOME menu shortcut's game (its title id), from the shortcut's .cfg. 0: this
// process is one; -1: it is not.
int switch32_shortcut_title(char *out, size_t cap);

// This core as the ExeFS override of forwarder title `tid` (from this icon's
// own override). 0: written.
int switch32_install_core_for(uint64_t tid);

// Opens the GPU's service (nvdrv) for the process, trying again for up to 5 s:
// right after the previous Vista process it may not open yet, and Mesa (OpenGL
// and NVK) gives up at once. The service stays open; Mesa's own opening then
// finds it open. 0: open.
int switch32_gpu_open(void);

#ifdef __cplusplus
}
#endif
