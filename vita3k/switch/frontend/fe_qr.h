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

#include <cstdint>
#include <string>
#include <vector>

namespace vfe {

// A QR code for `text` (a web address), so a phone can open what the Switch can't
// save: byte mode, error correction level M, the smallest of versions 1-10 that
// holds it. One byte per module, row by row, 1 dark; `size` modules a side, no
// quiet zone. Empty when the text is too long (over 213 bytes).
std::vector<uint8_t> qr_encode(const std::string &text, int &size);

} // namespace vfe
