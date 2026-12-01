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

#include "switch_bring_over.h"

#include <util/log.h>

#include <ctime>
#include <fstream>
#include <string>
#include <vector>

namespace {

const fs::path NX_ROOT = "sdmc:/switch/vita3k";
const fs::path NX_VITA = NX_ROOT / "vita";

std::vector<fs::path> children_of(const fs::path &dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (!fs::is_directory(dir, ec))
        return out;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (!name.empty() && name[0] != '.') // .DS_Store and the like stay
            out.push_back(it->path());
    }
    return out;
}

// Moves each entry of `from` that `to` lacks; a directory both have is entered
// `depth` more levels down (0: a folder Vista has is left alone, whole). Counts
// what was (or, dry, would be) moved; `failed` counts what could not be.
int move_missing(const fs::path &from, const fs::path &to, int depth, bool dry, int &failed) {
    int moved = 0;
    for (const fs::path &child : children_of(from)) {
        const fs::path target = to / child.filename();
        std::error_code ec;
        if (!fs::exists(target, ec)) {
            if (!dry) {
                fs::create_directories(to, ec);
                ec.clear();
                fs::rename(child, target, ec);
                if (ec) {
                    LOG_WARN("Bring over: could not move {} to {}: {}", child.string(), target.string(), ec.message());
                    failed++;
                    continue;
                }
            }
            moved++;
        } else if (depth > 0 && fs::is_directory(child, ec) && fs::is_directory(target, ec)) {
            moved += move_missing(child, target, depth - 1, dry, failed);
        }
    }
    return moved;
}

BringOverCounts run(const fs::path &vista_vita, bool dry, const std::function<void(const BringOverCounts &)> &step) {
    BringOverCounts c;
    const auto report = [&] {
        if (step)
            step(c);
    };
    std::error_code ec;
    if (!fs::is_directory(NX_VITA, ec))
        return c;

    // The system software first: a game started right after needs it. Only when
    // Vista has none (system_software_installed looks for vs0/app).
    if (!fs::is_directory(vista_vita / "vs0/app", ec) && fs::is_directory(NX_VITA / "vs0/app", ec)) {
        for (const char *partition : { "os0", "pd0", "sa0", "tm0", "vd0", "vs0" })
            move_missing(NX_VITA / partition, vista_vita / partition, 16, dry, c.failed);
        c.firmware = true;
        report();
    }
    const fs::path compiler = "ur0/data/libshacccg.suprx";
    if (!fs::exists(vista_vita / compiler, ec) && fs::is_regular_file(NX_VITA / compiler, ec)) {
        if (!dry) {
            fs::create_directories((vista_vita / compiler).parent_path(), ec);
            ec.clear();
            fs::rename(NX_VITA / compiler, vista_vita / compiler, ec);
        }
        if (ec) {
            LOG_WARN("Bring over: could not move the shader compiler: {}", ec.message());
            c.failed++;
        } else {
            c.compiler = true;
        }
        report();
    }

    c.games = move_missing(NX_VITA / "ux0/app", vista_vita / "ux0/app", 0, dry, c.failed);
    report();
    c.updates = move_missing(NX_VITA / "ux0/patch", vista_vita / "ux0/patch", 0, dry, c.failed);
    report();
    // An add-on folder per game, then one per add-on: a game both have gets the
    // add-ons Vista lacks.
    c.addons = move_missing(NX_VITA / "ux0/addcont", vista_vita / "ux0/addcont", 1, dry, c.failed);
    report();
    c.licences = move_missing(NX_VITA / "ux0/license", vista_vita / "ux0/license", 2, dry, c.failed);
    report();
    c.saves = move_missing(NX_VITA / "ux0/user/00/savedata", vista_vita / "ux0/user/00/savedata", 0, dry, c.failed);
    report();
    move_missing(NX_VITA / "ux0/user/00/trophy/conf", vista_vita / "ux0/user/00/trophy/conf", 0, dry, c.failed);
    c.trophies = move_missing(NX_VITA / "ux0/user/00/trophy/data", vista_vita / "ux0/user/00/trophy/data", 0, dry, c.failed);
    report();
    c.data = move_missing(NX_VITA / "ux0/data", vista_vita / "ux0/data", 0, dry, c.failed);
    report();
    return c;
}

} // namespace

BringOverCounts vita3k_nx_plan(const fs::path &vista_vita) {
    return run(vista_vita, true, nullptr);
}

BringOverCounts vita3k_nx_move(const fs::path &vista_vita, const std::function<void(const BringOverCounts &)> &step) {
    const BringOverCounts c = run(vista_vita, false, step);
    LOG_INFO("Bring over from Vita3K-nx: {} games, {} updates, {} add-ons, {} licences, {} saved data, {} trophy sets, {} ux0:data folders{}{}; {} not moved",
        c.games, c.updates, c.addons, c.licences, c.saves, c.trophies, c.data,
        c.firmware ? ", the system software" : "", c.compiler ? ", the shader compiler" : "", c.failed);
    if (c.any()) {
        // Vita3K-nx's library is emptier now: a note in its folder says where it all went.
        std::ofstream note(NX_ROOT / "Moved to Vista.txt", std::ios::app);
        const std::time_t now = std::time(nullptr);
        char when[32] = {};
        std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M", std::localtime(&now));
        note << when << ": Vista moved " << c.games << " games, " << c.updates << " updates, " << c.addons << " add-ons, "
             << c.licences << " licences, " << c.saves << " saved data, " << c.trophies << " trophy sets and " << c.data
             << " ux0:data folders" << (c.firmware ? ", the system software" : "") << (c.compiler ? ", the shader compiler" : "")
             << " from switch/vita3k/vita to switch/vista/vita.\n";
    }
    return c;
}
