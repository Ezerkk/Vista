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

// An ATRAC9 song (.at9: a RIFF WAVE file, as Vita themes carry their music
// in), decoded with LibAtrac9 as it plays: 48 kHz float stereo. Where the file
// marks a loop (its smpl chunk), it plays the start once and then loops that
// part for ever, as the Vita does; otherwise it ends. nullptr when the file
// cannot be read (the log says why).
std::unique_ptr<vfe::MusicSource> switch_open_at9(const std::string &path);
