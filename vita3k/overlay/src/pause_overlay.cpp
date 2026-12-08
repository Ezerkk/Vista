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

// The Switch build's in-game menu, after a console's: the game at the top,
// glass cards for its trophies, settings and cheats, and a row of round
// buttons (resume, home, virtual mouse, frame generation, close the game).
// The lists behind the cards (trophies, settings, cheats) share its look.

#include <lang/state.h>
#include <overlay/font.h>
#include <overlay/pause_overlay.h>
#include <overlay/types.h>
#include <overlay/words.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace overlay {

namespace {
constexpr color4f k_text = { 1.f, 1.f, 1.f, 0.95f };
constexpr color4f k_text_dim = { 1.f, 1.f, 1.f, 0.6f };
constexpr color4f k_text_disabled = { 1.f, 1.f, 1.f, 0.3f };
constexpr color4f k_value = { 0.78f, 0.9f, 1.f, 0.9f };
constexpr color4f k_accent = { 0.1f, 0.64f, 0.87f, 1.f };
constexpr color4f k_ink = { 0.07f, 0.09f, 0.12f, 1.f };
constexpr color4f k_transparent = { 0.f, 0.f, 0.f, 0.f };
constexpr color4f k_glass = { 0.1f, 0.13f, 0.17f, 0.74f };
constexpr color4f k_glass_focused = { 0.2f, 0.25f, 0.31f, 0.86f };
constexpr color4f k_rim = { 1.f, 1.f, 1.f, 0.16f };
constexpr color4f k_rim_focused = { 1.f, 1.f, 1.f, 0.95f };
// The game stays in view behind the menu (0.66: the maintainer's choice
// after trying 0.82 and 0.74).
constexpr color4f k_menu_dim = { 0.01f, 0.02f, 0.04f, 0.66f };

// The menu's layout, in the overlay's 960x544.
constexpr int16_t k_margin = 40;
constexpr int16_t k_cards_y = 120;
constexpr uint16_t k_cards_h = 196;
constexpr int16_t k_trophy_x = k_margin;
constexpr uint16_t k_trophy_w = 430;
constexpr int16_t k_settings_x = k_trophy_x + k_trophy_w + 16;
constexpr uint16_t k_small_card_w = 209;
constexpr uint16_t k_small_card_text_w = k_small_card_w - 24;
constexpr int16_t k_cheats_x = k_settings_x + k_small_card_w + 16;
constexpr int16_t k_dock_y = 354;
constexpr uint16_t k_dock_d = 66;
constexpr int16_t k_dock_step = 150;
// With frame generation, whose name is long in many languages.
constexpr int16_t k_dock_wide_step = 186;

// A button's letter, drawn where it was placed: the shader otherwise snaps text
// to whole screen pixels (its disc is not snapped), which undid its centring.
compiled_resource &unsnapped(label &l) {
    compiled_resource &compiled = l.get_compiled();
    for (auto &command : compiled.draw_commands)
        command.config.disable_vertex_snap = true;
    return compiled;
}

void style_label(label &l, uint16_t size, bool bold, color4f color, overlay_element::text_align align) {
    l.back_color = k_transparent;
    l.fore_color = color;
    l.set_font(default_font_name, size, bold);
    l.align_text(align);
}

// How place_text() puts a label's text at (x, cy).
enum class text_place {
    from_left, // starting at x
    centred, // its ink centred across on x (words: a tab's name)
    badge, // its ink centred on (x, cy) both ways (a button's name in its disc, as the hints centre their letters)
};

// A label placed by its text: down, centred on cy by a capital's box (so "p"
// or "y" does not lift a word off its line), or, for a badge, by its own ink.
// Whole pixels for the label, the rest as the text's own offset.
void place_text(label &l, float x, float cy, text_place place) {
    const bool centre = place != text_place::from_left;
    font *f = l.get_font();
    if (!f)
        return;
    uint16_t w = 0, h = 0;
    l.measure_text(w, h, true);
    const float px = f->get_size_px();
    float x0 = 0.f, x1 = 0.f, y0 = 0.f, y1 = 0.f;
    float ax = 0.f, ay = 0.f;
    if (centre && !l.text.empty()) {
        // (Each glyph's own box: get_char() moves ax on as the text is drawn.)
        bool first = true;
        for (const char32_t c : l.text) {
            const stbtt_aligned_quad q = f->get_char(c, ax, ay);
            if (q.x1 <= q.x0)
                continue; // a space
            x0 = first ? q.x0 : std::min(x0, q.x0);
            x1 = first ? q.x1 : std::max(x1, q.x1);
            y0 = first ? q.y0 : std::min(y0, q.y0);
            y1 = first ? q.y1 : std::max(y1, q.y1);
            first = false;
        }
    }
    if (place != text_place::badge) {
        ax = ay = 0.f;
        const stbtt_aligned_quad cap = f->get_char(U'H', ax, ay);
        y0 = cap.y0;
        y1 = cap.y1;
    }
    const float left = centre ? x - (x0 + x1) * 0.5f : x;
    const float top = cy - px - (y0 + y1) * 0.5f;
    const float fx = std::floor(left), fy = std::floor(top);
    l.set_size(static_cast<uint16_t>(w + 8), static_cast<uint16_t>(px * 2.f + 4.f));
    l.set_pos(static_cast<int16_t>(fx), static_cast<int16_t>(fy));
    l.horizontal_scroll_offset = fx - left;
    l.vertical_scroll_offset = fy - top;
}

uint16_t text_width(const label &l) {
    uint16_t w = 0, h = 0;
    l.measure_text(w, h, true);
    return w;
}

// A translation can be wider than its label: it then takes a smaller size. Returns the size.
uint16_t fit_line(label &l, const std::string &text, uint16_t size, bool bold, uint16_t width) {
    l.set_font(default_font_name, size, bold);
    l.set_text(text);
    while (size > 8 && text_width(l) > width)
        l.set_font(default_font_name, --size, bold);
    return size;
}

// The same for a label with room under it: two lines come before the smaller size.
uint16_t fit_text(label &l, const std::string &text, uint16_t size, bool bold, uint16_t width) {
    l.set_font(default_font_name, size, bold);
    l.set_text(text);
    if (text_width(l) <= width)
        return size;

    const std::u32string line = l.text;
    std::u32string best = line;
    uint16_t best_width = UINT16_MAX;
    for (size_t i = 1; i + 1 < line.size(); ++i) {
        const char32_t before = line[i - 1];
        const bool colon = before == U'\uFF1A' || (before == U':' && line[i] == U' ');
        if (line[i] != U' ' && !colon && before != U'\u3001' && before != U'\uFF0C')
            continue;
        l.set_unicode_text(line.substr(0, i) + U'\n' + line.substr(line[i] == U' ' ? i + 1 : i));
        // a name and its value part at the colon
        if (colon || text_width(l) < best_width) {
            best = l.text;
            best_width = text_width(l);
        }
        if (colon)
            break;
    }
    l.set_unicode_text(best);
    while (size > 8 && text_width(l) > width)
        l.set_font(default_font_name, --size, bold);
    return size;
}

void place_circle(rounded_rect &e, float cx, float cy, float d) {
    e.set_pos(static_cast<int16_t>(std::lround(cx - d * 0.5f)), static_cast<int16_t>(std::lround(cy - d * 0.5f)));
    e.set_size(static_cast<uint16_t>(std::lround(d)), static_cast<uint16_t>(std::lround(d)));
    e.border_radius = static_cast<uint16_t>(std::lround(d * 0.5f));
}
} // namespace

compiled_resource &rounded_image::get_compiled() {
    if (is_compiled())
        return compiled_resources;
    image_view::get_compiled();
    if (!compiled_resources.draw_commands.empty()) {
        auto &config = compiled_resources.draw_commands.front().config;
        configure_sdf(config, sdf_function::rounded_box);
        config.effect.sdf.br = std::min({ static_cast<float>(border_radius), config.effect.sdf.hx, config.effect.sdf.hy });
    }
    return compiled_resources;
}

pause_overlay::pause_overlay() {
    visible = true;

    m_bg_dimmer.set_pos(0, 0);
    m_bg_dimmer.set_size(virtual_width, virtual_height);
    m_bg_dimmer.back_color = k_menu_dim;
    m_bg_dimmer.border_radius = 0;

    m_card.back_color = k_glass;
    m_card.border_size = 1;
    m_card.border_color = k_rim;
    m_card.border_radius = 22;

    m_selection.back_color = { 1.f, 1.f, 1.f, 0.12f };
    m_selection.border_size = 2;
    m_selection.border_color = k_rim_focused;
    m_selection.border_radius = 12;

    style_label(m_title_label, 18, true, k_text, overlay_element::left);
    m_title_label.set_text(lang::get(lang::str::emulation_paused));
    style_label(m_subtitle_label, 12, false, k_text_dim, overlay_element::left);
    m_subtitle_label.set_text(lang::get(lang::str::press_ps_to_continue));
    style_label(m_hint_label, 12, false, k_text_dim, overlay_element::right);
    // The home screen's sizes (fe_look.cpp Look::hints), at this 960x544:
    // 18 px labels and 26 px buttons there are 10 pt and 20 px here.
    for (hint_slot &h : m_hint_slots) {
        h.circle.back_color = { 1.f, 1.f, 1.f, 0.96f };
        style_label(h.letter, 9, true, k_ink, overlay_element::left);
        style_label(h.caption, 10, false, { 1.f, 1.f, 1.f, 0.92f }, overlay_element::left);
    }
    m_hint_pill.back_color = k_glass;
    m_hint_pill.border_size = 1;
    m_hint_pill.border_color = { 1.f, 1.f, 1.f, 0.2f };

    m_list_highlight.back_color = { 1.f, 1.f, 1.f, 0.1f };
    m_list_highlight.border_color = k_rim_focused;
    m_list_bar.back_color = k_accent;
    m_list_bar.border_radius = 2;

    // The game.
    m_icon_frame.back_color = { 1.f, 1.f, 1.f, 0.9f };
    m_icon_frame.border_radius = 16;
    m_game_icon.back_color = k_transparent;
    m_game_icon.border_radius = 14;
    style_label(m_game_title, 20, true, k_text, overlay_element::left);
    style_label(m_game_detail, 13, false, k_text_dim, overlay_element::left);

    // The cards.
    for (card *c : { &m_trophy_card, &m_settings_card, &m_cheats_card }) {
        c->body.back_color = k_glass;
        c->body.border_size = 1;
        c->body.border_color = k_rim;
        c->body.border_radius = 18;
        c->glyph.back_color = k_transparent;
        c->glyph.fore_color = k_text;
        style_label(c->title, 17, true, k_text, overlay_element::left);
        style_label(c->detail, 13, false, k_text_dim, overlay_element::left);
    }
    m_settings_card.title.align_text(overlay_element::center);
    m_settings_card.detail.align_text(overlay_element::center);
    m_cheats_card.title.align_text(overlay_element::center);
    m_cheats_card.detail.align_text(overlay_element::center);
    m_trophy_card.title.set_text(words("Trophies"));
    fit_line(m_settings_card.title, words("Settings"), 17, true, k_small_card_text_w);
    fit_text(m_settings_card.detail, words("Screen, sound, overlay"), 13, false, k_small_card_text_w);
    fit_line(m_cheats_card.title, words("Cheats"), 17, true, k_small_card_text_w);
    m_trophy_card.glyph.fore_color = { 1.f, 0.83f, 0.42f, 1.f };
    style_label(m_trophy_percent, 17, true, k_text, overlay_element::right);
    m_trophy_track.back_color = { 1.f, 1.f, 1.f, 0.14f };
    m_trophy_track.border_radius = 4;
    m_trophy_fill.back_color = k_accent;
    m_trophy_fill.border_radius = 4;
    for (size_t i = 0; i < m_recent_icons.size(); ++i) {
        m_recent_icons[i].back_color = k_transparent;
        m_recent_icons[i].border_radius = 10;
        style_label(m_recent_names[i], 12, false, k_text_dim, overlay_element::center);
    }

    for (size_t i = 0; i < m_menu_labels.size(); ++i)
        style_label(m_menu_labels[i], 14, false, k_text, overlay_element::center);

    for (auto &slot : m_list_slots) {
        slot.highlight.back_color = { 1.f, 1.f, 1.f, 0.1f };
        slot.highlight.border_size = 2;
        slot.highlight.border_color = k_rim_focused;
        slot.highlight.border_radius = 12;
        slot.icon.back_color = k_transparent;
        slot.icon.border_radius = 10;
        style_label(slot.primary, 15, true, k_text, overlay_element::left);
        style_label(slot.secondary, 12, false, k_text_dim, overlay_element::left);
        style_label(slot.value, 13, false, k_value, overlay_element::right);
        slot.separator.back_color = { 1.f, 1.f, 1.f, 0.07f };
        slot.separator.border_radius = 0;
        slot.toggle_track.border_radius = 11;
        slot.toggle_knob.back_color = { 1.f, 1.f, 1.f, 1.f };
        slot.arrow_left.back_color = k_transparent;
        slot.arrow_right.back_color = k_transparent;
        if (const image_info *g = glyph("qm_arrow_left.png"))
            slot.arrow_left.set_raw_image(g);
        if (const image_info *g = glyph("qm_arrow_right.png"))
            slot.arrow_right.set_raw_image(g);
    }

    style_label(m_list_empty_label, 14, false, k_text_dim, overlay_element::center);
    style_label(m_list_status, 13, false, k_text, overlay_element::right);

    m_scroll_track.back_color = { 1.f, 1.f, 1.f, 0.1f };
    m_scroll_track.border_radius = 2;
    m_scroll_thumb.back_color = { 1.f, 1.f, 1.f, 0.5f };
    m_scroll_thumb.border_radius = 2;

    // Touch buttons: each spot a round glass button with its button's name, as
    // the menu's own round buttons (white when it is the one picked).
    for (spot_slot &s : m_spots) {
        s.disc.border_size = 1;
        style_label(s.name, 13, true, k_text, overlay_element::left);
        s.glyph.back_color = k_transparent;
    }
    m_ring.border_size = 3;
    m_ring_dot.back_color = { 1.f, 1.f, 1.f, 0.95f };
    for (rounded_rect *glass : { &m_touch_bar, &m_tab_pill }) {
        glass->back_color = k_glass;
        glass->border_size = 1;
        glass->border_color = { 1.f, 1.f, 1.f, 0.2f };
        glass->border_radius = 20;
    }
    style_label(m_touch_title, 15, true, k_text, overlay_element::left);
    style_label(m_touch_count, 13, false, k_text_dim, overlay_element::left);
    m_tab_active.back_color = { 1.f, 1.f, 1.f, 0.96f };
    m_tab_active.border_radius = 15;
    for (label &l : m_tab_labels)
        style_label(l, 13, false, k_text, overlay_element::left);
    m_tab_button.circle.back_color = { 1.f, 1.f, 1.f, 0.96f };
    style_label(m_tab_button.letter, 9, true, k_ink, overlay_element::left);
    m_tab_button.letter.set_text("Y");
    // The rear touchpad reaches rows 108 to 889 of the screen's 1088.
    for (rounded_rect *shade : { &m_shade_top, &m_shade_bottom }) {
        shade->back_color = { 0.01f, 0.02f, 0.04f, 0.58f };
        shade->border_radius = 0;
    }
    m_pad_rim.back_color = k_transparent;
    m_pad_rim.border_size = 2;
    m_pad_rim.border_color = { 1.f, 1.f, 1.f, 0.42f };
    m_pad_rim.border_radius = 14;
    style_label(m_touch_prompt, 10, false, { 1.f, 1.f, 1.f, 0.92f }, overlay_element::left);

    build_dock();
    layout();
}

const image_info *pause_overlay::glyph(const char *name) {
    const auto it = m_glyphs.find(name);
    if (it != m_glyphs.end())
        return it->second.get();
    auto image = std::make_unique<image_info>(resource_config::get_icons_dir() + name);
    if (!image->get_data() || image->w <= 0)
        image.reset();
    const image_info *result = image.get();
    m_glyphs.emplace(name, std::move(image));
    return result;
}

static const char *virtual_mouse_caption(int mode) {
#ifdef __SWITCH2__
    return mode == 2 ? "Mouse: Joy-Con" : mode ? "Mouse: Stick" : "Mouse: Off";
#else
    return mode ? "Mouse: On" : "Mouse: Off";
#endif
}

int16_t pause_overlay::dock_step() const {
    return m_lsfg_available ? k_dock_wide_step : k_dock_step;
}

// The round buttons, in order; frame generation only where it can run.
void pause_overlay::build_dock() {
    struct item {
        int entry;
        const char *glyph;
    };
    // (The stick pointer for touch-only games is in Settings.)
    std::vector<item> items = { { k_entry_resume, "qm_resume.png" } };
    if (m_lsfg_available)
        items.push_back({ k_entry_frame_gen, "qm_framegen.png" });
    items.push_back({ k_entry_home, "qm_home.png" });
    items.push_back({ k_entry_close, "qm_close.png" });

    m_dock.clear();
    m_dock.resize(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
        dock_button &b = m_dock[i];
        b.entry = items[i].entry;
        b.body.border_size = 1;
        b.glyph.back_color = k_transparent;
        if (const image_info *image = glyph(items[i].glyph))
            b.glyph.set_raw_image(image);
        style_label(b.caption, 14, false, k_text, overlay_element::center);
    }
}

// Names and colours follow what is focused and what is on.
void pause_overlay::style_menu() {
    for (dock_button &b : m_dock) {
        const bool focused = b.entry == m_selected;
        b.body.back_color = focused ? color4f{ 1.f, 1.f, 1.f, 0.96f } : color4f{ 1.f, 1.f, 1.f, 0.1f };
        b.body.border_color = focused ? color4f{ 1.f, 1.f, 1.f, 1.f } : color4f{ 1.f, 1.f, 1.f, 0.26f };
        b.glyph.fore_color = focused ? k_ink : k_text;
        b.caption.fore_color = focused ? k_text : k_text_dim;
        std::string caption;
        switch (b.entry) {
        case k_entry_resume: caption = words("Resume"); break;
        case k_entry_home: caption = words("Home"); break;
        case k_entry_virtual_mouse: caption = words(virtual_mouse_caption(m_virtual_mouse)); break;
        case k_entry_frame_gen: caption = words(m_lsfg_enabled ? "Frame gen: On" : "Frame gen: Off"); break;
        case k_entry_close: caption = words("Close game"); break;
        default: break;
        }
        // (Fitted in bold, so the focus does not move its lines.)
        const uint16_t size = fit_text(b.caption, caption, 14, true, static_cast<uint16_t>(dock_step() - 10));
        b.caption.set_font(default_font_name, size, focused);
    }
    const auto style_card = [this](card &c, int entry, bool enabled) {
        const bool focused = entry == m_selected;
        c.body.back_color = focused ? k_glass_focused : k_glass;
        c.body.border_size = focused ? 2 : 1;
        c.body.border_color = focused ? k_rim_focused : k_rim;
        c.title.fore_color = enabled ? k_text : k_text_disabled;
        c.detail.fore_color = enabled ? k_text_dim : k_text_disabled;
        if (&c != &m_trophy_card)
            c.glyph.fore_color = enabled ? k_text : k_text_disabled;
    };
    style_card(m_trophy_card, k_entry_trophies, true);
    style_card(m_settings_card, k_entry_settings, true);
    style_card(m_cheats_card, k_entry_cheats, m_cheats_available);
    const std::string cheats = !m_cheats_available ? words("None for this game")
        : m_cheat_count == 1                       ? words("1 cheat")
                                                   : words_of("{} cheats", std::to_string(m_cheat_count));
    fit_text(m_cheats_card.detail, cheats, 13, false, k_small_card_text_w);

    m_game_title.set_text(m_game.title.empty() ? words("Paused") : m_game.title);
    m_game_detail.set_text(m_game.detail.empty() ? words("Paused") : m_game.detail + "      " + words("Paused"));

    if (m_trophies.available) {
        const int percent = m_trophies.total > 0 ? m_trophies.unlocked * 100 / m_trophies.total : 0;
        m_trophy_percent.set_text(std::to_string(percent) + "%");
        m_trophy_card.detail.set_text(words_of("{} of {} earned", std::to_string(m_trophies.unlocked), std::to_string(m_trophies.total)));
    } else {
        m_trophy_percent.set_text("");
        m_trophy_card.detail.set_text(words("This game has no trophies"));
    }
    for (size_t i = 0; i < m_recent_names.size(); ++i)
        m_recent_names[i].set_text(i < m_trophies.recent.size() ? m_trophies.recent[i].name : std::string());
    if (!m_list_mode)
        m_hints = { { "A", "Select" }, { "B", "Resume" } };
}

// The hints on a glass pill whose right edge is `right`, centred on `cy`:
// each a white disc with its button's letter, then the action.
void pause_overlay::layout_hints(int16_t right, int16_t cy) {
    constexpr int16_t d = 20, gap = 7, between = 20, pad = 14;
    constexpr uint16_t pill_h = 34;
    m_hint_count = std::min(m_hints.size(), m_hint_slots.size());
    // A label's text sits on its baseline, a font size below its top. A
    // glyph's own box (from the font) centres it: the letter in its disc by
    // its shape, the action by a capital's.
    const auto centred = [](label &l, char32_t glyph, float cx, float cy, bool by_width) {
        font *f = l.get_font();
        float ax = 0.f, ay = 0.f;
        const stbtt_aligned_quad q = f->get_char(glyph, ax, ay);
        const float px = f->get_size_px();
        const float x = by_width ? cx - (q.x0 + q.x1) * 0.5f : cx;
        const float y = cy - px - (q.y0 + q.y1) * 0.5f;
        // Whole pixels for the label, the rest as its text's own offset (a
        // float): rounding alone left the letter up to a pixel off centre.
        const float fx = std::floor(x), fy = std::floor(y);
        l.set_pos(static_cast<int16_t>(fx), static_cast<int16_t>(fy));
        l.horizontal_scroll_offset = fx - x;
        l.vertical_scroll_offset = fy - y;
    };
    uint16_t widths[4] = {};
    int total = 0;
    for (size_t i = 0; i < m_hint_count; ++i) {
        hint_slot &h = m_hint_slots[i];
        std::string action = words(m_hints[i].action);
        if (!action.empty() && action[0] >= 'a' && action[0] <= 'z')
            action[0] = static_cast<char>(action[0] - 'a' + 'A');
        h.letter.set_text(m_hints[i].button);
        h.caption.set_text(action);
        uint16_t w = 0, hgt = 0;
        h.caption.measure_text(w, hgt, true);
        widths[i] = w;
        total += d + gap + w + (i ? between : 0);
    }
    int x = right - total - pad;
    m_hint_pill.set_pos(static_cast<int16_t>(x - pad), static_cast<int16_t>(cy - pill_h / 2));
    m_hint_pill.set_size(static_cast<uint16_t>(total + pad * 2), pill_h);
    m_hint_pill.border_radius = pill_h / 2;
    for (size_t i = 0; i < m_hint_count; ++i) {
        hint_slot &h = m_hint_slots[i];
        if (i)
            x += between;
        h.circle.set_pos(static_cast<int16_t>(x), static_cast<int16_t>(cy - d / 2));
        h.circle.set_size(d, d);
        h.letter.set_size(d + 8, d + 8);
        const std::u32string letter = utf8_to_u32string(m_hints[i].button);
        centred(h.letter, letter.empty() ? U'A' : letter[0], x + d * 0.5f, cy, true);
        x += d + gap;
        h.caption.set_size(static_cast<uint16_t>(widths[i] + 4), 26);
        centred(h.caption, U'H', static_cast<float>(x), cy, false);
        x += widths[i];
    }
}

void pause_overlay::layout() {
    if (m_touch_mode) {
        layout_touch();
        return;
    }
    if (m_list_mode) {
        layout_list();
        return;
    }
    if (m_switch_menu) {
        layout_menu();
        return;
    }

    // The plain pause card (a lifecycle pause).
    const int16_t card_x = static_cast<int16_t>((virtual_width - k_card_w) / 2);
    const int16_t card_y = static_cast<int16_t>((virtual_height - k_card_h) / 2);
    m_card.set_pos(card_x, card_y);
    m_card.set_size(k_card_w, k_card_h);
    m_title_label.align_text(overlay_element::center);
    m_subtitle_label.align_text(overlay_element::center);
    m_title_label.set_pos(card_x, static_cast<int16_t>(card_y + 10));
    m_title_label.set_size(k_card_w, 26);
    m_subtitle_label.set_pos(card_x, static_cast<int16_t>(card_y + 38));
    m_subtitle_label.set_size(k_card_w, 22);
}

void pause_overlay::layout_menu() {
    style_menu();

    // The game, top left.
    m_icon_frame.set_pos(k_margin - 2, 28);
    m_icon_frame.set_size(68, 68);
    m_game_icon.set_pos(k_margin, 30);
    m_game_icon.set_size(64, 64);
    m_game_title.set_pos(k_margin + 82, 38);
    m_game_title.set_size(virtual_width - k_margin * 2 - 82, 28);
    m_game_detail.set_pos(k_margin + 82, 68);
    m_game_detail.set_size(virtual_width - k_margin * 2 - 82, 20);

    // Trophies: progress, then the newest three.
    m_trophy_card.body.set_pos(k_trophy_x, k_cards_y);
    m_trophy_card.body.set_size(k_trophy_w, k_cards_h);
    m_trophy_card.glyph.set_pos(k_trophy_x + 20, k_cards_y + 18);
    m_trophy_card.glyph.set_size(26, 26);
    m_trophy_card.title.set_pos(k_trophy_x + 54, k_cards_y + 18);
    m_trophy_card.title.set_size(240, 26);
    m_trophy_percent.set_pos(k_trophy_x + 20, k_cards_y + 18);
    m_trophy_percent.set_size(k_trophy_w - 40, 26);
    m_trophy_track.set_pos(k_trophy_x + 20, k_cards_y + 56);
    m_trophy_track.set_size(k_trophy_w - 40, 8);
    const float fraction = m_trophies.total > 0 ? static_cast<float>(m_trophies.unlocked) / m_trophies.total : 0.f;
    m_trophy_fill.set_pos(k_trophy_x + 20, k_cards_y + 56);
    m_trophy_fill.set_size(static_cast<uint16_t>(std::max(8.f, (k_trophy_w - 40) * fraction)), 8);
    m_trophy_card.detail.set_pos(k_trophy_x + 20, k_cards_y + 70);
    m_trophy_card.detail.set_size(k_trophy_w - 40, 20);
    for (size_t i = 0; i < m_recent_icons.size(); ++i) {
        const int16_t slot_x = static_cast<int16_t>(k_trophy_x + 20 + static_cast<int>(i) * 132);
        m_recent_icons[i].set_pos(static_cast<int16_t>(slot_x + 40), k_cards_y + 102);
        m_recent_icons[i].set_size(48, 48);
        m_recent_names[i].set_pos(slot_x, k_cards_y + 156);
        m_recent_names[i].set_size(128, 20);
    }

    // Settings and cheats: a glyph and their names, centred.
    const auto place_small = [](card &c, int16_t x) {
        c.body.set_pos(x, k_cards_y);
        c.body.set_size(k_small_card_w, k_cards_h);
        c.glyph.set_pos(static_cast<int16_t>(x + (k_small_card_w - 48) / 2), k_cards_y + 42);
        c.glyph.set_size(48, 48);
        c.title.set_pos(x, k_cards_y + 112);
        c.title.set_size(k_small_card_w, 26);
        c.detail.set_pos(x, k_cards_y + 142);
        c.detail.set_size(k_small_card_w, 20);
    };
    place_small(m_settings_card, k_settings_x);
    place_small(m_cheats_card, k_cheats_x);

    // The dock, centred under the cards.
    const int count = static_cast<int>(m_dock.size());
    for (int i = 0; i < count; ++i) {
        dock_button &b = m_dock[static_cast<size_t>(i)];
        const int cx = virtual_width / 2 + static_cast<int>((i - (count - 1) * 0.5f) * dock_step());
        b.body.set_pos(static_cast<int16_t>(cx - k_dock_d / 2), k_dock_y);
        b.body.set_size(k_dock_d, k_dock_d);
        b.glyph.set_pos(static_cast<int16_t>(cx - 16), k_dock_y + k_dock_d / 2 - 16);
        b.glyph.set_size(32, 32);
        b.caption.set_pos(static_cast<int16_t>(cx - (dock_step() - 10) / 2), k_dock_y + k_dock_d + 10);
        b.caption.set_size(static_cast<uint16_t>(dock_step() - 10), 22);
    }

    m_hint_label.set_pos(k_margin, virtual_height - 46);
    m_hint_label.set_size(virtual_width - k_margin * 2, 20);
    layout_hints(static_cast<int16_t>(virtual_width - 30), static_cast<int16_t>(virtual_height - 36));
}

// Touch buttons: the paused game with little over it. The title and the
// panels' tabs sit at the top, the buttons at the bottom right, each out of
// the way while the ring is near it, so every part of the screen can be
// reached.
void pause_overlay::layout_touch() {
    const float rx = m_touch.ring_x, ry = m_touch.ring_y;
    const auto near = [rx, ry](const overlay_element &e) {
        constexpr float reach = 34.f;
        return rx > e.x - reach && rx < e.x + e.w + reach && ry > e.y - reach && ry < e.y + e.h + reach;
    };

    m_shade_top.set_pos(0, 0);
    m_shade_top.set_size(virtual_width, 54);
    m_shade_bottom.set_pos(0, 445);
    m_shade_bottom.set_size(virtual_width, virtual_height - 445);
    m_pad_rim.set_pos(3, 54);
    m_pad_rim.set_size(virtual_width - 6, 391);

    constexpr int16_t bar_y = 16;
    constexpr uint16_t bar_h = 40;
    constexpr float bar_cy = bar_y + bar_h * 0.5f;

    // The title and how many there are, top left.
    m_touch_title.set_text(words("Touch buttons"));
    m_touch_count.set_text(m_touch.count > 0 ? words_of("{} of {}", std::to_string(m_touch.count), std::to_string(m_touch.max)) : std::string());
    const uint16_t title_w = text_width(m_touch_title);
    const uint16_t count_w = m_touch.count > 0 ? text_width(m_touch_count) : 0;
    m_touch_bar.set_pos(20, bar_y);
    m_touch_bar.set_size(static_cast<uint16_t>(20 + title_w + (count_w ? 14 + count_w : 0) + 20), bar_h);
    place_text(m_touch_title, 40.f, bar_cy, text_place::from_left);
    place_text(m_touch_count, 40.f + title_w + 14.f, bar_cy, text_place::from_left);

    // The two panels, top right; the shown one white, as a tab bar's.
    m_tab_labels[0].set_text(words("Touchscreen"));
    m_tab_labels[1].set_text(words("Rear touchpad"));
    for (int i = 0; i < 2; ++i) {
        const bool shown = (i == 1) == m_touch.rear;
        m_tab_labels[static_cast<size_t>(i)].set_font(default_font_name, 13, shown);
        m_tab_labels[static_cast<size_t>(i)].fore_color = shown ? k_ink : k_text_dim;
    }
    constexpr uint16_t d = 20;
    const uint16_t tab0_w = static_cast<uint16_t>(text_width(m_tab_labels[0]) + 30);
    const uint16_t tab1_w = static_cast<uint16_t>(text_width(m_tab_labels[1]) + 30);
    const uint16_t pill_w = static_cast<uint16_t>(12 + d + 10 + tab0_w + 2 + tab1_w + 5);
    const int16_t pill_x = static_cast<int16_t>(virtual_width - 20 - pill_w);
    m_tab_pill.set_pos(pill_x, bar_y);
    m_tab_pill.set_size(pill_w, bar_h);
    place_circle(m_tab_button.circle, pill_x + 12.f + d * 0.5f, bar_cy, d);
    place_text(m_tab_button.letter, m_tab_button.circle.x + d * 0.5f, m_tab_button.circle.y + d * 0.5f, text_place::badge);
    const float tab0_x = pill_x + 12.f + d + 10.f;
    const float tab1_x = tab0_x + tab0_w + 2.f;
    m_tab_active.set_pos(static_cast<int16_t>(m_touch.rear ? tab1_x : tab0_x), bar_y + 5);
    m_tab_active.set_size(m_touch.rear ? tab1_w : tab0_w, bar_h - 10);
    place_text(m_tab_labels[0], tab0_x + tab0_w * 0.5f, bar_cy, text_place::centred);
    place_text(m_tab_labels[1], tab1_x + tab1_w * 0.5f, bar_cy, text_place::centred);

    // The buttons, or (while one is awaited) what to do, bottom right.
    const int16_t hints_right = static_cast<int16_t>(virtual_width - 30);
    const int16_t hints_cy = static_cast<int16_t>(virtual_height - 36);
    if (m_touch.listening) {
        m_hint_count = 0;
        m_touch_prompt.set_text(words("Press the button for this spot"));
        const uint16_t prompt_w = text_width(m_touch_prompt);
        constexpr uint16_t pill_h = 34;
        const int16_t x = static_cast<int16_t>(hints_right - prompt_w - 20);
        m_hint_pill.set_pos(static_cast<int16_t>(x - 20), static_cast<int16_t>(hints_cy - pill_h / 2));
        m_hint_pill.set_size(static_cast<uint16_t>(prompt_w + 40), pill_h);
        m_hint_pill.border_radius = pill_h / 2;
        place_text(m_touch_prompt, x, hints_cy, text_place::from_left);
    } else {
        layout_hints(hints_right, hints_cy);
    }

    m_bar_shown = !near(m_touch_bar);
    m_tabs_shown = !near(m_tab_pill);
    m_hints_shown = !near(m_hint_pill);

    // The spots: the focused one ringed in the accent, as a selection.
    for (size_t i = 0; i < m_spots.size() && i < m_touch.spots.size(); ++i) {
        spot_slot &s = m_spots[i];
        const touch_spot &spot = m_touch.spots[i];
        const bool focused = static_cast<int>(i) == m_touch.focused;
        // Glass over the game (darker than the dock's, which sits on the dimmed
        // menu, so a bright scene leaves it readable).
        place_circle(s.disc, spot.x, spot.y, 40.f);
        // The name and the picture on the disc's own centre (it sits on whole pixels).
        const float cx = s.disc.x + s.disc.w * 0.5f, cy = s.disc.y + s.disc.h * 0.5f;
        s.disc.back_color = focused ? color4f{ 1.f, 1.f, 1.f, 0.96f } : k_glass;
        s.disc.border_color = focused ? color4f{ 1.f, 1.f, 1.f, 1.f } : color4f{ 1.f, 1.f, 1.f, 0.3f };
        s.name.set_font(default_font_name, spot.name.size() > 1 ? 13 : 15, true);
        s.name.fore_color = focused ? k_ink : k_text;
        s.name.set_text(spot.name);
        place_text(s.name, cx, cy, text_place::badge);
        s.glyph.fore_color = focused ? k_ink : k_text;
        s.glyph.set_pos(static_cast<int16_t>(cx - 10.f), static_cast<int16_t>(cy - 10.f));
        s.glyph.set_size(20, 20);
    }

    // The ring: white, or the accent (breathing) while it waits for a button.
    const float ring_d = 52.f + (m_touch.listening ? 8.f * m_touch.pulse : 0.f);
    place_circle(m_ring, rx, ry, ring_d);
    m_ring.back_color = m_touch.listening ? color4f{ k_accent.r, k_accent.g, k_accent.b, 0.22f } : color4f{ 1.f, 1.f, 1.f, 0.06f };
    m_ring.border_color = m_touch.listening ? k_accent : k_rim_focused;
    place_circle(m_ring_dot, rx, ry, 6.f);
}

int pause_overlay::touch_editor_tab_at(float x, float y) const {
    std::lock_guard lock(m_mutex);
    const overlay_element &pill = m_tab_pill;
    if (!m_touch_mode || !m_tabs_shown || x < pill.x || y < pill.y || x >= pill.x + pill.w || y >= pill.y + pill.h)
        return -1;
    // The Y button switches; a tab picks itself.
    if (x < m_tab_labels[0].x - 4)
        return m_touch.rear ? 0 : 1;
    const float between = (m_tab_labels[0].x + m_tab_labels[0].w + m_tab_labels[1].x) * 0.5f;
    return x < between ? 0 : 1;
}

std::string pause_overlay::touch_editor_hint_at(float x, float y) const {
    std::lock_guard lock(m_mutex);
    const overlay_element &pill = m_hint_pill;
    if (!m_touch_mode || !m_hints_shown || m_touch.listening || x < pill.x || y < pill.y || x >= pill.x + pill.w || y >= pill.y + pill.h)
        return {};
    // Each hint from its disc to the end of its words, and half the gap either side.
    for (size_t i = 0; i < m_hint_count; ++i) {
        const float left = i == 0 ? pill.x : m_hint_slots[i].circle.x - 10.f;
        const float right = i + 1 == m_hint_count ? pill.x + pill.w : m_hint_slots[i + 1].circle.x - 10.f;
        if (x >= left && x < right)
            return m_hints[i].button;
    }
    return {};
}

void pause_overlay::set_touch_editor(const touch_editor_view &view) {
    // Pictures from the card before the render lock, as the lists do.
    std::array<const image_info *, 8> glyphs{};
    for (size_t i = 0; i < glyphs.size() && i < view.spots.size(); ++i)
        if (!view.spots[i].glyph.empty())
            glyphs[i] = glyph(view.spots[i].glyph.c_str());
    {
        std::lock_guard lock(m_mutex);
        if (!m_touch_mode) {
            m_touch_mode = true;
            // The game is what is being worked on: it stays bright.
            m_bg_dimmer.back_color = { 0.01f, 0.02f, 0.04f, 0.22f };
            m_bg_dimmer.refresh();
        }
        m_touch = view;
        if (m_touch.spots.size() > m_spots.size())
            m_touch.spots.resize(m_spots.size());
        for (size_t i = 0; i < m_spots.size(); ++i) {
            spot_slot &s = m_spots[i];
            s.has_glyph = i < m_touch.spots.size() && glyphs[i] != nullptr;
            if (s.has_glyph)
                s.glyph.set_raw_image(glyphs[i]);
            else
                s.glyph.clear_image();
        }
        m_hints = m_touch.hints;
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::leave_touch_mode() {
    if (!m_touch_mode)
        return;
    m_touch_mode = false;
    m_touch = {};
    m_bg_dimmer.back_color = k_menu_dim;
    m_bg_dimmer.refresh();
}

void pause_overlay::close_touch_editor() {
    {
        std::lock_guard lock(m_mutex);
        if (!m_touch_mode)
            return;
        leave_touch_mode();
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

int pause_overlay::switch_menu_neighbour(int entry, int dx, int dy) const {
    std::lock_guard lock(m_mutex);
    std::vector<int> cards = { k_entry_trophies, k_entry_settings };
    if (m_cheats_available)
        cards.push_back(k_entry_cheats);
    std::vector<int> dock;
    for (const dock_button &b : m_dock)
        dock.push_back(b.entry);
    const auto in = [](const std::vector<int> &row, int e) {
        return static_cast<int>(std::find(row.begin(), row.end(), e) - row.begin());
    };
    const bool on_cards = in(cards, entry) < static_cast<int>(cards.size());
    const std::vector<int> &row = on_cards ? cards : dock;
    const int at = std::min(in(row, entry), static_cast<int>(row.size()) - 1);
    if (dx != 0) {
        const int next = at + dx;
        return next >= 0 && next < static_cast<int>(row.size()) ? row[static_cast<size_t>(next)] : -1;
    }
    if (dy != 0) {
        if ((dy < 0) != on_cards) {
            // To the other row, about where this one is.
            const std::vector<int> &other = on_cards ? dock : cards;
            const float place = row.size() > 1 ? static_cast<float>(at) / (row.size() - 1) : 0.f;
            const int index = static_cast<int>(std::lround(place * (other.size() - 1)));
            return other[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(other.size()) - 1))];
        }
    }
    return -1;
}

int pause_overlay::scrolled_top(int selected, int top) const {
    const int count = static_cast<int>(m_list_rows.size());
    if (count <= 0)
        return 0;
    if (selected < top)
        top = selected;
    const int rows = visible_rows();
    if (selected >= top + rows)
        top = selected - rows + 1;
    return std::clamp(top, 0, std::max(0, count - rows));
}

void pause_overlay::clamp_list_scroll() {
    const int count = static_cast<int>(m_list_rows.size());
    if (count <= 0) {
        m_list_selected = 0;
        m_list_top = 0;
        return;
    }
    m_list_selected = std::clamp(m_list_selected, 0, count - 1);
    const int top = scrolled_top(m_list_selected, m_list_top);
    if (top != m_list_top) {
        m_list_top = top;
        m_list_pos = static_cast<float>(top * row_height());
    }
}

float pause_overlay::max_list_pos() const {
    const int count = static_cast<int>(m_list_rows.size());
    return static_cast<float>(std::max(0, count - visible_rows()) * row_height());
}

int pause_overlay::top_for_pos(float pos) const {
    const int count = static_cast<int>(m_list_rows.size());
    const int top = static_cast<int>(std::floor(pos / row_height()));
    return std::clamp(top, 0, std::max(0, count - visible_rows()));
}

const image_info *pause_overlay::cached_icon(const std::string &path) const {
    const auto entry = m_icon_cache.find(path);
    return entry == m_icon_cache.end() ? nullptr : entry->second.get();
}

const image_info *pause_overlay::load_cached_icon(const std::string &path) {
    if (path.empty())
        return nullptr;
    if (const auto entry = m_icon_cache.find(path); entry != m_icon_cache.end())
        return entry->second.get();
    if (m_icon_cache.size() >= k_icon_cache_max)
        return nullptr;
    // A trophy conf directory can be missing an individual TROPnnn.PNG. Cache
    // the failure too so a broken path is not re-read on every scroll step.
    auto image = std::make_unique<image_info>(path);
    if (!image->get_data() || image->w <= 0)
        image.reset();
    const image_info *result = image.get();
    m_icon_cache.emplace(path, std::move(image));
    return result;
}

namespace {
bool inside_element(const overlay_element &e, float x, float y) {
    return x >= e.x && y >= e.y && x < e.x + e.w && y < e.y + e.h;
}
} // namespace

int pause_overlay::switch_menu_entry_at(float x, float y) const {
    std::lock_guard lock(m_mutex);
    if (!m_switch_menu || m_list_mode)
        return -1;
    if (inside_element(m_trophy_card.body, x, y))
        return k_entry_trophies;
    if (inside_element(m_settings_card.body, x, y))
        return k_entry_settings;
    if (m_cheats_available && inside_element(m_cheats_card.body, x, y))
        return k_entry_cheats;
    for (const dock_button &b : m_dock) {
        // The round button and its caption under it.
        if (x >= b.body.x - 20 && x < b.body.x + b.body.w + 20 && y >= b.body.y - 6 && y < b.caption.y + b.caption.h)
            return b.entry;
    }
    return -1;
}

int pause_overlay::list_row_at(float x, float y) const {
    std::lock_guard lock(m_mutex);
    if (!m_list_mode)
        return -1;
    const int count = static_cast<int>(m_list_rows.size());
    const auto &first = m_list_slots[0].highlight;
    const float top = list_first_row_y(), bottom = top + visible_rows() * row_height();
    if (x < first.x || x >= first.x + first.w || y < top || y >= bottom)
        return -1;
    const float in_list = y - top + m_list_pos;
    const int index = static_cast<int>(std::floor(in_list / row_height()));
    if (index < 0 || index >= count || in_list - index * row_height() >= row_height() - 6)
        return -1;
    return index;
}

float pause_overlay::list_scroll() const {
    std::lock_guard lock(m_mutex);
    return m_list_pos;
}

float pause_overlay::list_scroll_max() const {
    std::lock_guard lock(m_mutex);
    return max_list_pos();
}

float pause_overlay::list_row_pitch() const {
    std::lock_guard lock(m_mutex);
    return row_height();
}

void pause_overlay::list_rows_in_view(int &first, int &last) const {
    std::lock_guard lock(m_mutex);
    const int count = static_cast<int>(m_list_rows.size());
    const float row_h = row_height();
    const float pos = std::clamp(m_list_pos, 0.f, max_list_pos());
    first = std::clamp(static_cast<int>(std::ceil((pos - 1.f) / row_h)), 0, std::max(0, count - 1));
    last = std::clamp(static_cast<int>(std::floor((pos + visible_rows() * row_h + 1.f) / row_h)) - 1, first, std::max(0, count - 1));
}

bool pause_overlay::list_row_steps(int row) const {
    std::lock_guard lock(m_mutex);
    if (!m_list_mode || row < 0 || row >= static_cast<int>(m_list_rows.size()))
        return false;
    const list_row &r = m_list_rows[static_cast<size_t>(row)];
    return r.adjustable && !r.dimmed && r.value != "On" && r.value != "Off";
}

int pause_overlay::list_tap_direction(int row, float x) const {
    std::lock_guard lock(m_mutex);
    const int slot_index = row - m_list_top;
    if (slot_index < 0 || slot_index >= static_cast<int>(m_list_slots.size()))
        return 1;
    const list_slot &slot = m_list_slots[static_cast<size_t>(slot_index)];
    if (!slot.arrows)
        return 1;
    // The left arrow and a finger's width around it.
    return x >= slot.arrow_left.x - 24 && x < slot.arrow_left.x + slot.arrow_left.w + 16 ? -1 : 1;
}

void pause_overlay::set_list_scroll(float pixels) {
    if (!m_list_mode)
        return;
    // As set_list: decode the rows coming into view before the render lock.
    const int top = top_for_pos(pixels);
    preload_icons(m_list_rows, top);
    {
        std::lock_guard lock(m_mutex);
        if (pixels == m_list_pos)
            return;
        m_list_pos = pixels;
        if (top != m_list_top) {
            m_list_top = top;
            rebuild_list_slots();
            layout();
            rebuild_list_slots();
            refresh_elements();
        } else {
            place_scroll_thumb();
            m_scroll_thumb.refresh();
        }
    }
    overlay::refresh();
}

int pause_overlay::list_visible_rows() const {
    std::lock_guard lock(m_mutex);
    return visible_rows();
}

void pause_overlay::preload_icons(const std::vector<list_row> &rows, int top) {
    const int count = static_cast<int>(rows.size());
    for (int i = 0; i <= k_list_visible_rows; ++i) {
        const int index = top + i;
        if (index >= 0 && index < count)
            load_cached_icon(rows[static_cast<size_t>(index)].icon_path);
    }
}

void pause_overlay::layout_list() {
    constexpr int16_t card_x = static_cast<int16_t>((virtual_width - k_list_card_w) / 2);
    constexpr int16_t card_y = list_card_y();
    constexpr int16_t first_row_y = list_first_row_y();
    constexpr uint16_t row_w = k_list_card_w - 40;

    m_card.set_pos(card_x, card_y);
    m_card.set_size(k_list_card_w, k_list_card_h);

    m_title_label.align_text(overlay_element::left);
    m_subtitle_label.align_text(overlay_element::left);
    m_title_label.set_pos(static_cast<int16_t>(card_x + 26), static_cast<int16_t>(card_y + 18));
    m_title_label.set_size(k_list_card_w - 52, 28);
    m_subtitle_label.set_pos(static_cast<int16_t>(card_x + 26), static_cast<int16_t>(card_y + k_list_card_h - 34));
    m_subtitle_label.set_size(k_list_card_w - 52, 22);
    layout_hints(static_cast<int16_t>(virtual_width - 30), static_cast<int16_t>(virtual_height - 36));

    m_list_empty_label.set_pos(card_x, static_cast<int16_t>(card_y + k_list_card_h / 2 - 12));
    m_list_empty_label.set_size(k_list_card_w, 26);

    // Right-aligned on the title row.
    m_list_status.set_pos(card_x, static_cast<int16_t>(card_y + 22));
    m_list_status.set_size(static_cast<uint16_t>(k_list_card_w - 26), 22);

    const int count = static_cast<int>(m_list_rows.size());
    const int rows = visible_rows();
    const uint16_t row_h = row_height();
    const bool scrollable = count > rows;
    const uint16_t content_w = static_cast<uint16_t>(scrollable ? row_w - 14 : row_w);

    for (int i = 0; i <= rows; ++i) {
        auto &slot = m_list_slots[static_cast<size_t>(i)];
        const int16_t row_y = static_cast<int16_t>(first_row_y + i * row_h);

        slot.highlight.set_pos(static_cast<int16_t>(card_x + 20), row_y);
        slot.highlight.set_size(content_w, row_h - 6);
        if (m_list_top + i == m_list_selected) {
            m_list_highlight.set_pos(static_cast<int16_t>(card_x + 20), row_y);
            m_list_highlight.set_size(content_w, static_cast<uint16_t>(row_h - 6));
            m_list_highlight.border_radius = 12;
            m_list_highlight.refresh();
            m_list_bar.set_pos(static_cast<int16_t>(card_x + 26), static_cast<int16_t>(row_y + 12));
            m_list_bar.set_size(4, static_cast<uint16_t>(std::max(4, row_h - 30)));
            m_list_bar.refresh();
        }
        slot.separator.set_pos(static_cast<int16_t>(card_x + 34), static_cast<int16_t>(row_y + row_h - 3));
        slot.separator.set_size(static_cast<uint16_t>(content_w - 28), 1);

        const bool has_icon = (m_list_top + i) < count
            && !m_list_rows[static_cast<size_t>(m_list_top + i)].icon_path.empty();
        // (One-line rows leave room for the blue bar, as Vista's Settings do.)
        const uint16_t text_inset = has_icon ? 74 : m_list_compact ? 24 : 16;
        const int16_t text_x = static_cast<int16_t>(card_x + 20 + text_inset);
        const uint16_t text_w = static_cast<uint16_t>(content_w - text_inset - 14);
        const int16_t right = static_cast<int16_t>(card_x + 20 + content_w - 14);

        slot.icon.set_pos(static_cast<int16_t>(card_x + 30), static_cast<int16_t>(row_y + 5));
        slot.icon.set_size(56, 56);

        if (m_list_compact) {
            const int16_t mid = static_cast<int16_t>(row_y + (row_h - 6) / 2);
            slot.primary.set_pos(text_x, static_cast<int16_t>(mid - 11));
            slot.primary.set_size(static_cast<uint16_t>(text_w * 3 / 5), 22);
            // A switch at the right, or the value with arrows either side.
            slot.toggle_track.set_pos(static_cast<int16_t>(right - 44), static_cast<int16_t>(mid - 11));
            slot.toggle_track.set_size(44, 22);
            slot.value.set_pos(text_x, static_cast<int16_t>(mid - 11));
            slot.value.set_size(static_cast<uint16_t>(text_w - (slot.arrows ? 24 : 0)), 22);
            slot.arrow_right.set_pos(static_cast<int16_t>(right - 14), static_cast<int16_t>(mid - 7));
            slot.arrow_right.set_size(14, 14);
            uint16_t value_w = 0, value_h = 0;
            slot.value.measure_text(value_w, value_h);
            slot.arrow_left.set_pos(static_cast<int16_t>(right - 24 - value_w - 22), static_cast<int16_t>(mid - 7));
            slot.arrow_left.set_size(14, 14);
        } else {
            slot.primary.set_pos(text_x, static_cast<int16_t>(row_y + 11));
            slot.primary.set_size(static_cast<uint16_t>(text_w * 2 / 3), 22);
            slot.secondary.set_pos(text_x, static_cast<int16_t>(row_y + 37));
            slot.secondary.set_size(text_w, 20);
            // A trophy's grade cup at the right, centred on the row; its date
            // (once earned) ends before it.
            const bool has_badge = (m_list_top + i) < count && !m_list_rows[static_cast<size_t>(m_list_top + i)].badge.empty();
            slot.badge.set_pos(static_cast<int16_t>(right - 30), static_cast<int16_t>(row_y + (row_h - 6) / 2 - 15));
            slot.badge.set_size(30, 30);
            slot.value.set_pos(text_x, static_cast<int16_t>(row_y + 13));
            slot.value.set_size(static_cast<uint16_t>(text_w - (has_badge ? 42 : 0)), 22);
        }
    }

    const int16_t track_x = static_cast<int16_t>(card_x + k_list_card_w - 30);
    m_scroll_track.set_pos(track_x, first_row_y);
    m_scroll_track.set_size(4, static_cast<uint16_t>(rows * row_h - 6));
    place_scroll_thumb();
}

// The thumb follows the pixel position (and shrinks while pulled past an end).
void pause_overlay::place_scroll_thumb() {
    const int count = static_cast<int>(m_list_rows.size());
    const int rows = visible_rows();
    if (count <= rows)
        return;
    const int16_t track_x = m_scroll_track.x;
    const int track_h = rows * row_height() - 6;
    int thumb_h = std::max(24, track_h * rows / count);
    const float span = std::max(1.f, max_list_pos());
    const float over = m_list_pos < 0.f ? -m_list_pos : std::max(0.f, m_list_pos - span);
    thumb_h = std::max(12, thumb_h - static_cast<int>(over * 0.5f));
    const float t = std::clamp(m_list_pos / span, 0.f, 1.f);
    m_scroll_thumb.set_pos(track_x, static_cast<int16_t>(list_first_row_y() + (track_h - thumb_h) * t));
    m_scroll_thumb.set_size(4, static_cast<uint16_t>(thumb_h));
}

// Pushes the currently scrolled window of rows into the fixed slot pool. The
// slots (and their image_info objects) are reused rather than recreated so the
// overlay renderers' texture cache, which is keyed on the image_info address and
// only cleared at teardown, stays bounded.
void pause_overlay::rebuild_list_slots() {
    const int count = static_cast<int>(m_list_rows.size());

    for (int i = 0; i <= visible_rows(); ++i) {
        auto &slot = m_list_slots[static_cast<size_t>(i)];
        const int index = m_list_top + i;
        slot.toggle = false;
        slot.arrows = false;
        if (index >= count) {
            slot.primary.set_text("");
            slot.secondary.set_text("");
            slot.value.set_text("");
            slot.icon.clear_image();
            slot.icon_bound = false;
            slot.badge.clear_image();
            slot.badge_bound = false;
            continue;
        }

        const list_row &row = m_list_rows[static_cast<size_t>(index)];
        const bool current = index == m_list_selected;
        slot.primary.set_text(words(row.primary));
        slot.primary.fore_color = row.dimmed ? k_text_disabled : k_text;
        slot.primary.set_font(default_font_name, 15, !m_list_compact && (current || !row.dimmed));
        slot.secondary.set_text(row.secondary);
        slot.secondary.fore_color = row.dimmed ? k_text_disabled : k_text_dim;
        slot.value.set_text(words(row.value));
        slot.value.fore_color = row.dimmed ? k_text_disabled : (current && row.adjustable ? k_text : k_value);
        slot.toggle = row.adjustable && (row.value == "On" || row.value == "Off");
        slot.arrows = row.adjustable && !slot.toggle && current && !row.dimmed;
        if (slot.toggle) {
            const bool on = row.value == "On";
            slot.toggle_track.back_color = row.dimmed ? color4f{ 1.f, 1.f, 1.f, 0.08f }
                : on                                 ? k_accent
                                                     : color4f{ 1.f, 1.f, 1.f, 0.2f };
            slot.toggle_knob.set_pos(static_cast<int16_t>(slot.toggle_track.x + (on ? 24 : 2)), static_cast<int16_t>(slot.toggle_track.y + 2));
            slot.toggle_knob.set_size(18, 18);
            slot.toggle_knob.back_color = { 1.f, 1.f, 1.f, row.dimmed ? 0.4f : 1.f };
        }

        const image_info *badge = row.badge.empty() ? nullptr : glyph(row.badge.c_str());
        slot.badge_bound = badge != nullptr;
        if (badge) {
            slot.badge.set_raw_image(badge);
            slot.badge.fore_color = { 1.f, 1.f, 1.f, row.dimmed ? 0.5f : 1.f };
        } else {
            slot.badge.clear_image();
        }

        const image_info *icon = row.icon_path.empty() ? nullptr : cached_icon(row.icon_path);
        slot.icon_bound = icon != nullptr;
        if (icon)
            slot.icon.set_raw_image(icon);
        else
            slot.icon.clear_image();
    }
}

void pause_overlay::refresh_elements() {
    for (overlay_element *e : std::initializer_list<overlay_element *>{ &m_card, &m_selection, &m_title_label, &m_subtitle_label,
             &m_hint_label, &m_icon_frame, &m_game_icon, &m_game_title, &m_game_detail, &m_trophy_percent, &m_trophy_track,
             &m_trophy_fill, &m_list_empty_label, &m_list_status, &m_scroll_track, &m_scroll_thumb })
        e->refresh();
    m_hint_pill.refresh();
    for (hint_slot &h : m_hint_slots) {
        h.circle.refresh();
        h.letter.refresh();
        h.caption.refresh();
    }
    for (card *c : { &m_trophy_card, &m_settings_card, &m_cheats_card }) {
        c->body.refresh();
        c->glyph.refresh();
        c->title.refresh();
        c->detail.refresh();
    }
    for (size_t i = 0; i < m_recent_icons.size(); ++i) {
        m_recent_icons[i].refresh();
        m_recent_names[i].refresh();
    }
    for (dock_button &b : m_dock) {
        b.body.refresh();
        b.glyph.refresh();
        b.caption.refresh();
    }
    for (auto &entry : m_menu_labels)
        entry.refresh();
    for (spot_slot &s : m_spots) {
        s.disc.refresh();
        s.name.refresh();
        s.glyph.refresh();
    }
    for (overlay_element *e : std::initializer_list<overlay_element *>{ &m_ring, &m_ring_dot, &m_touch_bar, &m_touch_title,
             &m_touch_count, &m_tab_pill, &m_tab_active, &m_tab_labels[0], &m_tab_labels[1], &m_tab_button.circle,
             &m_tab_button.letter, &m_pad_rim, &m_shade_top, &m_shade_bottom, &m_touch_prompt })
        e->refresh();
    for (auto &slot : m_list_slots) {
        slot.highlight.refresh();
        slot.separator.refresh();
        slot.toggle_track.refresh();
        slot.toggle_knob.refresh();
        slot.arrow_left.refresh();
        slot.arrow_right.refresh();
        slot.icon.refresh();
        slot.badge.refresh();
        slot.primary.refresh();
        slot.secondary.refresh();
        slot.value.refresh();
    }
}

void pause_overlay::set_switch_menu(bool enabled, int selected,
    bool lsfg_available, bool lsfg_enabled, int virtual_mouse) {
    {
        std::lock_guard lock(m_mutex);
        leave_touch_mode();
        m_switch_menu = enabled;
        m_list_mode = false;
        m_list_rows.clear();
        m_list_title.clear();
        m_list_pos = 0.f;
        const bool rebuild = m_lsfg_available != lsfg_available || m_dock.empty();
        m_lsfg_available = lsfg_available;
        m_lsfg_enabled = lsfg_enabled;
        m_virtual_mouse = virtual_mouse;
        m_selected = std::clamp(selected, 0, k_menu_entries - 1);
        if (rebuild)
            build_dock();
        if (!m_switch_menu) {
            m_title_label.set_text(lang::get(lang::str::emulation_paused));
            m_subtitle_label.set_text(lang::get(lang::str::press_ps_to_continue));
        }
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_switch_menu_lsfg(bool available, bool enabled) {
    {
        std::lock_guard lock(m_mutex);
        const bool rebuild = m_lsfg_available != available;
        m_lsfg_available = available;
        m_lsfg_enabled = enabled;
        if (rebuild)
            build_dock();
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_switch_menu_virtual_mouse(int mode) {
    {
        std::lock_guard lock(m_mutex);
        m_virtual_mouse = mode;
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_switch_menu_cheats(bool available, int count) {
    {
        std::lock_guard lock(m_mutex);
        m_cheats_available = available;
        m_cheat_count = count;
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_switch_menu_game(const quick_menu_game &game) {
    // Decoded before the lock, as for the lists.
    const image_info *icon = load_cached_icon(game.icon_path);
    {
        std::lock_guard lock(m_mutex);
        m_game = game;
        m_game_icon_bound = icon != nullptr;
        if (icon)
            m_game_icon.set_raw_image(icon);
        else
            m_game_icon.clear_image();
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_switch_menu_trophies(const quick_menu_trophies &trophies) {
    std::array<const image_info *, 3> icons{};
    for (size_t i = 0; i < icons.size() && i < trophies.recent.size(); ++i)
        icons[i] = load_cached_icon(trophies.recent[i].icon_path);
    {
        std::lock_guard lock(m_mutex);
        m_trophies = trophies;
        if (m_trophies.recent.size() > m_recent_icons.size())
            m_trophies.recent.resize(m_recent_icons.size());
        const image_info *cup = glyph("qm_trophy.png");
        if (cup)
            m_trophy_card.glyph.set_raw_image(cup);
        for (size_t i = 0; i < m_recent_icons.size(); ++i) {
            m_recent_bound[i] = icons[i] != nullptr;
            if (icons[i])
                m_recent_icons[i].set_raw_image(icons[i]);
            else
                m_recent_icons[i].clear_image();
        }
        if (const image_info *g = glyph("qm_settings.png"))
            m_settings_card.glyph.set_raw_image(g);
        if (const image_info *g = glyph("qm_cheats.png"))
            m_cheats_card.glyph.set_raw_image(g);
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_switch_menu_selection(int selected) {
    {
        std::lock_guard lock(m_mutex);
        if (!m_switch_menu || m_list_mode)
            return;
        const int next = std::clamp(selected, 0, k_menu_entries - 1);
        if (next == m_selected)
            return;
        m_selected = next;
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_list(const std::string &title, const std::string &subtitle,
    std::vector<list_row> rows, int selected, std::vector<button_hint> hints) {
    // m_list_* and m_icon_cache are written only from the frontend thread, so
    // the scroll window can be resolved and its icons decoded here. Reading the
    // SD card under m_mutex would stall the render thread in get_compiled().
    const int count = static_cast<int>(rows.size());
    // One-line rows with no pictures (settings): more of them, closer together.
    const bool compact = count > 0 && std::none_of(rows.begin(), rows.end(), [](const list_row &r) {
        return !r.icon_path.empty() || !r.secondary.empty();
    });
    const int visible = compact ? k_list_compact_rows : k_list_visible_rows;
    const int wanted = count > 0 ? std::clamp(selected, 0, count - 1) : 0;
    // The same list again (a setting changed): it stays where it was scrolled.
    const bool same = m_list_mode && title == m_list_title && compact == m_list_compact;
    int top = std::clamp(std::max(0, wanted - visible + 1), 0, std::max(0, count - visible));
    if (same) {
        // (and down to the rows a setting turned on has brought under it)
        const int added = std::max(0, count - static_cast<int>(m_list_rows.size()));
        top = std::clamp(std::max(m_list_top, wanted + added - visible + 1), 0, std::max(0, count - visible));
    }
    preload_icons(rows, top);
    for (const list_row &row : rows)
        if (!row.badge.empty())
            glyph(row.badge.c_str());
    {
        std::lock_guard lock(m_mutex);
        leave_touch_mode();
        m_list_compact = compact;
        m_list_mode = true;
        m_switch_menu = true;
        m_list_rows = std::move(rows);
        m_list_selected = wanted;
        if (!same || m_list_top != top) {
            m_list_top = top;
            m_list_pos = static_cast<float>(top * row_height());
        }
        m_list_title = title;
        clamp_list_scroll();
        m_title_label.set_text(words(title));
        m_subtitle_label.set_text(subtitle);
        m_hints = std::move(hints);
        m_list_empty_label.set_text(words("Nothing to show here"));
        // A screen that wants a status sets it after this call.
        m_list_status_text.clear();
        m_list_status.set_text("");
        rebuild_list_slots();
        layout();
        rebuild_list_slots();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::set_list_status(const std::string &text) {
    {
        std::lock_guard lock(m_mutex);
        if (m_list_status_text == text)
            return;
        m_list_status_text = text;
        m_list_status.set_text(words(text));
        m_list_status.refresh();
    }
    overlay::refresh();
}

void pause_overlay::set_list_selection(int selected) {
    if (!m_list_mode)
        return;
    // Same reasoning as set_list: decode the newly exposed icons before locking.
    const int count = static_cast<int>(m_list_rows.size());
    if (count > 0)
        preload_icons(m_list_rows, scrolled_top(std::clamp(selected, 0, count - 1), m_list_top));
    {
        std::lock_guard lock(m_mutex);
        const int previous_top = m_list_top;
        const int previous = m_list_selected;
        m_list_selected = selected;
        clamp_list_scroll();
        if (m_list_selected == previous && m_list_top == previous_top)
            return;
        rebuild_list_slots();
        layout();
        rebuild_list_slots();
        refresh_elements();
    }
    overlay::refresh();
}

void pause_overlay::close_list() {
    {
        std::lock_guard lock(m_mutex);
        if (!m_list_mode)
            return;
        m_list_mode = false;
        m_list_rows.clear();
        m_list_title.clear();
        m_list_pos = 0.f;
        for (auto &slot : m_list_slots) {
            slot.icon.clear_image();
            slot.icon_bound = false;
        }
        layout();
        refresh_elements();
    }
    overlay::refresh();
}

// Glass: the SDF shape with a soft gloss on its upper part.
void pause_overlay::add_glass(compiled_resource &result, rounded_rect &rect, bool focused) {
    compiled_resource &compiled = rect.get_compiled();
    if (!compiled.draw_commands.empty()) {
        auto &config = compiled.draw_commands.front().config;
        if (config.active_effect == compiled_resource::effect_type::sdf) {
            config.effect.sdf.btn_gloss_height = 0.5f;
            config.effect.sdf.btn_gloss_opacity = focused ? 0.22f : 0.12f;
            config.effect.sdf.btn_gloss_bottom_opacity = 0.f;
        }
    }
    result.add(compiled);
}

compiled_resource pause_overlay::get_compiled() {
    std::lock_guard lock(m_mutex);
    compiled_resource result;

    if (!visible)
        return result;

    result.add(m_bg_dimmer.get_compiled());

    if (m_touch_mode) {
        if (m_touch.rear) {
            result.add(m_shade_top.get_compiled());
            result.add(m_shade_bottom.get_compiled());
            result.add(m_pad_rim.get_compiled());
        }
        if (m_bar_shown) {
            add_glass(result, m_touch_bar, false);
            result.add(m_touch_title.get_compiled());
            if (m_touch.count > 0)
                result.add(m_touch_count.get_compiled());
        }
        if (m_tabs_shown) {
            add_glass(result, m_tab_pill, false);
            result.add(m_tab_active.get_compiled());
            result.add(m_tab_button.circle.get_compiled());
            result.add(unsnapped(m_tab_button.letter));
            result.add(m_tab_labels[0].get_compiled());
            result.add(m_tab_labels[1].get_compiled());
        }
        if (m_hints_shown && (m_touch.listening || m_hint_count)) {
            add_glass(result, m_hint_pill, false);
            if (m_touch.listening) {
                result.add(m_touch_prompt.get_compiled());
            } else {
                for (size_t i = 0; i < m_hint_count; ++i) {
                    result.add(m_hint_slots[i].circle.get_compiled());
                    result.add(unsnapped(m_hint_slots[i].letter));
                    result.add(m_hint_slots[i].caption.get_compiled());
                }
            }
        }
        for (size_t i = 0; i < m_spots.size() && i < m_touch.spots.size(); ++i) {
            spot_slot &s = m_spots[i];
            // The dock's gloss.
            compiled_resource &disc = s.disc.get_compiled();
            if (!disc.draw_commands.empty()) {
                auto &config = disc.draw_commands.front().config;
                if (config.active_effect == compiled_resource::effect_type::sdf) {
                    config.effect.sdf.btn_gloss_height = 0.5f;
                    config.effect.sdf.btn_gloss_opacity = static_cast<int>(i) == m_touch.focused ? 0.3f : 0.2f;
                    config.effect.sdf.btn_gloss_bottom_opacity = 0.f;
                }
            }
            result.add(disc);
            if (s.has_glyph)
                result.add(s.glyph.get_compiled());
            else
                result.add(unsnapped(s.name));
        }
        result.add(m_ring.get_compiled());
        if (m_touch.focused < 0)
            result.add(m_ring_dot.get_compiled());
        return result;
    }

    if (m_list_mode) {
        add_glass(result, m_card, false);
        result.add(m_title_label.get_compiled());
        if (!m_list_status_text.empty())
            result.add(m_list_status.get_compiled());
        const int count = static_cast<int>(m_list_rows.size());
        if (count == 0) {
            result.add(m_list_empty_label.get_compiled());
        } else {
            const int rows = visible_rows();
            // The rows move by the pixel under a finger, cut off at the list's edges.
            const float shift = static_cast<float>(m_list_top * row_height()) - m_list_pos;
            const areaf clip = areaf::from_rect(m_card.x, static_cast<int16_t>(list_first_row_y() - 2),
                m_card.w, static_cast<uint16_t>(rows * row_height() - 2));
            compiled_resource rows_drawn;
            // The selected row's highlight: Vista's Settings look (a blue bar) for
            // one-line rows, the Library's ring for rows with pictures.
            m_list_highlight.border_size = m_list_compact ? 0 : 2;
            rows_drawn.add(m_list_highlight.get_compiled());
            if (m_list_compact)
                rows_drawn.add(m_list_bar.get_compiled());
            for (int i = 0; i <= rows; ++i) {
                const int index = m_list_top + i;
                if (index >= count)
                    break;
                auto &slot = m_list_slots[static_cast<size_t>(i)];
                const bool selected = index == m_list_selected;
                if (!selected && m_list_compact && index + 1 < count && index + 1 != m_list_selected)
                    rows_drawn.add(slot.separator.get_compiled());
                if (slot.icon_bound)
                    rows_drawn.add(slot.icon.get_compiled());
                if (slot.badge_bound)
                    rows_drawn.add(slot.badge.get_compiled());
                rows_drawn.add(slot.primary.get_compiled());
                if (!m_list_rows[static_cast<size_t>(index)].secondary.empty())
                    rows_drawn.add(slot.secondary.get_compiled());
                if (slot.toggle) {
                    rows_drawn.add(slot.toggle_track.get_compiled());
                    rows_drawn.add(slot.toggle_knob.get_compiled());
                } else if (!m_list_rows[static_cast<size_t>(index)].value.empty()) {
                    rows_drawn.add(slot.value.get_compiled());
                    if (slot.arrows) {
                        rows_drawn.add(slot.arrow_left.get_compiled());
                        rows_drawn.add(slot.arrow_right.get_compiled());
                    }
                }
            }
            result.add(std::move(rows_drawn), 0.f, shift, clip);
            if (count > rows) {
                result.add(m_scroll_track.get_compiled());
                result.add(m_scroll_thumb.get_compiled());
            }
        }
        result.add(m_subtitle_label.get_compiled());
        if (m_hint_count) {
            add_glass(result, m_hint_pill, false);
            for (size_t i = 0; i < m_hint_count; ++i) {
                result.add(m_hint_slots[i].circle.get_compiled());
                result.add(unsnapped(m_hint_slots[i].letter));
                result.add(m_hint_slots[i].caption.get_compiled());
            }
        }
        return result;
    }

    if (!m_switch_menu) {
        add_glass(result, m_card, false);
        result.add(m_title_label.get_compiled());
        result.add(m_subtitle_label.get_compiled());
        return result;
    }

    // The game.
    if (m_game_icon_bound) {
        result.add(m_icon_frame.get_compiled());
        result.add(m_game_icon.get_compiled());
    }
    result.add(m_game_title.get_compiled());
    result.add(m_game_detail.get_compiled());

    // The cards.
    add_glass(result, m_trophy_card.body, m_selected == k_entry_trophies);
    result.add(m_trophy_card.glyph.get_compiled());
    result.add(m_trophy_card.title.get_compiled());
    result.add(m_trophy_card.detail.get_compiled());
    if (m_trophies.available) {
        result.add(m_trophy_percent.get_compiled());
        result.add(m_trophy_track.get_compiled());
        if (m_trophies.unlocked > 0)
            result.add(m_trophy_fill.get_compiled());
        for (size_t i = 0; i < m_recent_icons.size() && i < m_trophies.recent.size(); ++i) {
            if (m_recent_bound[i])
                result.add(m_recent_icons[i].get_compiled());
            result.add(m_recent_names[i].get_compiled());
        }
    }
    for (card *c : { &m_settings_card, &m_cheats_card }) {
        const int entry = c == &m_settings_card ? k_entry_settings : k_entry_cheats;
        add_glass(result, c->body, m_selected == entry);
        result.add(c->glyph.get_compiled());
        result.add(c->title.get_compiled());
        result.add(c->detail.get_compiled());
    }

    // The round buttons.
    for (dock_button &b : m_dock) {
        compiled_resource &body = b.body.get_compiled();
        if (!body.draw_commands.empty()) {
            auto &config = body.draw_commands.front().config;
            if (config.active_effect == compiled_resource::effect_type::sdf) {
                config.effect.sdf.btn_gloss_height = 0.5f;
                config.effect.sdf.btn_gloss_opacity = b.entry == m_selected ? 0.3f : 0.2f;
                config.effect.sdf.btn_gloss_bottom_opacity = 0.f;
            }
        }
        result.add(body);
        result.add(b.glyph.get_compiled());
        result.add(b.caption.get_compiled());
    }
    if (m_hint_count) {
        add_glass(result, m_hint_pill, false);
        for (size_t i = 0; i < m_hint_count; ++i) {
            result.add(m_hint_slots[i].circle.get_compiled());
            result.add(unsnapped(m_hint_slots[i].letter));
            result.add(m_hint_slots[i].caption.get_compiled());
        }
    }

    return result;
}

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

#include <overlay/pause_overlay.h>

#include <lang/state.h>
#include <overlay/types.h>
#include <util/log.h>
#include <util/system.h>

#include <algorithm>
#include <cmath>

namespace overlay {

namespace {
constexpr const char *k_pause_overlay_font = "ltn.pvf";
}

pause_overlay::pause_overlay(app::AppSessionController &session_controller)
    : m_session_controller(session_controller) {
    visible = true;

    m_bg_dimmer.set_pos(0, 0);
    m_bg_dimmer.set_size(virtual_width, virtual_height);
    m_bg_dimmer.back_color = k_color_bg_dim;
    m_bg_dimmer.border_radius = 0;

    m_card.back_color = k_color_card_bg;
    m_card.border_radius = k_card_radius;

    const auto &active_app_title = m_session_controller.get_active_app_title();
    m_title.set_text(active_app_title.empty() ? "" : active_app_title);
    m_title.set_font(k_pause_overlay_font, k_title_font_size, true);
    m_title.align_text(overlay_element::center);
    m_title.fore_color = k_color_text;
    m_title.back_color = { 0.f, 0.f, 0.f, 0.f };

    pause_overlay_button resume_button;
    resume_button.bg.back_color = k_color_btn_normal;
    resume_button.bg.border_radius = k_button_radius;
    resume_button.bg.border_color = { 0.f, 0.f, 0.f, 0.f };
    resume_button.text.set_text(lang::get(lang::str::resume));
    resume_button.text.set_font(k_pause_overlay_font, k_font_size, true);
    resume_button.text.align_text(overlay_element::center);
    resume_button.text.fore_color = k_color_text;
    resume_button.text.back_color = { 0.f, 0.f, 0.f, 0.f };
    resume_button.value = PAUSE_BUTTON_RESUME;
    m_buttons.push_back(std::move(resume_button));

    pause_overlay_button exit_button;
    exit_button.bg.back_color = k_color_btn_normal;
    exit_button.bg.border_radius = k_button_radius;
    exit_button.bg.border_color = { 0.f, 0.f, 0.f, 0.f };
    exit_button.text.set_text(lang::get(lang::str::exit));
    exit_button.text.set_font(k_pause_overlay_font, k_font_size, true);
    exit_button.text.align_text(overlay_element::center);
    exit_button.text.fore_color = k_color_text;
    exit_button.text.back_color = { 0.f, 0.f, 0.f, 0.f };
    exit_button.value = PAUSE_BUTTON_EXIT;
    m_buttons.push_back(std::move(exit_button));

    layout();
}

void pause_overlay::layout() {
    const int16_t card_x = static_cast<int16_t>((virtual_width - k_card_w) / 2);
    const int16_t card_y = static_cast<int16_t>((virtual_height - k_card_h) / 2);

    m_card.set_pos(card_x, card_y);
    m_card.set_size(k_card_w, k_card_h);

    // Place the title right above the card
    m_title.set_pos(static_cast<int16_t>(0),
        static_cast<int16_t>(card_y - k_title_font_size - 15));
    m_title.set_size(virtual_width, k_title_font_size + 4);

    const int16_t button_x = static_cast<int16_t>(card_x + (k_card_w - k_button_w) / 2);
    const uint16_t total_buttons_h = static_cast<uint16_t>(m_buttons.size() * k_button_h
        + (m_buttons.size() > 1 ? (m_buttons.size() - 1) * k_button_gap : 0));
    int16_t button_y = static_cast<int16_t>(card_y + (k_card_h - total_buttons_h) / 2);

    for (auto &button : m_buttons) {
        button.bg.set_pos(button_x, button_y);
        button.bg.set_size(k_button_w, k_button_h);

        button.text.set_pos(button_x,
            static_cast<int16_t>(button_y + (k_button_h - k_font_size) / 2 + k_text_voffset));
        button.text.set_size(k_button_w, k_font_size);

        button_y = static_cast<int16_t>(button_y + k_button_h + k_button_gap);
    }

    if (!m_buttons.empty()) {
        m_selected_button = (pause_overlay_button_value)std::clamp(static_cast<int>(m_selected_button), 0,
            static_cast<int>(m_buttons.size()) - 1);
    }
}

bool pause_overlay::poll_dialog(DialogState &dialog, int date_format, int sys_button) {
    static_cast<void>(dialog);
    static_cast<void>(date_format);

    m_sys_button = sys_button;
    m_focus_pulse_time += 0.032f;
    if (m_focus_pulse_time > 6.283f)
        m_focus_pulse_time -= 6.283f;

    layout();
    return true;
}

void pause_overlay::on_button_pressed(pad_button button_press, bool is_auto_repeat) {
    static_cast<void>(is_auto_repeat);

    if (m_buttons.empty())
        return;

    switch (button_press) {
    case pad_button::dpad_up:
    case pad_button::ls_up:
        m_selected_button = (pause_overlay_button_value)std::max(0, static_cast<int>(m_selected_button) - 1);
        break;
    case pad_button::dpad_down:
    case pad_button::ls_down:
        m_selected_button = (pause_overlay_button_value)std::min(static_cast<int>(m_buttons.size()) - 1, static_cast<int>(m_selected_button) + 1);
        break;
    case pad_button::circle:
    case pad_button::cross:
        [[fallthrough]]; // Its better to handle X and O below, since they can depend on settings
    default: {
        if (is_confirm_button(button_press)) {
            switch (m_selected_button) {
            case PAUSE_BUTTON_RESUME:
                m_session_controller.set_pause_reason(app::AppSessionPauseReason::All, false);
                break;
            case PAUSE_BUTTON_EXIT:
                m_session_controller.set_pause_reason(app::AppSessionPauseReason::All, false);
                m_session_controller.request_stop();
                break;
            default:
                break;
                return;
            }
        }
        if (is_cancel_button(button_press)) {
            // Handle cancel button here
        }
        break;
    }
    }
}

void pause_overlay::on_touch_pressed(float vx, float vy) {
    if (m_buttons.empty())
        return;

    const auto confirm_button = (m_sys_button == SCE_SYSTEM_PARAM_ENTER_BUTTON_CIRCLE)
        ? pad_button::circle
        : pad_button::cross;

    for (size_t i = 0; i < m_buttons.size(); i++) {
        const auto &btn = m_buttons[i];
        if (vx >= btn.bg.x && vx <= btn.bg.x + btn.bg.w
            && vy >= btn.bg.y && vy <= btn.bg.y + btn.bg.h) {
            m_selected_button = btn.value;
            on_button_pressed(confirm_button, false);
            return;
        }
    }
}

compiled_resource pause_overlay::get_compiled() {
    compiled_resource result;

    if (!visible)
        return result;

    result.add(m_bg_dimmer.get_compiled());
    result.add(m_card.get_compiled());
    result.add(m_title.get_compiled());

    for (auto &button : m_buttons) {
        button.bg.back_color = (button.value == m_selected_button)
            ? k_color_btn_selected
            : k_color_btn_normal;
        result.add(button.bg.get_compiled());
        result.add(button.text.get_compiled());
    }

    draw_focus_ring(result);

    return result;
}

bool pause_overlay::is_confirm_button(pad_button button) const {
    if (m_sys_button == SCE_SYSTEM_PARAM_ENTER_BUTTON_CIRCLE)
        return button == pad_button::circle;
    return button == pad_button::cross;
}

bool pause_overlay::is_cancel_button(pad_button button) const {
    if (m_sys_button == SCE_SYSTEM_PARAM_ENTER_BUTTON_CIRCLE)
        return button == pad_button::cross;
    return button == pad_button::circle;
}

void pause_overlay::draw_focus_ring(compiled_resource &res) const {
    if (m_buttons.empty() || m_selected_button < 0
        || m_selected_button >= static_cast<int>(m_buttons.size())) {
        return;
    }

    const auto &selected = m_buttons[m_selected_button];
    const float pulse = 0.5f + 0.5f * std::sin(m_focus_pulse_time * 3.0f);
    const float a = 0.85f + 0.15f * pulse;

    rounded_rect ring;
    ring.set_pos(selected.bg.x, selected.bg.y);
    ring.set_size(selected.bg.w, selected.bg.h);
    ring.back_color = { k_color_focus_ring.r, k_color_focus_ring.g, k_color_focus_ring.b, 0.15f * a };
    ring.border_size = k_focus_ring_thickness;
    ring.border_color = { k_color_focus_ring.r, k_color_focus_ring.g, k_color_focus_ring.b, a };
    ring.border_radius = k_button_radius;
    res.add(ring.get_compiled());
}

} // namespace overlay

#endif
