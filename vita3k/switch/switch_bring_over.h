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

#include <util/fs.h>

#include <functional>

// Bringing a player's games over from NaGaa95's Vita3K-nx, which keeps its Vita
// file system in sdmc:/switch/vita3k/vita. Both are on the same card, so
// everything is moved (renamed), not copied: it takes no extra space and a
// moment. What Vista already has stays Vista's, and Vita3K-nx keeps its own
// settings, covers and caches (and lsfg/, which Vista reads from there).
struct BringOverCounts {
    int games = 0;
    int updates = 0;
    int addons = 0;
    int licences = 0;
    int saves = 0;
    int trophies = 0;
    int data = 0; // ux0:data folders (homebrew and ports)
    bool firmware = false; // only when Vista has none
    bool compiler = false; // likewise
    int failed = 0; // could not be moved (the log names them)

    bool any() const {
        return games || updates || addons || licences || saves || trophies || data || firmware || compiler;
    }
};

// What would come over (nothing is moved).
BringOverCounts vita3k_nx_plan(const fs::path &vista_vita);

// Moves it. `step` is called as each kind is done, with the counts so far.
BringOverCounts vita3k_nx_move(const fs::path &vista_vita, const std::function<void(const BringOverCounts &)> &step);
