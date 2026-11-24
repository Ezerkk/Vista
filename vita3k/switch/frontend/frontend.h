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

// The 32-bit Switch build's home screen, after the Vita's: the games as
// bubbles on pages, and each game's own LiveArea, from which it starts. It
// runs before a game, on an OpenGL context the host provides, and is gone
// (textures, buffers, threads) when run() returns.

#pragma once

#include "fe_font.h"
#include "fe_sound.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vfe {

enum Button : uint32_t {
    BUTTON_UP = 1u << 0,
    BUTTON_DOWN = 1u << 1,
    BUTTON_LEFT = 1u << 2,
    BUTTON_RIGHT = 1u << 3,
    BUTTON_A = 1u << 4,
    BUTTON_B = 1u << 5,
    BUTTON_X = 1u << 6,
    BUTTON_Y = 1u << 7,
    BUTTON_L = 1u << 8,
    BUTTON_R = 1u << 9,
    BUTTON_PLUS = 1u << 10,
    BUTTON_MINUS = 1u << 11,
};

struct Input {
    uint32_t held = 0; // Button bits
    float stick_x = 0, stick_y = 0; // -1..1, y up
    bool touching = false;
    float touch_x = 0, touch_y = 0; // logical 1280x720
};

struct Status {
    int hour = -1, minute = 0; // local time, hour -1 when unknown
    int battery = -1; // percent, -1 when unknown
    bool charging = false;
};

// Emulator settings as the settings screen shows them: pages of options, each
// a list of choices. The host builds them from its configuration and writes
// back the chosen values.
struct SettingChoice {
    std::string label;
    std::string value;
};

struct Setting {
    std::string key;
    std::string label;
    std::vector<SettingChoice> choices;
    int value = 0; // the current choice
    int global = -1; // a game's settings: the global choice, to mark differences
};

struct SettingsPage {
    std::string title;
    std::vector<Setting> settings;
};

struct SettingsScope {
    std::string title_id; // empty: the global settings
    bool own = false; // a game with its own settings (else it follows the global ones)
    std::vector<SettingsPage> pages;
};

class Host {
public:
    virtual ~Host() = default;
    // Reads this frame's input; false when the system asks the program to end.
    virtual bool poll(Input &input) = 0;
    virtual void present() = 0;
    virtual void drawable_size(int &width, int &height) = 0;
    virtual Status status() = 0;
    virtual double seconds() = 0; // a monotonic clock

    // Settings: a game's (title_id) or the global ones (empty). False when the
    // host has none.
    virtual bool load_settings(const std::string &title_id, SettingsScope &out) { return false; }
    // Saves a scope; for a game, this gives it its own settings.
    virtual void save_settings(const SettingsScope &scope) {}
    // A game goes back to the global settings.
    virtual void reset_settings(const std::string &title_id) {}

    // Sound: the host plays what `mixer` renders until stop_audio.
    virtual void start_audio(Mixer &mixer) {}
    virtual void stop_audio() {}
    // The "Menu sounds" setting, which can change while the screen is up.
    virtual bool sounds_enabled() { return true; }

    virtual void log(const std::string &line) {}
};

struct AppInfo {
    std::string title_id;
    std::string title;
    std::string version;
    std::string app_dir; // the host path of ux0:app/<id>
    bool own_settings = false; // has its own settings
    bool settings_app = false; // the system's Settings bubble (the frontend adds it)
};

struct Options {
    std::vector<FontSource> regular_fonts;
    std::vector<FontSource> bold_fonts;
    std::string focus_title_id; // the bubble to start on
    std::string notice; // shown for a few seconds at the start
    std::string install_dir; // what the empty library points to
    // The installed firmware's vs0 (host path), for the system's own pictures:
    // the Settings app's bubble, LiveArea and background, the home wallpapers.
    std::string system_dir;
};

enum class Action { launch, install, exit };

struct Result {
    Action action = Action::exit;
    std::string title_id;
};

// The GL context is current and its functions are loaded when this is called.
Result run(Host &host, const std::vector<AppInfo> &apps, const Options &options);

} // namespace vfe
