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

// The settings the 32-bit Switch build offers, by their config.yml keys, with
// the choices the settings screen steps through. A game's settings are the
// ones Vita3K keeps per game; the Controls page is global only.

#pragma once

#include "frontend.h"

#include <string>
#include <vector>

namespace vfe {

std::vector<SettingsPage> settings_template(bool game);
// What "Default settings" leaves as it is (the language, the date and time,
// the home screen's look, what the user typed).
bool default_kept(const std::string &key);

// The choice for a stored value: the same string, or for numbers the nearest.
int choice_index(const Setting &setting, const std::string &value);

} // namespace vfe
