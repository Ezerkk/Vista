#pragma once
#ifdef __SWITCH__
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

#include <overlay/controls.h>
#include <overlay/overlay.h>

#include <array>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace overlay {

// One row of the Switch quick menu's generic list screen. The frontend owns all
// semantics; this is only what has to be drawn.
struct list_row {
    std::string primary;
    std::string secondary; ///< optional second line, drawn smaller
    std::string value; ///< optional right-aligned value
    std::string icon_path; ///< optional host path to a PNG
    std::string badge; ///< optional: a picture from the overlay's icons (a trophy's grade cup), at the row's right
    bool dimmed = false;
    bool adjustable = false; ///< a setting: On/Off shows as a switch, others with arrows when selected
};

// A button and what it does, shown as the home screen shows them: the button
// round, its action beside it. `action` is a words() key.
struct button_hint {
    std::string button;
    std::string action;
};

// The game the menu belongs to, for its header.
struct quick_menu_game {
    std::string title;
    std::string detail; ///< title ID and version
    std::string icon_path; ///< its sce_sys/icon0.png
};

// This game's trophies, for the Trophies card.
struct quick_menu_trophies {
    bool available = false; ///< the game has trophies
    int unlocked = 0;
    int total = 0;
    struct recent_trophy {
        std::string name;
        std::string icon_path;
    };
    std::vector<recent_trophy> recent; ///< newest first, up to three
};

// The Touch buttons screen: the paused game, a spot for each button that taps
// it, and a ring to place one with.
struct touch_spot {
    std::string name; ///< in its disc: "A", "ZL", "LS"...
    std::string glyph; ///< or a picture from the overlay's icons (the D-pad's, + and -)
    float x = 480.f, y = 272.f; ///< in the overlay's 960x544
};

struct touch_editor_view {
    std::vector<touch_spot> spots; ///< on the panel shown
    float ring_x = 480.f, ring_y = 272.f;
    int focused = -1; ///< the spot the ring is on
    bool listening = false; ///< waiting for the button to put at the ring
    float pulse = 0.f; ///< 0..1: the ring breathes while it waits
    bool rear = false; ///< the rear touchpad is shown
    bool dragging = false; ///< a finger moves the ring or a spot
    int count = 0; ///< spots on both panels
    int max = 8;
    std::vector<button_hint> hints;
};

// An image with rounded corners (or a circle): the SDF masks the texture too.
struct rounded_image : public image_view {
    uint16_t border_radius = 8;
    using image_view::image_view;
    compiled_resource &get_compiled() override;
};

struct pause_overlay : public overlay {
    static constexpr int k_menu_entries = 8;
    static constexpr int k_list_visible_rows = 5; ///< rows with icons or a second line
    static constexpr int k_list_compact_rows = 7; ///< one-line rows (settings): 7 x 50 px end above the hint line
    // The menu's places, by entry (main_switch.cpp's QuickMenuEntry order):
    // the cards on top, the round buttons below.
    static constexpr int k_entry_resume = 0;
    static constexpr int k_entry_frame_gen = 1;
    static constexpr int k_entry_virtual_mouse = 2;
    static constexpr int k_entry_trophies = 3;
    static constexpr int k_entry_cheats = 4;
    static constexpr int k_entry_settings = 5;
    static constexpr int k_entry_home = 6;
    static constexpr int k_entry_close = 7;

    pause_overlay();

    compiled_resource get_compiled() override;

    // Switch frontend quick menu. The regular pause card remains the default
    // for desktop/Android and for lifecycle pauses on Switch.
    void set_switch_menu(bool enabled, int selected = 0,
        bool lsfg_available = false, bool lsfg_enabled = false,
        int virtual_mouse = 0);
    void set_switch_menu_selection(int selected);
    void set_switch_menu_lsfg(bool available, bool enabled);
    // 0 off, 1 stick, 2 Joy-Con mouse (Switch 2).
    void set_switch_menu_virtual_mouse(int mode);
    // A game with no cheat file greys its card out, and the card says how many there are.
    void set_switch_menu_cheats(bool available, int count = 0);
    // The header and the Trophies card. Reads icons from the card, so call it
    // from the frontend thread before the menu shows.
    void set_switch_menu_game(const quick_menu_game &game);
    void set_switch_menu_trophies(const quick_menu_trophies &trophies);

    // Which entry is beside, above or below `entry` (-1: none), given what
    // the menu shows now.
    int switch_menu_neighbour(int entry, int dx, int dy) const;

    // Generic list screen, used for the trophy browser and the in-game settings.
    // Passing an empty row vector returns to the quick menu. `subtitle` is the
    // card's bottom line (already in the menu's language), `hints` its buttons,
    // drawn at the right of that line.
    void set_list(const std::string &title, const std::string &subtitle,
        std::vector<list_row> rows, int selected, std::vector<button_hint> hints = {});
    void set_list_selection(int selected);
    // Drawn on the title row, so it stays put while the list scrolls. Cleared by set_list().
    void set_list_status(const std::string &text);
    void close_list();
    // How many rows the list shows at once (L / R page by this many).
    int list_visible_rows() const;
    // What a touch at (x, y) in the overlay's 960x544 lands on: a menu entry,
    // or a list row (its index in the list); -1 for nothing.
    int switch_menu_entry_at(float x, float y) const;
    int list_row_at(float x, float y) const;

    // A finger scrolls a list by the pixel: how far down it is (0 at the top,
    // past either end while a finger pulls it), how far it goes, a row's height.
    float list_scroll() const;
    float list_scroll_max() const;
    float list_row_pitch() const;
    void set_list_scroll(float pixels);
    // The rows wholly in view.
    void list_rows_in_view(int &first, int &last) const;
    // A setting whose value steps left and right (arrows, not a switch).
    bool list_row_steps(int row) const;
    // Which way a tap at x on that row steps it: -1 on its left arrow, else 1.
    int list_tap_direction(int row, float x) const;

    // The Touch buttons screen, over the list it was opened from (whose
    // set_list() brings it back). Called again as the ring moves.
    void set_touch_editor(const touch_editor_view &view);
    void close_touch_editor();
    // Which panel's tab a tap at (x, y) is on: 0 the screen, 1 the rear
    // touchpad, -1 neither.
    int touch_editor_tab_at(float x, float y) const;
    // Which button's hint a tap at (x, y) is on ("A", "X", "B"), or "".
    std::string touch_editor_hint_at(float x, float y) const;

private:
    struct list_slot {
        rounded_rect highlight;
        rounded_rect separator;
        rounded_image icon;
        label primary;
        label secondary;
        label value;
        rounded_rect toggle_track;
        ellipse toggle_knob;
        image_view arrow_left;
        image_view arrow_right;
        image_view badge;
        bool icon_bound = false;
        bool badge_bound = false;
        bool toggle = false; ///< the value is On/Off: a switch
        bool arrows = false; ///< selected and adjustable: arrows beside the value
    };

    struct card {
        rounded_rect body;
        image_view glyph;
        label title;
        label detail;
    };

    struct dock_button {
        ellipse body;
        image_view glyph;
        label caption;
        int entry = 0;
    };

    struct hint_slot {
        ellipse circle;
        label letter;
        label caption;
    };

    rounded_rect m_bg_dimmer;
    rounded_rect m_card;
    rounded_rect m_selection;
    label m_title_label;
    label m_subtitle_label;
    label m_hint_label;
    // The buttons: on a glass pill at the bottom right of the menu, at the
    // right of a list card's bottom line.
    std::vector<button_hint> m_hints;
    std::array<hint_slot, 4> m_hint_slots;
    rounded_rect m_hint_pill;
    size_t m_hint_count = 0;
    void layout_hints(int16_t right, int16_t cy);

    // The selected row's highlight (and, on one-line rows, its blue bar).
    rounded_rect m_list_highlight;
    rounded_rect m_list_bar;

    // The menu: the game, the cards and the dock.
    rounded_rect m_icon_frame;
    rounded_image m_game_icon;
    bool m_game_icon_bound = false;
    label m_game_title;
    label m_game_detail;
    card m_trophy_card;
    card m_settings_card;
    card m_cheats_card;
    label m_trophy_percent;
    rounded_rect m_trophy_track;
    rounded_rect m_trophy_fill;
    std::array<rounded_image, 3> m_recent_icons;
    std::array<label, 3> m_recent_names;
    std::array<bool, 3> m_recent_bound{};
    std::vector<dock_button> m_dock;
    std::unordered_map<std::string, std::unique_ptr<image_info>> m_glyphs;

    std::array<label, k_menu_entries> m_menu_labels;

    // One more than a screenful: a scrolled list shows part of the next row.
    std::array<list_slot, k_list_compact_rows + 1> m_list_slots;
    bool m_list_compact = false;
    // Decoded icons live here for as long as this overlay does. The overlay
    // renderers key their GPU texture cache on the image_info address and read
    // its pixels on the render thread outside our lock, so an entry must never
    // be freed or reloaded in place while the list is on screen.
    std::unordered_map<std::string, std::unique_ptr<image_info>> m_icon_cache;
    std::vector<list_row> m_list_rows;
    label m_list_empty_label;
    label m_list_status;
    std::string m_list_status_text;
    rounded_rect m_scroll_track;
    rounded_rect m_scroll_thumb;

    // The Touch buttons screen.
    struct spot_slot {
        ellipse disc;
        label name;
        image_view glyph;
        bool has_glyph = false;
    };
    std::array<spot_slot, 8> m_spots;
    ellipse m_ring;
    ellipse m_ring_dot;
    rounded_rect m_touch_bar; ///< the title, at the top left
    label m_touch_title;
    label m_touch_count;
    rounded_rect m_tab_pill; ///< the two panels, at the top right
    rounded_rect m_tab_active;
    std::array<label, 2> m_tab_labels;
    hint_slot m_tab_button; ///< Y switches them
    rounded_rect m_pad_rim; ///< the rear touchpad's reach
    rounded_rect m_shade_top;
    rounded_rect m_shade_bottom;
    label m_touch_prompt; ///< on the hint pill while a button is awaited
    touch_editor_view m_touch;
    bool m_touch_mode = false;
    bool m_bar_shown = true;
    bool m_tabs_shown = true;
    bool m_hints_shown = true;
    void layout_touch();
    void leave_touch_mode();

    mutable std::mutex m_mutex;
    bool m_switch_menu = false;
    bool m_list_mode = false;
    bool m_lsfg_available = false;
    int m_virtual_mouse = 0;
    bool m_lsfg_enabled = false;
    bool m_cheats_available = false;
    int m_cheat_count = 0;
    quick_menu_game m_game;
    quick_menu_trophies m_trophies;
    int m_selected = 0;
    int m_list_selected = 0;
    int m_list_top = 0; ///< the first row in m_list_slots
    float m_list_pos = 0.f; ///< pixels scrolled; the slots draw shifted by m_list_pos - m_list_top * row
    std::string m_list_title;

    void layout();
    void layout_menu();
    int16_t dock_step() const; ///< from a round button to the next
    void layout_list();
    void refresh_elements();
    void rebuild_list_slots();
    void clamp_list_scroll();
    int scrolled_top(int selected, int top) const;
    int visible_rows() const { return m_list_compact ? k_list_compact_rows : k_list_visible_rows; }
    uint16_t row_height() const { return m_list_compact ? 50 : k_list_row_h; }
    float max_list_pos() const;
    int top_for_pos(float pos) const;
    void place_scroll_thumb();
    // Up from the middle, so the button hints sit under it as on the home screen.
    static constexpr int16_t list_card_y() { return 20; }
    static constexpr int16_t list_first_row_y() { return static_cast<int16_t>(list_card_y() + 58); }
    void build_dock();
    void style_menu();
    void add_glass(compiled_resource &result, rounded_rect &rect, bool focused);
    // Decodes the icons for a window of rows. Reads the SD card, so it runs on
    // the frontend thread before the render lock is taken.
    void preload_icons(const std::vector<list_row> &rows, int top);
    const image_info *load_cached_icon(const std::string &path);
    const image_info *cached_icon(const std::string &path) const;
    const image_info *glyph(const char *name);

    static constexpr uint16_t k_card_w = 280;
    static constexpr uint16_t k_card_h = 72;
    static constexpr uint16_t k_card_radius = 8;
    static constexpr uint16_t k_list_card_w = 860;
    static constexpr uint16_t k_list_card_h = 460;
    static constexpr uint16_t k_list_row_h = 72;
    static constexpr size_t k_icon_cache_max = 256;
};

} // namespace overlay

#else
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

#include <app/session_controller.h>
#include <dialog/state.h>
#include <overlay/controls.h>
#include <overlay/overlay.h>
#include <overlay/user_interface.h>

#include <vector>

namespace overlay {

enum pause_overlay_button_value : int {
    PAUSE_BUTTON_RESUME,
    PAUSE_BUTTON_EXIT,
};

struct pause_overlay_button {
    rounded_rect bg;
    label text;
    pause_overlay_button_value value;
};

struct pause_overlay : public user_interface {
    explicit pause_overlay(app::AppSessionController &session_controller);

    compiled_resource get_compiled() override;
    bool poll_dialog(DialogState &dialog, int date_format, int sys_button);
    void on_button_pressed(pad_button button_press, bool is_auto_repeat) override;
    void on_touch_pressed(float vx, float vy) override;

private:
    app::AppSessionController &m_session_controller;
    rounded_rect m_bg_dimmer;
    rounded_rect m_card;
    label m_title;
    std::vector<pause_overlay_button> m_buttons;
    std::atomic<pause_overlay_button_value> m_selected_button = PAUSE_BUTTON_RESUME;
    std::atomic<int> m_sys_button = 0;
    float m_focus_pulse_time = 0.f;

    void layout();
    bool is_confirm_button(pad_button button) const;
    bool is_cancel_button(pad_button button) const;
    void draw_focus_ring(compiled_resource &res) const;

    static constexpr uint16_t k_card_w = 360;
    static constexpr uint16_t k_card_h = 182;
    static constexpr uint16_t k_card_radius = 8;
    static constexpr uint16_t k_title_font_size = 20;
    static constexpr uint16_t k_button_w = 280;
    static constexpr uint16_t k_button_h = 46;
    static constexpr uint16_t k_button_gap = 12;
    static constexpr uint16_t k_button_radius = 10;
    static constexpr uint16_t k_font_size = 16;
    static constexpr int16_t k_text_voffset = -3;

    static constexpr color4f k_color_bg_dim{ 0.f, 0.f, 0.f, 0.47f };
    static constexpr color4f k_color_card_bg{ 0.145f, 0.157f, 0.176f, 0.95f };
    static constexpr color4f k_color_btn_normal{ 1.f, 1.f, 1.f, 0.078f };
    static constexpr color4f k_color_btn_selected{ 1.f, 1.f, 1.f, 0.14f };
    static constexpr color4f k_color_text{ 1.f, 1.f, 1.f, 1.f };
    static constexpr color4f k_color_focus_ring{ 0.180f, 0.765f, 0.878f, 1.f };
    static constexpr uint8_t k_focus_ring_thickness = 2;
};

} // namespace overlay

#endif
