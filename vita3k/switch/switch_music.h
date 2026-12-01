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

#include "frontend/fe_stream.h"

#include <memory>
#include <string>
#include <vector>

// The songs in sdmc:/switch/vista/music/home (place 0) or /store (1): MP3, M4A,
// AAC and Ogg files, by name.
std::vector<std::string> switch_music_files(int place);

// One of them, decoded as it plays (FFmpeg, or stb_vorbis for Ogg); nullptr
// when it cannot be read (the log says which).
std::unique_ptr<vfe::MusicSource> switch_open_music(const std::string &path);
