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

// SteamGridDB (steamgriddb.com, with the player's own API key): artwork for a
// game's bubble and HOME menu shortcut. switch_griddb.cpp.

#include <string>
#include <vector>

enum {
    GRIDDB_OK = 0,
    GRIDDB_NO_KEY, // missing or refused API key
    GRIDDB_NO_NET, // no connection
    GRIDDB_NOT_FOUND, // no such game, or no artwork for it
    GRIDDB_ERROR, // anything else
};

struct GridDbGame {
    long id = 0;
    std::string name;
};

struct GridDbArtwork {
    std::string url, thumbnail;
    int width = 0, height = 0;
};

int griddb_search(const std::string &key, const std::string &title, std::vector<GridDbGame> &results);
int griddb_icon_choices(const std::string &key, long game, std::vector<GridDbArtwork> &out);
// A PNG or JPEG to `path` (anything else is refused).
bool griddb_download(const std::string &url, const std::string &path);
