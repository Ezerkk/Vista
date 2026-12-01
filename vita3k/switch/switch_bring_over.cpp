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

#include <algorithm>
#include <ctime>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

const fs::path NX_ROOT = "sdmc:/switch/vita3k";
const fs::path NX_VITA = NX_ROOT / "vita";
const char *const SYSTEM_PARTITIONS[] = { "os0", "pd0", "sa0", "tm0", "vd0", "vs0" };
const fs::path COMPILER = "ur0/data/libshacccg.suprx";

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

bool is_dir(const fs::path &path) {
    std::error_code ec;
    return fs::is_directory(path, ec);
}

bool present(const fs::path &path) {
    std::error_code ec;
    return fs::exists(path, ec);
}

// Whether `to` lacks anything of `from`: all of it, or (`depth` levels down,
// in a folder both have) one of its entries.
bool lacks(const fs::path &from, const fs::path &to, int depth) {
    if (!present(to))
        return true;
    if (depth <= 0 || !is_dir(from) || !is_dir(to))
        return false;
    for (const fs::path &child : children_of(from))
        if (lacks(child, to / child.filename(), depth - 1))
            return true;
    return false;
}

// Whether an entry stays in Vita3K-nx, by its name (a title ID, or a trophy set's ID).
using LeftFn = std::function<bool(const std::string &)>;

// Moves each entry of `from` that `to` lacks; a directory both have is entered
// `depth` more levels down (0: a folder Vista has is left alone, whole). The
// names `id_level` levels down are titles' (or trophy sets'): those `left`
// keeps are not moved, and a folder holding some (id_level above 0) is not
// moved whole but entered. Counts what was (or, dry, would be) moved; `failed`
// counts what could not be.
int move_missing(const fs::path &from, const fs::path &to, int depth, bool dry, int &failed, const LeftFn &left = {}, int id_level = -1) {
    int moved = 0;
    for (const fs::path &child : children_of(from)) {
        const std::string name = child.filename().string();
        if (id_level == 0 && left && left(name))
            continue;
        const fs::path target = to / child.filename();
        std::error_code ec;
        if (!present(target)) {
            if (id_level > 0 && left && is_dir(child)) {
                // Not whole: what stays is somewhere inside.
                if (!dry)
                    fs::create_directories(target, ec);
                moved += move_missing(child, target, depth - 1, dry, failed, left, id_level - 1);
                continue;
            }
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
        } else if (depth > 0 && is_dir(child) && is_dir(target)) {
            moved += move_missing(child, target, depth - 1, dry, failed, left, id_level - 1);
        }
    }
    return moved;
}

// Copies the files of `from` that `to` lacks (the system software, when
// Vita3K-nx keeps games that need it). False when one could not be copied.
bool copy_missing(const fs::path &from, const fs::path &to, int &failed) {
    std::error_code ec;
    if (is_dir(from)) {
        fs::create_directories(to, ec);
        bool ok = true;
        for (const fs::path &child : children_of(from))
            ok = copy_missing(child, to / child.filename(), failed) && ok;
        return ok;
    }
    if (present(to))
        return true;
    if (!fs::copy_file(from, to, ec) || ec) {
        LOG_WARN("Bring over: could not copy {} to {}: {}", from.string(), to.string(), ec.message());
        fs::remove(to, ec); // no half file
        failed++;
        return false;
    }
    return true;
}

// The trophy sets a game has (its sce_sys/trophy/<NP communication ID>), by set.
void trophy_sets_of(const fs::path &app, const std::string &title_id, std::map<std::string, std::string> &owner) {
    for (const fs::path &set : children_of(app / "sce_sys/trophy"))
        if (is_dir(set))
            owner.emplace(set.filename().string(), title_id);
}

} // namespace

BringOverPlan vita3k_nx_plan(const fs::path &vista_vita) {
    BringOverPlan plan;
    if (!is_dir(NX_VITA))
        return plan;
    const fs::path nx = NX_VITA / "ux0", vista = vista_vita / "ux0";
    plan.firmware = !is_dir(vista_vita / "vs0/app") && is_dir(NX_VITA / "vs0/app");
    plan.compiler = !present(vista_vita / COMPILER) && fs::is_regular_file(NX_VITA / COMPILER);

    // Every title either side knows, and what of each Vista lacks.
    std::map<std::string, BringOverTitle> titles;
    const auto title = [&](const std::string &id) -> BringOverTitle & {
        BringOverTitle &t = titles[id];
        t.id = id;
        return t;
    };
    for (const fs::path &app : children_of(nx / "app"))
        if (is_dir(app) && !present(vista / "app" / app.filename()))
            title(app.filename().string()).game = true;
    for (const fs::path &patch : children_of(nx / "patch"))
        if (is_dir(patch) && !present(vista / "patch" / patch.filename()))
            title(patch.filename().string()).update = true;
    for (const fs::path &addons : children_of(nx / "addcont"))
        if (is_dir(addons) && lacks(addons, vista / "addcont" / addons.filename(), 1))
            title(addons.filename().string()).addons = true;
    for (const fs::path &kind : children_of(nx / "license")) // app/, addcont/...
        for (const fs::path &licence : children_of(kind))
            if (lacks(licence, vista / "license" / kind.filename() / licence.filename(), 1))
                title(licence.filename().string()).licences = true;
    for (const fs::path &save : children_of(nx / "user/00/savedata"))
        if (!present(vista / "user/00/savedata" / save.filename()))
            title(save.filename().string()).save = true;

    // Trophy sets go with the game that has them, from either side.
    std::map<std::string, std::string> owner;
    for (const fs::path &app : children_of(nx / "app"))
        trophy_sets_of(app, app.filename().string(), owner);
    for (const fs::path &app : children_of(vista / "app"))
        trophy_sets_of(app, app.filename().string(), owner);
    std::set<std::string> sets;
    for (const char *part : { "conf", "data" })
        for (const fs::path &set : children_of(nx / "user/00/trophy" / part))
            if (!present(vista / "user/00/trophy" / part / set.filename()))
                sets.insert(set.filename().string());
    for (const std::string &set : sets) {
        const auto found = owner.find(set);
        if (found != owner.end())
            title(found->second).trophies++;
        else
            plan.loose_trophies++;
    }

    // Each title's name and icon: its param.sfo, from the game, else its update.
    for (auto &[id, t] : titles) {
        for (const fs::path &dir : { nx / "app" / id, vista / "app" / id, nx / "patch" / id, vista / "patch" / id })
            if (fs::is_regular_file(dir / "sce_sys/param.sfo")) {
                t.sfo_dir = dir;
                break;
            }
        plan.titles.push_back(t);
    }
    // Games first, then what comes for games Vista already has.
    std::stable_sort(plan.titles.begin(), plan.titles.end(), [](const BringOverTitle &a, const BringOverTitle &b) { return a.game > b.game; });

    for (const fs::path &data : children_of(nx / "data"))
        if (!present(vista / "data" / data.filename()))
            plan.data++;
    return plan;
}

BringOverCounts vita3k_nx_move(const fs::path &vista_vita, const BringOverChoice &choice, const std::function<void(BringOverPhase)> &phase) {
    BringOverCounts c;
    if (!is_dir(NX_VITA))
        return c;
    const fs::path nx = NX_VITA / "ux0", vista = vista_vita / "ux0";
    const bool keeps_some = !choice.left.empty() || !choice.data;
    const LeftFn left = [&](const std::string &id) { return choice.left.contains(id); };

    // The system software first: a game started right after needs it. Only when
    // Vista has none (system_software_installed looks for vs0/app). When
    // Vita3K-nx keeps games, it keeps its own too: copied.
    if (choice.firmware && !is_dir(vista_vita / "vs0/app") && is_dir(NX_VITA / "vs0/app")) {
        if (keeps_some) {
            if (phase)
                phase(BringOverPhase::copying_system);
            bool ok = true;
            for (const char *partition : SYSTEM_PARTITIONS)
                if (is_dir(NX_VITA / partition))
                    ok = copy_missing(NX_VITA / partition, vista_vita / partition, c.failed) && ok;
            c.firmware = ok;
            c.copied = true;
        } else {
            for (const char *partition : SYSTEM_PARTITIONS)
                move_missing(NX_VITA / partition, vista_vita / partition, 16, false, c.failed);
            c.firmware = true;
        }
    }
    if (choice.compiler && !present(vista_vita / COMPILER) && fs::is_regular_file(NX_VITA / COMPILER)) {
        std::error_code ec;
        fs::create_directories((vista_vita / COMPILER).parent_path(), ec);
        ec.clear();
        if (keeps_some) {
            c.compiler = copy_missing(NX_VITA / COMPILER, vista_vita / COMPILER, c.failed);
            c.copied = true;
        } else {
            fs::rename(NX_VITA / COMPILER, vista_vita / COMPILER, ec);
            if (ec) {
                LOG_WARN("Bring over: could not move the shader compiler: {}", ec.message());
                c.failed++;
            } else {
                c.compiler = true;
            }
        }
    }
    if (phase)
        phase(BringOverPhase::moving);

    c.games = move_missing(nx / "app", vista / "app", 0, false, c.failed, left, 0);
    c.updates = move_missing(nx / "patch", vista / "patch", 0, false, c.failed, left, 0);
    // An add-on folder per game, then one per add-on: a game both have gets the
    // add-ons Vista lacks.
    c.addons = move_missing(nx / "addcont", vista / "addcont", 1, false, c.failed, left, 0);
    // license/<kind>/<title ID>/<licence>
    c.licences = move_missing(nx / "license", vista / "license", 2, false, c.failed, left, 1);
    c.saves = move_missing(nx / "user/00/savedata", vista / "user/00/savedata", 0, false, c.failed, left, 0);

    // Trophy sets: with their game when it comes; those of no game with the rest.
    std::map<std::string, std::string> owner;
    for (const fs::path &app : children_of(nx / "app"))
        trophy_sets_of(app, app.filename().string(), owner);
    for (const fs::path &app : children_of(vista / "app"))
        trophy_sets_of(app, app.filename().string(), owner);
    const LeftFn set_left = [&](const std::string &set) {
        const auto found = owner.find(set);
        return found != owner.end() ? choice.left.contains(found->second) : !choice.data;
    };
    move_missing(nx / "user/00/trophy/conf", vista / "user/00/trophy/conf", 0, false, c.failed, set_left, 0);
    c.trophies = move_missing(nx / "user/00/trophy/data", vista / "user/00/trophy/data", 0, false, c.failed, set_left, 0);
    if (choice.data)
        c.data = move_missing(nx / "data", vista / "data", 0, false, c.failed);

    const auto many = [](int n, const char *one, const char *more) { return std::to_string(n) + " " + (n == 1 ? one : more); };
    LOG_INFO("Bring over from Vita3K-nx: {}, {}, {}, {}, {}, {}, {}{}{}{}; {} not moved; {} titles left in Vita3K-nx{}",
        many(c.games, "game", "games"), many(c.updates, "update", "updates"), many(c.addons, "add-on", "add-ons"),
        many(c.licences, "licence", "licences"), many(c.saves, "saved data", "saved data"), many(c.trophies, "trophy set", "trophy sets"),
        many(c.data, "ux0:data folder", "ux0:data folders"), c.firmware ? ", the system software" : "", c.compiler ? ", the shader compiler" : "",
        c.copied ? " (copied)" : "", c.failed, choice.left.size(), choice.data ? "" : ", and its ux0:data");
    if (c.any()) {
        // Vita3K-nx's library is emptier now: a note in its folder says where it all went.
        std::ofstream note(NX_ROOT / "Moved to Vista.txt", std::ios::app);
        const std::time_t now = std::time(nullptr);
        char when[32] = {};
        std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M", std::localtime(&now));
        note << when << ": Vista moved " << many(c.games, "game", "games") << ", " << many(c.updates, "update", "updates") << ", "
             << many(c.addons, "add-on", "add-ons") << ", " << many(c.licences, "licence", "licences") << ", "
             << many(c.saves, "saved data", "saved data") << ", " << many(c.trophies, "trophy set", "trophy sets") << " and "
             << many(c.data, "ux0:data folder", "ux0:data folders") << (c.firmware ? (c.copied ? ", a copy of the system software" : ", the system software") : "")
             << (c.compiler ? (c.copied ? ", a copy of the shader compiler" : ", the shader compiler") : "")
             << " from switch/vita3k/vita to switch/vista/vita.";
        if (!choice.left.empty())
            note << " What was not chosen stays here.";
        note << "\n";
    }
    return c;
}
