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
#include <set>
#include <string>
#include <vector>

// Bringing a player's games over from NaGaa95's Vita3K-nx, which keeps its Vita
// file system in sdmc:/switch/vita3k/vita. Both are on the same card, so
// everything is moved (renamed), not copied: it takes no extra space and a
// moment. What Vista already has stays Vista's, and Vita3K-nx keeps its own
// settings, covers and caches (and lsfg/, which Vista reads from there).
// The player chooses game by game; what is not chosen stays in Vita3K-nx.

// One game's things that Vita3K-nx has and Vista lacks.
struct BringOverTitle {
    std::string id;
    fs::path sfo_dir; // a folder with its sce_sys/param.sfo and icon0.png (Vita3K-nx's or Vista's), or empty
    bool game = false; // ux0:app
    bool update = false; // ux0:patch
    bool addons = false; // ux0:addcont
    bool licences = false; // ux0:license
    bool save = false; // ux0:user/00/savedata
    int trophies = 0; // its trophy sets (by the NP communication IDs in its sce_sys/trophy)
};

struct BringOverPlan {
    std::vector<BringOverTitle> titles; // by title ID
    int data = 0; // ux0:data folders (ports and homebrew)
    int loose_trophies = 0; // trophy sets of no game on either side
    bool firmware = false; // only when Vista has none
    bool compiler = false; // likewise
    bool any() const { return !titles.empty() || data || loose_trophies || firmware || compiler; }
};

// What was chosen: everything but these.
struct BringOverChoice {
    std::set<std::string> left; // title IDs that stay in Vita3K-nx
    bool data = true; // ux0:data folders and the loose trophy sets
    bool firmware = true;
    bool compiler = true;
};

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
    bool copied = false; // the system software and compiler were copied: Vita3K-nx keeps games that need them
    int failed = 0; // could not be moved (the log names them)

    bool any() const {
        return games || updates || addons || licences || saves || trophies || data || firmware || compiler;
    }
};

// What would come over, game by game (nothing is moved).
BringOverPlan vita3k_nx_plan(const fs::path &vista_vita);

// What the move is doing, for the install screen.
enum class BringOverPhase {
    copying_system, // the system software, copied: Vita3K-nx keeps games that need it
    moving,
};

// Moves what was chosen; `phase` is told what is being done.
BringOverCounts vita3k_nx_move(const fs::path &vista_vita, const BringOverChoice &choice, const std::function<void(BringOverPhase)> &phase);
