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

// The home screen takes after the Vita's: bubbles on pages over the focused
// game's own picture, each game's LiveArea with its gate, a Settings app with
// its own bubble and LiveArea (pages of settings, their choices in a panel
// from the right) and message dialogs, drawn with today's glass and light.
// Pictures come from the games themselves and the installed firmware.

#include "frontend.h"

#include "fe_assets.h"
#include "fe_gfx.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>

namespace vfe {

namespace {

constexpr float SCREEN_W = 1280.f;
constexpr float SCREEN_H = 720.f;

// The Vita's 960x544 screen at 1.25x; its information bar is the top 32 pixels.
constexpr float VITA = 1.25f;
constexpr float VITA_X = 40.f;
constexpr float VITA_Y = 40.f;

// The home screen: pages of bubbles in staggered rows.
constexpr int ROWS = 3;
constexpr int ROW_COUNTS[ROWS] = { 5, 4, 5 };
constexpr int PER_PAGE = 14;
constexpr float ROW_Y[ROWS] = { 208.f, 368.f, 528.f };
constexpr float COLUMN_STEP = 206.f;
constexpr float BUBBLE = 124.f;

// The focused bubble's name, at the top left, where the LiveArea's comes in.
constexpr float HEADER_X = 50.f;
constexpr float HEADER_Y = 86.f;

// The bar the button hints sit on.
constexpr float HINT_BAR_Y = 666.f;
constexpr float HINT_BAR_H = SCREEN_H - HINT_BAR_Y;

// The Settings app: a glass card of rows, and a glass panel of choices.
constexpr float CARD_X = 160.f;
constexpr float CARD_W = SCREEN_W - CARD_X * 2.f;
constexpr float CARD_Y = 136.f;
constexpr float CARD_BOTTOM = 650.f;
constexpr float LIST_Y = CARD_Y + 8.f;
constexpr float LIST_BOTTOM = CARD_BOTTOM - 8.f;
constexpr float ROW_H = 64.f;
constexpr float PANEL_W = 446.f;
constexpr float PANEL_X = SCREEN_W - PANEL_W - 24.f;
constexpr float PANEL_Y = 56.f;
constexpr float PANEL_BOTTOM = 650.f;
constexpr float PANEL_LIST_Y = PANEL_Y + 78.f;
constexpr float PANEL_ROW_H = 60.f;

const Color ACCENT = Color::hex(0x1aa2df);
const Color ACCENT_LIGHT = Color::hex(0x7fd6ff);
const Color GLASS_TOP{ 0.06f, 0.08f, 0.11f, 0.8f };
const Color GLASS_BOTTOM{ 0.03f, 0.04f, 0.06f, 0.86f };
const Color SEPARATOR{ 1.f, 1.f, 1.f, 0.07f };
const Color TEXT_DIM{ 1.f, 1.f, 1.f, 0.62f };
const Color SETTINGS_GREEN = Color::hex(0x2f9a14);
const Color WHITE{ 1, 1, 1, 1 };
const Color SHADOW{ 0, 0, 0, 0.55f };

// The firmware's Settings app: its bubble, picture and LiveArea.
constexpr const char *SETTINGS_APP = "NPXS10015";

float clamp01(float t) { return std::clamp(t, 0.f, 1.f); }
float ease_out(float t) {
    t = 1.f - clamp01(t);
    return 1.f - t * t * t;
}
float ease_in_out(float t) {
    t = clamp01(t);
    return t < 0.5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f;
}
float lerp(float a, float b, float t) { return a + (b - a) * t; }
Rect lerp(const Rect &a, const Rect &b, float t) {
    return { lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.w, b.w, t), lerp(a.h, b.h, t) };
}
// Moves `value` toward `target`, a fixed fraction of the way per second.
float approach(float value, float target, float rate, float dt) {
    return target + (value - target) * std::exp(-rate * dt);
}
bool inside(const Rect &r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

// The Vita's screen space (960x544) to ours.
Rect vita_rect(const Rect &vita) {
    return { VITA_X + vita.x * VITA, VITA_Y + vita.y * VITA, vita.w * VITA, vita.h * VITA };
}

struct Slot {
    int page = 0, row = 0, column = 0;
    float x = 0, y = 0;
};

// The rows a page uses: a page with fewer bubbles sits in the middle.
int rows_on_page(int page, int count) {
    const int on_page = std::clamp(count - page * PER_PAGE, 0, PER_PAGE);
    int rows = 0;
    for (int used = 0; rows < ROWS && used < on_page; rows++)
        used += ROW_COUNTS[rows];
    return std::max(rows, 1);
}

Slot slot_of(int index, int count) {
    Slot slot;
    slot.page = index / PER_PAGE;
    int k = index % PER_PAGE;
    while (k >= ROW_COUNTS[slot.row]) {
        k -= ROW_COUNTS[slot.row];
        slot.row++;
    }
    slot.column = k;
    slot.x = SCREEN_W * 0.5f + (k - (ROW_COUNTS[slot.row] - 1) * 0.5f) * COLUMN_STEP;
    const int rows = rows_on_page(slot.page, count);
    slot.y = ROW_Y[slot.row] + (ROWS - rows) * (ROW_Y[1] - ROW_Y[0]) * 0.5f;
    return slot;
}

std::string lowercase(std::string text) {
    for (char &c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// GPU copies of a LiveArea's pictures.
struct LiveTextures {
    Texture background;
    Texture gate;
    struct Frame {
        Texture background, image;
        Rect background_rect, image_rect;
        std::vector<std::string> lines;
        Rect text_rect;
        Color text_color;
        float text_size = 0, line_height = 0;
        bool bold = false;
        int text_align = 0;
    };
    std::vector<Frame> frames;
    Rect gate_rect{ 340.f, 183.f, 280.f, 158.f }; // a1's, until the template says otherwise
    bool loaded = false;
};

class Frontend {
public:
    Frontend(Host &host, const std::vector<AppInfo> &apps, const Options &options)
        : m_host(host)
        , m_apps(apps)
        , m_options(options) {
        std::stable_sort(m_apps.begin(), m_apps.end(), [](const AppInfo &a, const AppInfo &b) {
            return lowercase(a.title) < lowercase(b.title);
        });
        // The Settings app comes first, as on the Vita's first page.
        AppInfo settings;
        settings.title_id = SETTINGS_APP;
        settings.title = "Settings";
        settings.settings_app = true;
        if (!options.system_dir.empty())
            settings.app_dir = options.system_dir + "/app/" + SETTINGS_APP;
        m_apps.insert(m_apps.begin(), settings);
        m_games = static_cast<int>(apps.size());
    }

    Result run();

private:
    enum class Mode { home, opening, live, closing, launching };

    // What the sounds follow: a frame's state, compared with the one before.
    struct UiState {
        Mode mode = Mode::home;
        int focus = 0, page = 0, live_focus = 0;
        bool settings_open = false, picker_open = false, dialog_open = false;
        int level = 0, row = 0, choice = 0;
        std::string dialog_text;
    };
    UiState ui_state() const;
    void play_sounds(const UiState &before, uint32_t pressed);

    void load();
    void unload();
    void update(float dt, const Input &input);
    void read_buttons(const Input &input, uint32_t &pressed, uint32_t &repeated);
    void handle_home(uint32_t pressed, uint32_t repeated, const Input &input);
    void handle_live(uint32_t pressed, uint32_t repeated, const Input &input);
    void handle_dialog(uint32_t pressed, const Input &input);
    void handle_settings(uint32_t pressed, uint32_t repeated, const Input &input);
    bool tapped(const Input &input) const;
    void move_focus(int index);
    int app_count() const { return static_cast<int>(m_apps.size()); }
    int nearest_in_row(int page, int row, float x) const;
    void open_app();
    void start_live_app();
    void receive_images();
    void free_live();
    void show_dialog(const std::string &text);

    // Settings
    void open_settings(int app);
    void close_settings();
    int settings_rows() const;
    void open_picker();
    void choose(int choice);
    void reset_to_global();
    Rect settings_button() const;
    bool has_settings_button() const;

    void draw();
    void draw_background(float alpha = 1.f);
    void draw_status(float live_amount);
    void draw_home(float live_amount);
    void draw_header(float alpha);
    void draw_live(float live_amount);
    void draw_launch();
    void draw_settings();
    void draw_dialog();
    void draw_bottom(float live_amount);
    void draw_hint_bar();
    void draw_hints(const std::vector<std::pair<char, const char *>> &hints, float alpha);
    void draw_bubble(const Texture &icon, float cx, float cy, float d, float focus, float alpha, bool settings_app = false);
    void draw_glow_ring(const Rect &rect, float radius, float alpha);
    void draw_row_highlight(const Rect &rect, float alpha);
    void draw_glass(const Rect &rect, float radius, float alpha);
    void draw_sliders_icon(float cx, float cy, float size, Color color);
    void draw_check(float cx, float cy, float size, Color color);
    void draw_chevron(float cx, float cy, float size, int direction, Color color); // 0 right, 1 up, 2 down
    void text_shadowed(const std::string &text, float x, float y, float size, Color color, Align align, bool bold = false, float max_width = 0);
    std::vector<std::string> wrap(const std::string &text, float size, float width);
    float pulse() const { return 0.5f + 0.5f * std::sin(m_time * 3.2f); }

    Host &m_host;
    std::vector<AppInfo> m_apps;
    int m_games = 0;
    const Options &m_options;
    Gfx m_gfx;
    Fonts m_fonts;
    std::unique_ptr<ImageLoader> m_loader;
    std::vector<Texture> m_icons;
    std::vector<float> m_focus_amount;
    Mixer m_mixer;
    bool m_chose = false; // a choice was made this frame (its sound, not "back")

    // The name at the top, crossfading from the bubble before.
    int m_header_app = -1, m_header_old = -1;
    float m_header_mix = 1.f;

    Mode m_mode = Mode::home;
    int m_focus = 0;
    float m_page_scroll = 0;
    float m_live_t = 0; // 0 home .. 1 LiveArea
    float m_launch_t = 0;
    float m_time = 0;
    LiveTextures m_live;
    int m_live_app = -1;
    float m_live_content = 0; // the LiveArea's pictures fading in
    int m_live_focus = 0; // 0 the gate, 1 the settings button

    // The focused app's own picture, blurred, crossfading as the focus moves.
    Texture m_backdrop, m_backdrop_old;
    float m_backdrop_mix = 1;
    int m_backdrop_app = -1;
    int m_backdrop_wanted = -1;
    float m_backdrop_wait = 0;

    uint32_t m_held = 0;
    double m_repeat_at[4] = {};
    bool m_touch_was = false;
    float m_touch_start_x = 0, m_touch_start_y = 0;
    double m_touch_start_time = 0;

    struct Dialog {
        std::vector<std::string> pending;
        std::string text;
        bool open = false;
        float t = 0;
    } m_dialog;

    // The Settings app: the list of pages (level 0) or one page (level 1),
    // and the panel of choices for the selected row.
    struct SettingsView {
        bool open = false;
        float t = 0;
        int app = -1; // the game, or -1 for the global settings
        SettingsScope scope;
        int level = 0, page = 0, row = 0;
        int saved_row = 0;
        float scroll = 0;
        bool dirty = false;
        struct Picker {
            bool open = false;
            float t = 0;
            int choice = 0;
            float scroll = 0;
        } picker;
    } m_settings;

    bool m_done = false;
    Result m_result;
};

// ---------------------------------------------------------------------------

void Frontend::load() {
    m_icons.resize(m_apps.size());
    m_focus_amount.assign(m_apps.size(), 0.f);
    for (size_t i = 0; i < m_apps.size(); i++) {
        if (!m_apps[i].app_dir.empty()) {
            const std::string path = m_apps[i].app_dir + "/sce_sys/icon0.png";
            const Image icon = load_image(path);
            if (icon)
                m_icons[i] = m_gfx.create_texture(icon.width, icon.height, icon.rgba.data(), true);
            else
                m_host.log("Home screen: no icon for " + m_apps[i].title_id + " (" + m_apps[i].title + "): " + path + ": " + image_error());
        }
        if (!m_options.focus_title_id.empty() && m_apps[i].title_id == m_options.focus_title_id)
            m_focus = static_cast<int>(i);
    }
    if (m_focus == 0 && m_games > 0 && m_options.focus_title_id.empty())
        m_focus = 1; // the first game, rather than Settings
    m_focus_amount[m_focus] = 1.f;
    m_page_scroll = static_cast<float>(slot_of(m_focus, app_count()).page);
    m_header_app = m_focus;

    m_backdrop_wanted = m_focus;
    m_loader = std::make_unique<ImageLoader>();

    if (!m_options.notice.empty())
        show_dialog(m_options.notice);
    if (m_games == 0)
        show_dialog("No games are installed. Copy .vpk, .zip or .pkg files (a .pkg with its work.bin) and the firmware "
                    ".PUP files to " + m_options.install_dir + ", then press Y.");
}

void Frontend::unload() {
    m_loader.reset();
    free_live();
    for (Texture &icon : m_icons)
        m_gfx.destroy_texture(icon);
    m_gfx.destroy_texture(m_backdrop);
    m_gfx.destroy_texture(m_backdrop_old);
}

void Frontend::free_live() {
    m_gfx.destroy_texture(m_live.background);
    m_gfx.destroy_texture(m_live.gate);
    for (auto &frame : m_live.frames) {
        m_gfx.destroy_texture(frame.background);
        m_gfx.destroy_texture(frame.image);
    }
    m_live = {};
    m_live_app = -1;
    m_live_content = 0;
    m_live_focus = 0;
}

void Frontend::show_dialog(const std::string &text) {
    if (m_dialog.open)
        m_dialog.pending.push_back(text);
    else {
        m_dialog.text = text;
        m_dialog.open = true;
    }
}

Result Frontend::run() {
    if (!m_gfx.init())
        return { Action::exit, {} };
    m_fonts.init(m_gfx, m_options.regular_fonts, m_options.bold_fonts);
    load();
    m_host.start_audio(m_mixer);
    if (m_dialog.open && m_host.sounds_enabled())
        m_mixer.play(Sound::notice);
    double last = m_host.seconds();
    Input input;
    while (!m_done && m_host.poll(input)) {
        const double now = m_host.seconds();
        const float dt = static_cast<float>(std::clamp(now - last, 0.0, 0.1));
        last = now;
        update(dt, input);
        draw();
        m_host.present();
    }
    m_host.stop_audio();
    unload();
    m_fonts.shutdown();
    m_gfx.shutdown();
    return m_result;
}

// ---------------------------------------------------------------------------
// Sounds, from what changed in a frame

Frontend::UiState Frontend::ui_state() const {
    UiState state;
    state.mode = m_mode;
    state.focus = m_focus;
    state.page = slot_of(m_focus, app_count()).page;
    state.live_focus = m_live_focus;
    state.settings_open = m_settings.open;
    state.picker_open = m_settings.picker.open;
    state.level = m_settings.level;
    state.row = m_settings.row;
    state.choice = m_settings.picker.choice;
    state.dialog_open = m_dialog.open;
    state.dialog_text = m_dialog.text;
    return state;
}

void Frontend::play_sounds(const UiState &before, uint32_t pressed) {
    const bool chose = m_chose;
    m_chose = false;
    if (!m_host.sounds_enabled())
        return;
    const UiState now = ui_state();
    const auto play = [this](Sound sound, float gain = 1.f) { m_mixer.play(sound, gain); };
    if (now.dialog_open && (!before.dialog_open || now.dialog_text != before.dialog_text))
        play(Sound::notice);
    else if (before.dialog_open)
        return; // a dialog takes every press
    else if (now.mode == Mode::launching && before.mode != Mode::launching)
        play(Sound::launch);
    else if (now.settings_open != before.settings_open)
        play(now.settings_open ? Sound::open : Sound::back);
    else if (now.settings_open && now.picker_open != before.picker_open)
        play(now.picker_open ? Sound::open : chose ? Sound::select : Sound::back, 0.75f);
    else if (now.settings_open && now.level != before.level)
        play(now.level > before.level ? Sound::open : Sound::back, 0.75f);
    else if (now.mode == Mode::opening && before.mode == Mode::home)
        play(Sound::open);
    else if (now.mode == Mode::closing && before.mode != Mode::closing)
        play(Sound::back);
    else if (now.page != before.page)
        play(Sound::page);
    else if (now.focus != before.focus || now.live_focus != before.live_focus || now.row != before.row
        || (now.picker_open && now.choice != before.choice))
        play(Sound::move);
    else if ((pressed & (BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT))
        && (now.mode == Mode::home || now.mode == Mode::live || now.settings_open))
        play(Sound::edge);
}

// ---------------------------------------------------------------------------
// Input

void Frontend::read_buttons(const Input &input, uint32_t &pressed, uint32_t &repeated) {
    // Directions from the D-pad and the stick, repeating while held.
    uint32_t held = input.held;
    if (input.stick_y > 0.55f)
        held |= BUTTON_UP;
    if (input.stick_y < -0.55f)
        held |= BUTTON_DOWN;
    if (input.stick_x < -0.55f)
        held |= BUTTON_LEFT;
    if (input.stick_x > 0.55f)
        held |= BUTTON_RIGHT;
    pressed = held & ~m_held;
    repeated = pressed;
    const double now = m_host.seconds();
    for (int i = 0; i < 4; i++) {
        const uint32_t bit = 1u << i;
        if (pressed & bit)
            m_repeat_at[i] = now + 0.38;
        else if ((held & bit) && now >= m_repeat_at[i]) {
            repeated |= bit;
            m_repeat_at[i] = now + 0.085;
        }
    }
    m_held = held;
}

bool Frontend::tapped(const Input &input) const {
    return !input.touching && m_touch_was
        && std::hypot(input.touch_x - m_touch_start_x, input.touch_y - m_touch_start_y) < 24.f
        && m_host.seconds() - m_touch_start_time < 0.6;
}

void Frontend::update(float dt, const Input &input) {
    m_time += dt;
    uint32_t pressed = 0, repeated = 0;
    read_buttons(input, pressed, repeated);
    if (input.touching && !m_touch_was) {
        m_touch_start_x = input.touch_x;
        m_touch_start_y = input.touch_y;
        m_touch_start_time = m_host.seconds();
    }
    receive_images();
    const UiState before = ui_state();

    m_dialog.t = m_dialog.open ? std::min(1.f, m_dialog.t + dt / 0.18f) : std::max(0.f, m_dialog.t - dt / 0.15f);
    m_settings.t = m_settings.open ? std::min(1.f, m_settings.t + dt / 0.28f) : std::max(0.f, m_settings.t - dt / 0.22f);
    auto &picker = m_settings.picker;
    picker.t = picker.open ? std::min(1.f, picker.t + dt / 0.2f) : std::max(0.f, picker.t - dt / 0.16f);

    if (m_dialog.open) {
        handle_dialog(pressed, input);
    } else if (m_settings.open) {
        handle_settings(pressed, repeated, input);
    } else {
        switch (m_mode) {
        case Mode::home:
            handle_home(pressed, repeated, input);
            break;
        case Mode::opening:
        case Mode::live:
            handle_live(pressed, repeated, input);
            break;
        case Mode::closing:
        case Mode::launching:
            break;
        }
    }
    m_touch_was = input.touching;
    play_sounds(before, pressed);
    if (m_focus != m_header_app) {
        m_header_old = m_header_app;
        m_header_app = m_focus;
        m_header_mix = 0.f;
    }
    m_header_mix = approach(m_header_mix, 1.f, 12.f, dt);

    switch (m_mode) {
    case Mode::opening:
        m_live_t = std::min(1.f, m_live_t + dt / 0.42f);
        if (m_live_t >= 1.f && m_mode == Mode::opening)
            m_mode = Mode::live;
        break;
    case Mode::closing:
        m_live_t = std::max(0.f, m_live_t - dt / 0.32f);
        if (m_live_t <= 0.f) {
            m_mode = Mode::home;
            free_live();
        }
        break;
    case Mode::launching:
        m_launch_t = std::min(1.f, m_launch_t + dt / 0.8f);
        if (m_launch_t >= 1.f) {
            m_result = { Action::launch, m_apps[m_live_app].title_id };
            m_done = true;
        }
        break;
    default:
        break;
    }

    // Bubbles grow into focus and back; the pages follow the focus.
    for (size_t i = 0; i < m_focus_amount.size(); i++)
        m_focus_amount[i] = approach(m_focus_amount[i], static_cast<int>(i) == m_focus ? 1.f : 0.f, 14.f, dt);
    m_page_scroll = approach(m_page_scroll, static_cast<float>(slot_of(m_focus, app_count()).page), 11.f, dt);
    if (m_live.loaded)
        m_live_content = approach(m_live_content, 1.f, 10.f, dt);

    // The backdrop follows the focus once it rests for a moment.
    if (m_backdrop_wanted != m_focus) {
        m_backdrop_wanted = m_focus;
        m_backdrop_wait = 0.f;
    }
    if (m_backdrop_wanted != m_backdrop_app) {
        m_backdrop_wait += dt;
        if (m_backdrop_wait >= 0.12f && m_backdrop_wait - dt < 0.12f && !m_apps[m_backdrop_wanted].app_dir.empty())
            m_loader->request(m_backdrop_wanted, ImageLoader::Kind::backdrop, m_apps[m_backdrop_wanted].app_dir);
    }
    m_backdrop_mix = approach(m_backdrop_mix, 1.f, 5.f, dt);

    // The selected row of the Settings app and of its choices stays in view.
    if (m_settings.open) {
        const float view_h = LIST_BOTTOM - LIST_Y;
        const float row_y = m_settings.row * ROW_H;
        float target = m_settings.scroll;
        if (row_y < target)
            target = row_y;
        if (row_y + ROW_H > target + view_h)
            target = row_y + ROW_H - view_h;
        m_settings.scroll = approach(m_settings.scroll, target, 18.f, dt);
        if (picker.open) {
            const float panel_h = PANEL_BOTTOM - 8.f - PANEL_LIST_Y;
            const float choice_y = picker.choice * PANEL_ROW_H;
            float panel_target = picker.scroll;
            if (choice_y < panel_target)
                panel_target = choice_y;
            if (choice_y + PANEL_ROW_H > panel_target + panel_h)
                panel_target = choice_y + PANEL_ROW_H - panel_h;
            picker.scroll = approach(picker.scroll, panel_target, 18.f, dt);
        }
    }
}

void Frontend::receive_images() {
    ImageLoader::Result result;
    while (m_loader->take(result)) {
        if (result.kind == ImageLoader::Kind::backdrop) {
            if (result.app != m_backdrop_wanted)
                continue;
            m_backdrop_app = result.app;
            m_gfx.destroy_texture(m_backdrop_old);
            m_backdrop_old = m_backdrop;
            m_backdrop = {};
            if (result.image)
                m_backdrop = m_gfx.create_texture(result.image.width, result.image.height, result.image.rgba.data());
            m_backdrop_mix = 0.f;
        } else if (result.kind == ImageLoader::Kind::livearea && result.app == m_live_app && !m_live.loaded) {
            const LiveArea &area = result.livearea;
            const auto upload = [this](const Image &image) {
                return image ? m_gfx.create_texture(image.width, image.height, image.rgba.data(), true) : Texture{};
            };
            m_live.background = upload(area.background);
            m_live.gate = upload(area.gate);
            if (area.loaded)
                m_live.gate_rect = area.gate_rect;
            for (const LiveAreaFrame &frame : area.frames) {
                LiveTextures::Frame out;
                out.background = upload(frame.background.picture);
                out.background_rect = frame.background.rect;
                out.image = upload(frame.image.picture);
                out.image_rect = frame.image.rect;
                out.lines = frame.lines;
                out.text_rect = frame.text_rect;
                out.text_color = frame.text_color;
                out.text_size = frame.text_size;
                out.line_height = frame.line_height;
                out.bold = frame.bold;
                out.text_align = frame.text_align;
                m_live.frames.push_back(std::move(out));
            }
            m_live.loaded = true;
        }
    }
}

int Frontend::nearest_in_row(int page, int row, float x) const {
    int best = -1;
    float best_distance = 1e9f;
    for (int i = page * PER_PAGE; i < std::min<int>((page + 1) * PER_PAGE, app_count()); i++) {
        const Slot slot = slot_of(i, app_count());
        if (slot.row != row)
            continue;
        const float distance = std::fabs(slot.x - x);
        if (distance < best_distance) {
            best_distance = distance;
            best = i;
        }
    }
    return best;
}

void Frontend::move_focus(int index) {
    if (index >= 0 && index < app_count())
        m_focus = index;
}

void Frontend::open_app() {
    const AppInfo &app = m_apps[m_focus];
    // Without the firmware there is no Settings LiveArea: the app opens at once.
    if (app.settings_app && app.app_dir.empty()) {
        open_settings(-1);
        return;
    }
    free_live();
    m_live_app = m_focus;
    m_loader->request(m_live_app, ImageLoader::Kind::livearea, app.app_dir);
    m_mode = Mode::opening;
}

// The gate: a game starts, the Settings app opens.
void Frontend::start_live_app() {
    if (m_apps[m_live_app].settings_app) {
        open_settings(-1);
        return;
    }
    m_mode = Mode::launching;
    m_live_t = 1.f;
}

void Frontend::handle_home(uint32_t pressed, uint32_t repeated, const Input &input) {
    if (pressed & BUTTON_PLUS) {
        m_result = { Action::exit, {} };
        m_done = true;
        return;
    }
    if (pressed & BUTTON_Y) {
        m_result = { Action::install, {} };
        m_done = true;
        return;
    }
    if (pressed & BUTTON_MINUS) {
        open_settings(-1);
        return;
    }

    const int count = app_count();
    const int pages = (count + PER_PAGE - 1) / PER_PAGE;
    const Slot here = slot_of(m_focus, count);
    if (repeated & BUTTON_LEFT)
        move_focus(m_focus - 1);
    if (repeated & BUTTON_RIGHT)
        move_focus(m_focus + 1);
    if (repeated & (BUTTON_UP | BUTTON_DOWN)) {
        const bool up = repeated & BUTTON_UP;
        int page = here.page, row = here.row + (up ? -1 : 1);
        if (row < 0) {
            page--;
            row = ROWS - 1;
        } else if (row >= ROWS) {
            page++;
            row = 0;
        }
        if (page >= 0 && page < pages) {
            int target = nearest_in_row(page, row, here.x);
            // The last page may stop short of the row below.
            if (target < 0 && !up)
                target = count - 1;
            if (target >= 0)
                move_focus(target);
        }
    }
    if (pressed & (BUTTON_L | BUTTON_R)) {
        const int page = here.page + ((pressed & BUTTON_R) ? 1 : -1);
        if (page >= 0 && page < pages) {
            const int target = nearest_in_row(page, here.row, here.x);
            move_focus(target >= 0 ? target : count - 1);
        }
    }
    if (pressed & BUTTON_A) {
        open_app();
        return;
    }

    // Touch: a tap opens a bubble, a swipe turns the page.
    if (!input.touching && m_touch_was) {
        const float dy = input.touch_y - m_touch_start_y;
        const float dx = input.touch_x - m_touch_start_x;
        if (std::fabs(dy) > 90.f && std::fabs(dy) > std::fabs(dx)) {
            const int page = here.page + (dy < 0 ? 1 : -1);
            if (page >= 0 && page < pages) {
                const int target = nearest_in_row(page, 0, SCREEN_W * 0.5f);
                move_focus(target >= 0 ? target : count - 1);
            }
        } else if (tapped(input)) {
            const int page = static_cast<int>(std::lround(m_page_scroll));
            for (int i = page * PER_PAGE; i < std::min(count, (page + 1) * PER_PAGE); i++) {
                const Slot slot = slot_of(i, count);
                if (std::hypot(input.touch_x - slot.x, input.touch_y - slot.y) < BUBBLE * 0.58f) {
                    m_focus = i;
                    open_app();
                    break;
                }
            }
        }
    }
}

bool Frontend::has_settings_button() const {
    return m_live_app >= 0 && !m_apps[m_live_app].settings_app;
}

// The game's settings sit where the Vita puts a LiveArea's buttons: above the
// gate, centred on it.
Rect Frontend::settings_button() const {
    const Rect &gate = m_live.gate_rect;
    return vita_rect({ gate.x + (gate.w - 70.f) * 0.5f, 39.f, 70.f, 70.f });
}

void Frontend::handle_live(uint32_t pressed, uint32_t repeated, const Input &input) {
    if (pressed & BUTTON_B) {
        m_mode = Mode::closing;
        return;
    }
    if (has_settings_button()) {
        if (repeated & BUTTON_UP)
            m_live_focus = 1;
        if (repeated & BUTTON_DOWN)
            m_live_focus = 0;
        if (pressed & BUTTON_X) {
            open_settings(m_live_app);
            return;
        }
    }
    if (pressed & BUTTON_A) {
        if (m_live_focus == 1 && has_settings_button())
            open_settings(m_live_app);
        else
            start_live_app();
        return;
    }
    if (tapped(input)) {
        const Rect gate = vita_rect(m_live.gate_rect);
        const float tx = input.touch_x, ty = input.touch_y;
        if (inside(gate, tx, ty)) {
            m_live_focus = 0;
            start_live_app();
        } else if (has_settings_button() && inside(settings_button(), tx, ty)) {
            m_live_focus = 1;
            open_settings(m_live_app);
        } else if (tx < VITA_X + LIVEAREA_BACKGROUND_RECT.x * VITA) {
            m_mode = Mode::closing;
        }
    }
}

void Frontend::handle_dialog(uint32_t pressed, const Input &input) {
    if ((pressed & (BUTTON_A | BUTTON_B)) || tapped(input)) {
        if (!m_dialog.pending.empty()) {
            m_dialog.text = m_dialog.pending.front();
            m_dialog.pending.erase(m_dialog.pending.begin());
            m_dialog.t = 0.f;
        } else {
            m_dialog.open = false;
        }
    }
}

// ---------------------------------------------------------------------------
// Settings. A game follows the global settings until it is given its own
// (Vita3K's per-game configuration): by changing any of its values, or with
// "Settings to use" at the top of its list.

void Frontend::open_settings(int app) {
    SettingsView view;
    view.app = app;
    const std::string title_id = app >= 0 ? m_apps[app].title_id : std::string();
    if (!m_host.load_settings(title_id, view.scope) || view.scope.pages.empty()) {
        show_dialog("Settings are not available.");
        return;
    }
    view.open = true;
    view.t = m_settings.t;
    m_settings = std::move(view);
}

void Frontend::close_settings() {
    if (m_settings.dirty) {
        m_host.save_settings(m_settings.scope);
        if (m_settings.app >= 0)
            m_apps[m_settings.app].own_settings = m_settings.scope.own;
    }
    m_settings.dirty = false;
    m_settings.open = false;
    m_settings.picker.open = false;
}

// Level 0 lists the pages (a game's list starts with "Settings to use"),
// level 1 one page's settings.
int Frontend::settings_rows() const {
    if (m_settings.level == 0)
        return static_cast<int>(m_settings.scope.pages.size()) + (m_settings.app >= 0 ? 1 : 0);
    return static_cast<int>(m_settings.scope.pages[m_settings.page].settings.size());
}

void Frontend::open_picker() {
    auto &picker = m_settings.picker;
    if (m_settings.level == 0) {
        if (m_settings.app >= 0 && m_settings.row == 0) {
            picker.open = true;
            picker.choice = m_settings.scope.own ? 1 : 0;
            picker.scroll = 0;
        } else {
            // A page opens in place of the list.
            m_settings.page = m_settings.row - (m_settings.app >= 0 ? 1 : 0);
            m_settings.saved_row = m_settings.row;
            m_settings.level = 1;
            m_settings.row = 0;
            m_settings.scroll = 0;
        }
        return;
    }
    const Setting &setting = m_settings.scope.pages[m_settings.page].settings[m_settings.row];
    if (setting.choices.empty())
        return;
    picker.open = true;
    picker.choice = setting.value;
    picker.scroll = std::max(0.f, picker.choice * PANEL_ROW_H - (PANEL_BOTTOM - 8.f - PANEL_LIST_Y) * 0.5f);
}

void Frontend::reset_to_global() {
    const std::string title_id = m_apps[m_settings.app].title_id;
    m_host.reset_settings(title_id);
    m_apps[m_settings.app].own_settings = false;
    SettingsScope fresh;
    if (m_host.load_settings(title_id, fresh) && !fresh.pages.empty())
        m_settings.scope = std::move(fresh);
    m_settings.dirty = false;
}

void Frontend::choose(int choice) {
    auto &picker = m_settings.picker;
    picker.open = false;
    m_chose = true;
    if (m_settings.level == 0) {
        // "Settings to use": the global ones, or this game's own (from the global ones).
        if (choice == 0 && m_settings.scope.own)
            reset_to_global();
        else if (choice == 1 && !m_settings.scope.own) {
            m_settings.scope.own = true;
            m_settings.dirty = true;
        }
        return;
    }
    Setting &setting = m_settings.scope.pages[m_settings.page].settings[m_settings.row];
    if (choice == setting.value)
        return;
    setting.value = choice;
    m_settings.dirty = true;
    if (m_settings.app >= 0)
        m_settings.scope.own = true;
}

void Frontend::handle_settings(uint32_t pressed, uint32_t repeated, const Input &input) {
    auto &picker = m_settings.picker;
    if (picker.open) {
        const int count = m_settings.level == 0 ? 2
                                                : static_cast<int>(m_settings.scope.pages[m_settings.page].settings[m_settings.row].choices.size());
        if (repeated & BUTTON_UP)
            picker.choice = std::max(0, picker.choice - 1);
        if (repeated & BUTTON_DOWN)
            picker.choice = std::min(count - 1, picker.choice + 1);
        if (pressed & BUTTON_A)
            choose(picker.choice);
        else if (pressed & BUTTON_B)
            picker.open = false;
        else if (tapped(input)) {
            if (input.touch_x < PANEL_X || input.touch_y < PANEL_Y || input.touch_y > PANEL_BOTTOM) {
                picker.open = false;
            } else {
                const int choice = static_cast<int>((input.touch_y - PANEL_LIST_Y + picker.scroll) / PANEL_ROW_H);
                if (choice >= 0 && choice < count)
                    choose(choice);
            }
        }
        return;
    }

    const int rows = settings_rows();
    if (repeated & BUTTON_UP)
        m_settings.row = std::max(0, m_settings.row - 1);
    if (repeated & BUTTON_DOWN)
        m_settings.row = std::min(rows - 1, m_settings.row + 1);
    if (pressed & BUTTON_A) {
        open_picker();
    } else if (pressed & BUTTON_B) {
        if (m_settings.level == 1) {
            m_settings.level = 0;
            m_settings.row = m_settings.saved_row;
            m_settings.scroll = 0;
        } else {
            close_settings();
        }
    } else if (tapped(input) && input.touch_y >= LIST_Y && input.touch_y < LIST_BOTTOM
        && input.touch_x >= CARD_X && input.touch_x < CARD_X + CARD_W) {
        const int row = static_cast<int>((input.touch_y - LIST_Y + m_settings.scroll) / ROW_H);
        if (row >= 0 && row < rows) {
            m_settings.row = row;
            open_picker();
        }
    }
}

// ---------------------------------------------------------------------------
// Drawing

void Frontend::text_shadowed(const std::string &text, float x, float y, float size, Color color, Align align, bool bold, float max_width) {
    m_fonts.draw(text, x, y + 2.f, size, SHADOW.with_alpha(color.a), align, bold, max_width);
    m_fonts.draw(text, x, y, size, color, align, bold, max_width);
}

std::vector<std::string> Frontend::wrap(const std::string &text, float size, float width) {
    std::vector<std::string> lines;
    std::string line, word;
    const auto flush_word = [&] {
        if (word.empty())
            return;
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && m_fonts.measure(candidate, size) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (const char c : text) {
        if (c == ' ')
            flush_word();
        else
            word += c;
    }
    flush_word();
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

void Frontend::draw_glow_ring(const Rect &rect, float radius, float alpha) {
    // Focus: a soft blue glow behind and a light ring that breathes.
    const float p = pulse();
    m_gfx.rounded_rect(Rect::centered(rect.cx(), rect.cy(), rect.w + 8.f, rect.h + 8.f), radius + 4.f,
        ACCENT.with_alpha((0.3f + 0.25f * p) * alpha), 24.f);
    m_gfx.rounded_outline(rect, radius, 3.f, { 1, 1, 1, (0.7f + 0.3f * p) * alpha });
}

void Frontend::draw_row_highlight(const Rect &rect, float alpha) {
    m_gfx.rounded_rect(rect, 12.f, { 1, 1, 1, 0.1f * alpha });
    m_gfx.rounded_rect({ rect.x + 6.f, rect.y + 12.f, 4.f, rect.h - 24.f }, 2.f, ACCENT.with_alpha(alpha));
}

void Frontend::draw_glass(const Rect &rect, float radius, float alpha) {
    m_gfx.rounded_rect(rect, radius, { 0, 0, 0, 0.45f * alpha }, 34.f);
    m_gfx.rounded_rect(rect, radius, GLASS_TOP.with_alpha(alpha), GLASS_BOTTOM.with_alpha(alpha));
    m_gfx.rounded_outline(rect, radius, 1.2f, { 1, 1, 1, 0.1f * alpha });
}

void Frontend::draw_sliders_icon(float cx, float cy, float size, Color color) {
    const float w = size, gap = size * 0.34f, line = std::max(2.f, size * 0.09f), knob = size * 0.3f;
    const float knobs[3] = { 0.28f, 0.7f, 0.45f };
    for (int i = 0; i < 3; i++) {
        const float y = cy + (i - 1) * gap;
        m_gfx.rounded_rect(Rect::centered(cx, y, w, line), line * 0.5f, color.with_alpha(0.75f));
        m_gfx.rounded_rect(Rect::centered(cx - w * 0.5f + w * knobs[i], y, knob, knob), knob * 0.5f, color);
    }
}

void Frontend::draw_check(float cx, float cy, float size, Color color) {
    const float w = std::max(2.5f, size * 0.14f);
    m_gfx.segment(cx - size * 0.38f, cy + size * 0.02f, cx - size * 0.1f, cy + size * 0.3f, w, color);
    m_gfx.segment(cx - size * 0.1f, cy + size * 0.3f, cx + size * 0.4f, cy - size * 0.3f, w, color);
}

void Frontend::draw_chevron(float cx, float cy, float size, int direction, Color color) {
    const float w = std::max(2.f, size * 0.16f), h = size * 0.5f, d = size * 0.28f;
    if (direction == 0) {
        m_gfx.segment(cx - d, cy - h, cx + d, cy, w, color);
        m_gfx.segment(cx + d, cy, cx - d, cy + h, w, color);
    } else {
        const float s = direction == 1 ? -1.f : 1.f;
        m_gfx.segment(cx - h, cy - d * s, cx, cy + d * s, w, color);
        m_gfx.segment(cx, cy + d * s, cx + h, cy - d * s, w, color);
    }
}

void Frontend::draw() {
    int width = 0, height = 0;
    m_host.drawable_size(width, height);
    m_gfx.begin(width, height);
    draw_background();
    const float live = ease_out(m_live_t);
    if (m_mode != Mode::launching || m_launch_t < 0.75f) {
        if (live < 1.f)
            draw_home(live);
        if (m_mode != Mode::home)
            draw_live(live);
        if (m_settings.t > 0.f)
            draw_settings();
        draw_status(m_mode == Mode::home ? 0.f : live);
        draw_bottom(m_mode == Mode::home ? 0.f : live);
        if (m_dialog.t > 0.f)
            draw_dialog();
    }
    if (m_mode == Mode::launching)
        draw_launch();
    m_gfx.end();
}

void Frontend::draw_background(float alpha) {
    const Rect full{ 0, 0, SCREEN_W, SCREEN_H };
    m_gfx.rect(full, Color::hex(0x132a4a, alpha), Color::hex(0x050912, alpha));
    // The focused app's own picture, blurred, crossfading as the focus moves:
    // drawn over itself with a backdrop under a half-drawn one, so a fading
    // layer covers what is behind it evenly.
    if (m_backdrop_old)
        m_gfx.image(m_backdrop_old, full, 0, { 1, 1, 1, 0.62f * (1.f - m_backdrop_mix) * alpha });
    if (m_backdrop)
        m_gfx.image(m_backdrop, full, 0, { 1, 1, 1, 0.62f * m_backdrop_mix * alpha });
    m_gfx.rect(full, { 0, 0, 0, 0.38f * alpha }, { 0, 0, 0, 0.78f * alpha });
    // Light from above.
    m_gfx.rounded_rect(Rect::centered(SCREEN_W * 0.5f, -140.f, 1500.f, 420.f), 210.f, { 1, 1, 1, 0.07f * alpha }, 160.f);
}

void Frontend::draw_status(float live_amount) {
    // Left: the open LiveArea's game.
    if (live_amount > 0.f && m_live_app >= 0 && m_settings.t < 1.f) {
        const AppInfo &app = m_apps[m_live_app];
        const float a = live_amount * (1.f - m_settings.t);
        const float w = m_fonts.draw(app.title, 50.f, 31.f, 20.f, WHITE.with_alpha(a), Align::left, true, 640.f);
        if (!app.settings_app) {
            std::string detail = app.title_id;
            if (!app.version.empty())
                detail += "   " + app.version;
            m_fonts.draw(detail, 50.f + w + 16.f, 31.f, 16.f, { 1, 1, 1, 0.55f * a });
        }
    }

    // Right: the battery, then the time.
    float x = SCREEN_W - 44.f;
    const Status status = m_host.status();
    if (status.battery >= 0) {
        const Rect body{ x - 30.f, 17.f, 30.f, 15.f };
        m_gfx.rounded_outline(body, 3.5f, 1.6f, { 1, 1, 1, 0.85f });
        m_gfx.rounded_rect({ body.x + body.w + 1.f, 21.5f, 2.5f, 6.f }, 1.f, { 1, 1, 1, 0.85f });
        const float fill = (body.w - 5.f) * clamp01(status.battery / 100.f);
        const Color level = status.charging ? Color::hex(0x5fe08a) : status.battery <= 15 ? Color::hex(0xff5a4f) : Color{ 1, 1, 1, 0.92f };
        if (fill > 0.f)
            m_gfx.rounded_rect({ body.x + 2.5f, body.y + 2.5f, fill, body.h - 5.f }, 1.5f, level);
        char percent[8];
        std::snprintf(percent, sizeof(percent), "%d%%", status.battery);
        x = body.x - 10.f;
        x -= m_fonts.draw(percent, x, 31.f, 17.f, { 1, 1, 1, 0.8f }, Align::right) + 18.f;
    }
    if (status.hour >= 0) {
        char clock[8];
        std::snprintf(clock, sizeof(clock), "%d:%02d", status.hour, status.minute);
        m_fonts.draw(clock, x, 31.f, 20.f, WHITE, Align::right, true);
    }
}

void Frontend::draw_hint_bar() {
    const Rect bar{ 0, HINT_BAR_Y, SCREEN_W, HINT_BAR_H };
    m_gfx.rect(bar, { 0.03f, 0.04f, 0.06f, 0.62f }, { 0.02f, 0.02f, 0.03f, 0.78f });
    m_gfx.rect({ 0, HINT_BAR_Y, SCREEN_W, 1.f }, { 1, 1, 1, 0.14f }, { 1, 1, 1, 0.14f });
}

void Frontend::draw_hints(const std::vector<std::pair<char, const char *>> &hints, float alpha) {
    if (alpha <= 0.f)
        return;
    const float cy = HINT_BAR_Y + HINT_BAR_H * 0.5f;
    const float label_size = 19.f;
    const float baseline = cy + m_fonts.cap_height(label_size) * 0.5f;
    float x = SCREEN_W - 44.f;
    for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
        const float label_w = m_fonts.measure(it->second, label_size);
        m_fonts.draw(it->second, x, baseline, label_size, { 1, 1, 1, 0.9f * alpha }, Align::right);
        x -= label_w + 10.f;
        // The button, as the Switch draws its own: a light disc with its letter.
        const float bx = x - 13.f;
        m_gfx.rounded_rect(Rect::centered(bx, cy, 27.f, 27.f), 13.5f, { 1, 1, 1, 0.95f * alpha });
        if (it->first == '-')
            m_gfx.rounded_rect(Rect::centered(bx, cy, 11.f, 2.6f), 1.3f, Color::hex(0x15181d, alpha));
        else
            m_fonts.draw_centered(static_cast<char32_t>(it->first), bx, cy, it->first == '+' ? 20.f : 16.f,
                Color::hex(0x15181d, alpha), true);
        x = bx - 13.f - 30.f;
    }
}

void Frontend::draw_bottom(float live_amount) {
    draw_hint_bar();
    if (m_dialog.open) {
        draw_hints({ { 'A', "OK" } }, 1.f);
        return;
    }
    const float settings = ease_out(m_settings.t);
    if (settings > 0.f) {
        if (m_settings.picker.open)
            draw_hints({ { 'A', "OK" }, { 'B', "Back" } }, settings);
        else
            draw_hints({ { 'A', "Select" }, { 'B', "Back" } }, settings);
    }
    const float rest = 1.f - settings;
    if (rest <= 0.f)
        return;
    if (m_mode == Mode::home || live_amount < 1.f)
        draw_hints({ { 'A', "Open" }, { 'Y', "Install" }, { '+', "Exit" } }, (1.f - live_amount) * rest);
    if (live_amount > 0.f) {
        const bool settings_app = m_live_app >= 0 && m_apps[m_live_app].settings_app;
        const char *action = m_live_focus == 1 && has_settings_button() ? "Settings" : settings_app ? "Open" : "Start";
        draw_hints({ { 'A', action }, { 'B', "Back" } }, live_amount * rest);
    }
}

void Frontend::draw_bubble(const Texture &icon, float cx, float cy, float d, float focus, float alpha, bool settings_app) {
    const float r = d * 0.5f;
    m_gfx.rounded_rect(Rect::centered(cx, cy + 7.f, d * 0.9f, d * 0.9f), r * 0.9f, { 0, 0, 0, 0.5f * alpha }, 18.f);
    if (focus > 0.01f)
        m_gfx.rounded_rect(Rect::centered(cx, cy, d + 10.f, d + 10.f), r + 5.f, ACCENT.with_alpha(0.6f * focus * alpha), 30.f);
    const Rect body = Rect::centered(cx, cy, d, d);
    const float light = 0.82f + 0.18f * focus;
    if (icon) {
        m_gfx.image(icon, body, r, { light, light, light, alpha });
    } else if (settings_app) {
        m_gfx.rounded_rect(body, r, SETTINGS_GREEN.with_alpha(alpha), Color::hex(0x1a5a09, alpha));
        draw_sliders_icon(cx, cy, d * 0.42f, WHITE.with_alpha(alpha));
    } else {
        m_gfx.rounded_rect(body, r, Color::hex(0x5a6b80, alpha), Color::hex(0x2c3644, alpha));
    }
    // The glass: a highlight across the top and a light rim.
    m_gfx.rounded_rect(Rect::centered(cx, cy - d * 0.25f, d * 0.72f, d * 0.34f), d * 0.17f,
        { 1, 1, 1, 0.24f * alpha }, { 1, 1, 1, 0.f });
    m_gfx.rounded_outline(body, r, 2.f + 1.5f * focus, { 1, 1, 1, (0.32f + 0.6f * focus) * alpha });
}

void Frontend::draw_home(float live_amount) {
    // Opening a LiveArea zooms into the focused bubble.
    const int count = app_count();
    const Slot focus = slot_of(m_focus, count);
    const float focus_y = focus.y + (focus.page - m_page_scroll) * SCREEN_H;
    m_gfx.set_transform({ 1.f + 0.45f * live_amount, focus.x, focus_y, 0, 0, 1.f - live_amount });

    const int pages = (count + PER_PAGE - 1) / PER_PAGE;
    const int first = std::max(0, static_cast<int>(std::floor(m_page_scroll)) * PER_PAGE);
    const int last = std::min(count, (static_cast<int>(std::ceil(m_page_scroll)) + 1) * PER_PAGE);
    for (int i = first; i < last; i++) {
        const Slot slot = slot_of(i, count);
        const float y = slot.y + (slot.page - m_page_scroll) * SCREEN_H;
        if (y < -BUBBLE || y > SCREEN_H + BUBBLE)
            continue;
        const float f = m_focus_amount[i];
        const float bob = std::sin(m_time * 2.1f) * 2.5f * f;
        const float d = BUBBLE * (1.f + 0.13f * f);
        draw_bubble(m_icons[i], slot.x, y + bob, d, f, 1.f, m_apps[i].settings_app);
        if (m_apps[i].own_settings) {
            // A game with its own settings carries their mark.
            const float bx = slot.x + d * 0.36f, by = y + bob + d * 0.36f;
            m_gfx.rounded_rect(Rect::centered(bx, by + 2.f, 30.f, 30.f), 15.f, { 0, 0, 0, 0.45f }, 8.f);
            m_gfx.rounded_rect(Rect::centered(bx, by, 28.f, 28.f), 14.f, Color::hex(0x2bb6ec), Color::hex(0x1590c8));
            m_gfx.rounded_outline(Rect::centered(bx, by, 28.f, 28.f), 14.f, 1.5f, { 1, 1, 1, 0.85f });
            draw_sliders_icon(bx, by, 14.f, WHITE);
        }
    }

    // The pages, on the right.
    if (pages > 1) {
        const float spacing = 22.f;
        const float top = SCREEN_H * 0.5f - (pages - 1) * spacing * 0.5f + 8.f;
        for (int p = 0; p < pages; p++) {
            const float near = clamp01(1.f - std::fabs(p - m_page_scroll));
            const float d = 8.f + 5.f * near;
            m_gfx.rounded_rect(Rect::centered(SCREEN_W - 30.f, top + p * spacing, d, d), d * 0.5f, { 1, 1, 1, 0.35f + 0.6f * near });
        }
    }
    m_gfx.reset_transform();
    draw_header(1.f - live_amount);
}

void Frontend::draw_header(float alpha) {
    if (alpha <= 0.f)
        return;
    const float mix = ease_out(m_header_mix);
    const auto name = [&](int app, float a, float dy) {
        if (app < 0 || app >= app_count() || a <= 0.01f)
            return;
        const AppInfo &info = m_apps[app];
        text_shadowed(info.title, HEADER_X, HEADER_Y + dy, 30.f, WHITE.with_alpha(a), Align::left, true, 820.f);
        if (info.settings_app)
            return;
        std::string detail = info.title_id;
        if (!info.version.empty())
            detail += "   " + info.version;
        text_shadowed(detail, HEADER_X, HEADER_Y + 28.f + dy, 17.f, { 1, 1, 1, 0.58f * a }, Align::left);
    };
    name(m_header_old, alpha * (1.f - mix), -5.f * mix);
    name(m_header_app, alpha * mix, 5.f * (1.f - mix));
}

void Frontend::draw_live(float live_amount) {
    if (m_live_app < 0)
        return;
    const Slot focus = slot_of(m_live_app, app_count());
    const float focus_y = focus.y + (focus.page - m_page_scroll) * SCREEN_H;
    const Rect panel = vita_rect(LIVEAREA_BACKGROUND_RECT);
    const float s = lerp(0.62f, 1.f, live_amount);
    m_gfx.set_transform({ s, panel.cx(), panel.cy(), (focus.x - panel.cx()) * (1.f - live_amount) * 0.6f,
        (focus_y - panel.cy()) * (1.f - live_amount) * 0.6f, live_amount });

    const float content = m_live_content;
    m_gfx.rounded_rect(panel, 16.f, { 0, 0, 0, 0.55f }, 34.f);
    m_gfx.rounded_rect(panel, 16.f, Color::hex(0x2b3747), Color::hex(0x141a23));
    if (m_live.background)
        m_gfx.image(m_live.background, panel, 16.f, { 1, 1, 1, content });
    m_gfx.rounded_outline(panel, 16.f, 1.2f, { 1, 1, 1, 0.12f });

    for (const auto &frame : m_live.frames) {
        if (frame.background)
            m_gfx.image(frame.background, vita_rect(frame.background_rect), 0, { 1, 1, 1, content });
        if (frame.image)
            m_gfx.image(frame.image, vita_rect(frame.image_rect), 0, { 1, 1, 1, content });
        if (!frame.lines.empty()) {
            const Rect block = vita_rect(frame.text_rect);
            const float size = frame.text_size * VITA;
            const float line = frame.line_height * VITA;
            const Align align = frame.text_align < 0 ? Align::left : frame.text_align > 0 ? Align::right : Align::center;
            const float x = frame.text_align < 0 ? block.x : frame.text_align > 0 ? block.x + block.w : block.cx();
            for (size_t i = 0; i < frame.lines.size(); i++) {
                const float baseline = block.y + line * (static_cast<float>(i) + 0.5f) + m_fonts.cap_height(size, frame.bold) * 0.5f;
                m_fonts.draw(frame.lines[i], x, baseline, size, frame.text_color.with_alpha(content), align, frame.bold, block.w);
            }
        }
    }

    // The game's bubble on the left edge.
    draw_bubble(m_icons[m_live_app], VITA_X + 37.f, 150.f, 66.f, 0.f, 1.f, m_apps[m_live_app].settings_app);

    const bool launching = m_mode == Mode::launching;
    // The game's settings, where the Vita puts a LiveArea's buttons: above the gate.
    if (has_settings_button()) {
        const Rect button = settings_button();
        const bool own = m_apps[m_live_app].own_settings;
        if (m_live_focus == 1 && !launching)
            draw_glow_ring(button, button.w * 0.5f, live_amount);
        m_gfx.rounded_rect(Rect::centered(button.cx(), button.cy() + 4.f, button.w * 0.92f, button.h * 0.92f), button.w * 0.46f, { 0, 0, 0, 0.45f }, 12.f);
        m_gfx.rounded_rect(button, button.w * 0.5f, Color::hex(0x2a3544, 0.95f), Color::hex(0x141a23, 0.95f));
        m_gfx.rounded_rect(Rect::centered(button.cx(), button.y + button.h * 0.26f, button.w * 0.7f, button.h * 0.3f), button.h * 0.15f,
            { 1, 1, 1, 0.16f }, { 1, 1, 1, 0.f });
        m_gfx.rounded_outline(button, button.w * 0.5f, 1.5f, own ? ACCENT : Color{ 1, 1, 1, 0.4f });
        draw_sliders_icon(button.cx(), button.cy(), button.w * 0.42f, own ? ACCENT_LIGHT : WHITE);
    }

    // The gate, which starts the game.
    if (!launching) {
        const Rect gate = vita_rect(m_live.gate_rect);
        const bool focused = m_live_focus == 0;
        const float p = pulse();
        m_gfx.rounded_rect(gate, 14.f, { 0, 0, 0, 0.5f }, 24.f);
        if (focused)
            m_gfx.rounded_rect(Rect::centered(gate.cx(), gate.cy(), gate.w + 8.f, gate.h + 8.f), 18.f, ACCENT.with_alpha(0.25f + 0.25f * p), 22.f);
        if (m_live.gate) {
            m_gfx.image(m_live.gate, gate, 13.f, { 1, 1, 1, content });
        } else {
            m_gfx.rounded_rect(gate, 13.f, Color::hex(0x323836), Color::hex(0x1f2423));
            if (m_icons[m_live_app])
                m_gfx.image(m_icons[m_live_app], Rect::centered(gate.cx(), gate.y + 76.f, 104.f, 104.f), 0);
            else if (m_apps[m_live_app].settings_app)
                draw_sliders_icon(gate.cx(), gate.y + 74.f, 64.f, WHITE);
        }
        m_gfx.rounded_outline(gate, 13.f, 3.5f, { 1, 1, 1, focused ? 0.62f + 0.3f * p : 0.45f });
        const Rect start = Rect::centered(gate.cx(), gate.y + gate.h - 30.f, 150.f, 40.f);
        m_gfx.rounded_rect(start, 20.f, { 0, 0, 0, 0.4f }, 12.f);
        m_gfx.rounded_rect(start, 20.f, Color::hex(0x2bb6ec), Color::hex(0x1590c8));
        m_gfx.rounded_rect(Rect::centered(start.cx(), start.y + 10.f, start.w - 16.f, 14.f), 7.f, { 1, 1, 1, 0.22f }, { 1, 1, 1, 0.f });
        m_fonts.draw(m_apps[m_live_app].settings_app ? "Open" : "Start", start.cx(), start.cy() + m_fonts.cap_height(20.f, true) * 0.5f,
            20.f, WHITE, Align::center, true);
    }
    m_gfx.reset_transform();
}

void Frontend::draw_launch() {
    // The gate opens over the whole screen, then the game takes over.
    const float t = m_launch_t;
    const float grow = ease_in_out(t / 0.7f);
    const Rect gate = vita_rect(m_live.gate_rect);
    const Rect full{ 0, 0, SCREEN_W, SCREEN_H };
    const Rect r = lerp(gate, full, grow);
    const float radius = lerp(13.f, 0.f, grow);
    if (m_live.gate)
        m_gfx.image(m_live.gate, r, radius);
    else {
        m_gfx.rounded_rect(r, radius, Color::hex(0x323836), Color::hex(0x1f2423));
        if (m_icons[m_live_app])
            m_gfx.image(m_icons[m_live_app], Rect::centered(r.cx(), r.cy(), 104.f * (1 + grow), 104.f * (1 + grow)), 0);
    }
    const float dark = clamp01((t - 0.55f) / 0.4f);
    m_gfx.rect(full, { 0, 0, 0, dark }, { 0, 0, 0, dark });
}

void Frontend::draw_settings() {
    // The Settings app opens over the focused game's blurred picture: a glass
    // card of rows, and the choices in a glass panel from the right.
    const float t = ease_out(m_settings.t);
    // The game's page: its blurred picture over what was on screen.
    draw_background(t);
    m_gfx.rect({ 0, 0, SCREEN_W, SCREEN_H }, { 0, 0, 0, 0.15f * t }, { 0, 0, 0, 0.3f * t });
    m_gfx.set_transform({ lerp(0.97f, 1.f, t), SCREEN_W * 0.5f, SCREEN_H * 0.5f, 0, 0, t });

    const bool game = m_settings.app >= 0;
    const auto &pages = m_settings.scope.pages;
    const auto &picker = m_settings.picker;

    // Header: whose settings, and where in them.
    const int icon_app = game ? m_settings.app : 0;
    draw_bubble(m_icons[icon_app], CARD_X + 30.f, 92.f, 58.f, 0.f, 1.f, m_apps[icon_app].settings_app);
    const std::string owner = game ? m_apps[m_settings.app].title : std::string("Settings");
    if (m_settings.level == 0) {
        m_fonts.draw(owner, CARD_X + 76.f, 102.f, 30.f, WHITE, Align::left, true, CARD_W - 120.f);
    } else {
        m_fonts.draw(owner, CARD_X + 76.f, 80.f, 17.f, TEXT_DIM, Align::left, false, CARD_W - 120.f);
        m_fonts.draw(pages[m_settings.page].title, CARD_X + 76.f, 112.f, 28.f, WHITE, Align::left, true, CARD_W - 120.f);
    }

    // The card fits its rows, up to the bottom bar.
    const int rows = settings_rows();
    const float card_bottom = std::min(CARD_BOTTOM, LIST_Y + rows * ROW_H + 8.f);
    const Rect card{ CARD_X, CARD_Y, CARD_W, card_bottom - CARD_Y };
    draw_glass(card, 20.f, 1.f);

    // Rows: a name on the left, its value (or the way in) on the right.
    const Rect view{ CARD_X, LIST_Y, CARD_W, LIST_BOTTOM - LIST_Y };
    m_gfx.set_clip(&view);
    const float label_size = 21.f, value_size = 19.f;
    for (int i = 0; i < rows; i++) {
        const float y = LIST_Y + i * ROW_H - m_settings.scroll;
        if (y + ROW_H < view.y || y > view.y + view.h)
            continue;
        const float mid = y + ROW_H * 0.5f;
        std::string label, value;
        bool differs = false, arrow = false;
        if (m_settings.level == 0) {
            if (game && i == 0) {
                label = "Settings to use";
                value = m_settings.scope.own ? "This game's" : "Global";
                differs = m_settings.scope.own;
            } else {
                label = pages[i - (game ? 1 : 0)].title;
                arrow = true;
            }
        } else {
            const Setting &setting = pages[m_settings.page].settings[i];
            label = setting.label;
            if (!setting.choices.empty())
                value = setting.choices[std::clamp<size_t>(setting.value, 0, setting.choices.size() - 1)].label;
            differs = game && setting.global >= 0 && setting.value != setting.global;
        }
        const bool selected = i == m_settings.row && !picker.open;
        if (selected)
            draw_row_highlight({ CARD_X + 10.f, y + 3.f, CARD_W - 20.f, ROW_H - 6.f }, 1.f);
        else if (i > 0)
            m_gfx.rect({ CARD_X + 28.f, y, CARD_W - 56.f, 1.f }, SEPARATOR, SEPARATOR);
        if (differs)
            m_gfx.rounded_rect(Rect::centered(CARD_X + 30.f, mid, 7.f, 7.f), 3.5f, ACCENT);
        m_fonts.draw(label, CARD_X + 44.f, mid + m_fonts.cap_height(label_size) * 0.5f, label_size,
            selected ? WHITE : Color{ 1, 1, 1, 0.88f }, Align::left, false, CARD_W * 0.55f);
        const float right = CARD_X + CARD_W - 36.f;
        if (arrow)
            draw_chevron(right - 4.f, mid, 16.f, 0, TEXT_DIM);
        else if (!value.empty())
            m_fonts.draw(value, right, mid + m_fonts.cap_height(value_size) * 0.5f, value_size,
                differs ? ACCENT_LIGHT : (selected ? Color{ 1, 1, 1, 0.9f } : TEXT_DIM), Align::right, differs, CARD_W * 0.38f);
    }
    m_gfx.set_clip(nullptr);
    const float content = rows * ROW_H;
    if (content > view.h) {
        const float bar_h = std::max(40.f, view.h * view.h / content);
        const float bar_y = view.y + (view.h - bar_h) * clamp01(m_settings.scroll / (content - view.h));
        m_gfx.rounded_rect({ CARD_X + CARD_W - 12.f, bar_y, 4.f, bar_h }, 2.f, { 1, 1, 1, 0.22f });
    }

    // The choices, in a panel from the right; the current one has a check mark.
    if (picker.t > 0.f) {
        const float pt = ease_out(picker.t);
        m_gfx.rect({ 0, 0, SCREEN_W, SCREEN_H }, { 0, 0, 0, 0.3f * pt }, { 0, 0, 0, 0.3f * pt });
        std::vector<std::string> labels;
        int current = 0;
        std::string heading;
        if (m_settings.level == 0) {
            labels = { "Global settings", "This game's settings" };
            current = m_settings.scope.own ? 1 : 0;
            heading = "Settings to use";
        } else {
            const Setting &setting = pages[m_settings.page].settings[m_settings.row];
            for (const SettingChoice &choice : setting.choices)
                labels.push_back(choice.label);
            current = setting.value;
            heading = setting.label;
        }
        m_gfx.set_transform({ 1.f, 0, 0, (1.f - pt) * 120.f, 0, pt * t });
        const Rect panel{ PANEL_X, PANEL_Y, PANEL_W, PANEL_BOTTOM - PANEL_Y };
        m_gfx.rounded_rect(panel, 22.f, { 0, 0, 0, 0.55f }, 36.f);
        m_gfx.rounded_rect(panel, 22.f, Color::hex(0x1d2532, 0.98f), Color::hex(0x10141b, 0.98f));
        m_gfx.rounded_outline(panel, 22.f, 1.2f, { 1, 1, 1, 0.1f });
        m_fonts.draw(heading, panel.x + 30.f, panel.y + 48.f, 22.f, WHITE, Align::left, true, panel.w - 60.f);
        m_gfx.rect({ panel.x + 20.f, PANEL_LIST_Y - 10.f, panel.w - 40.f, 1.f }, SEPARATOR, SEPARATOR);
        const Rect panel_view{ panel.x, PANEL_LIST_Y - 6.f, panel.w, PANEL_BOTTOM - 8.f - PANEL_LIST_Y + 6.f };
        m_gfx.set_clip(&panel_view);
        for (size_t i = 0; i < labels.size(); i++) {
            const float y = PANEL_LIST_Y + i * PANEL_ROW_H - picker.scroll;
            if (y + PANEL_ROW_H < panel_view.y || y > panel_view.y + panel_view.h)
                continue;
            const float mid = y + PANEL_ROW_H * 0.5f;
            if (static_cast<int>(i) == picker.choice)
                draw_row_highlight({ panel.x + 10.f, y + 2.f, panel.w - 20.f, PANEL_ROW_H - 4.f }, 1.f);
            const bool on = static_cast<int>(i) == current;
            if (on)
                draw_check(panel.x + 40.f, mid, 22.f, ACCENT_LIGHT);
            m_fonts.draw(labels[i], panel.x + 66.f, mid + m_fonts.cap_height(20.f) * 0.5f, 20.f, on ? WHITE : Color{ 1, 1, 1, 0.82f },
                Align::left, on, panel.w - 90.f);
        }
        m_gfx.set_clip(nullptr);
    }
    m_gfx.reset_transform();
}

void Frontend::draw_dialog() {
    // A message on a glass card over the dimmed screen, and OK.
    const float t = ease_out(m_dialog.t);
    m_gfx.rect({ 0, 0, SCREEN_W, SCREEN_H }, { 0, 0, 0, 0.5f * t }, { 0, 0, 0, 0.5f * t });
    const float w = 700.f;
    const float text_size = 21.f, line_h = 31.f;
    const std::vector<std::string> lines = wrap(m_dialog.text, text_size, w - 100.f);
    const float h = 56.f + lines.size() * line_h + 34.f + 48.f + 34.f;
    const Rect card = Rect::centered(SCREEN_W * 0.5f, SCREEN_H * 0.5f - 10.f, w, h);
    m_gfx.set_transform({ lerp(0.94f, 1.f, t), card.cx(), card.cy(), 0, 0, t });
    m_gfx.rounded_rect(card, 22.f, { 0, 0, 0, 0.55f }, 36.f);
    m_gfx.rounded_rect(card, 22.f, Color::hex(0x1d2532, 0.98f), Color::hex(0x10141b, 0.98f));
    m_gfx.rounded_outline(card, 22.f, 1.2f, { 1, 1, 1, 0.1f });
    float y = card.y + 56.f;
    for (const std::string &line : lines) {
        m_fonts.draw(line, card.cx(), y + m_fonts.cap_height(text_size) * 0.5f, text_size, WHITE, Align::center);
        y += line_h;
    }
    const Rect ok = Rect::centered(card.cx(), card.y + card.h - 34.f - 24.f, 220.f, 48.f);
    draw_glow_ring(Rect::centered(ok.cx(), ok.cy(), ok.w + 8.f, ok.h + 8.f), 28.f, t);
    m_gfx.rounded_rect(ok, 24.f, Color::hex(0x2bb6ec), Color::hex(0x1590c8));
    m_gfx.rounded_rect(Rect::centered(ok.cx(), ok.y + 12.f, ok.w - 20.f, 16.f), 8.f, { 1, 1, 1, 0.22f }, { 1, 1, 1, 0.f });
    m_fonts.draw("OK", ok.cx(), ok.cy() + m_fonts.cap_height(20.f, true) * 0.5f, 20.f, WHITE, Align::center, true);
    m_gfx.reset_transform();
}

} // namespace

Result run(Host &host, const std::vector<AppInfo> &apps, const Options &options) {
    Frontend frontend(host, apps, options);
    return frontend.run();
}

} // namespace vfe
