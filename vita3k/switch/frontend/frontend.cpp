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

#include "frontend.h"

#include "fe_assets.h"
#include "fe_gfx.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vfe {

namespace {

constexpr float SCREEN_W = 1280.f;
constexpr float SCREEN_H = 720.f;

// The home screen: pages of bubbles in staggered rows.
constexpr int ROWS = 3;
constexpr int ROW_COUNTS[ROWS] = { 5, 4, 5 };
constexpr int PER_PAGE = 14;
constexpr float ROW_Y[ROWS] = { 214.f, 376.f, 538.f };
constexpr float COLUMN_STEP = 206.f;
constexpr float BUBBLE = 124.f;

// The LiveArea: the Vita's 960x544 screen at 1.25x, under the status bar.
constexpr float LIVE_SCALE = 1.25f;
constexpr float LIVE_X = 40.f;
constexpr float LIVE_Y = 40.f;

constexpr float STATUS_BASELINE = 31.f;
constexpr float HINT_BASELINE = 697.f;

const Color ACCENT = Color::hex(0x1aa2df);
const Color WHITE{ 1, 1, 1, 1 };
const Color SHADOW{ 0, 0, 0, 0.55f };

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

Rect live_rect(const Rect &vita) {
    return { LIVE_X + vita.x * LIVE_SCALE, LIVE_Y + vita.y * LIVE_SCALE, vita.w * LIVE_SCALE, vita.h * LIVE_SCALE };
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
    }

    Result run();

private:
    enum class Mode { home, opening, live, closing, launching };

    void load();
    void unload();
    void update(float dt, const Input &input);
    void handle_home(uint32_t pressed, uint32_t repeated, const Input &input);
    void handle_live(uint32_t pressed, const Input &input);
    void move_focus(int index);
    int app_count() const { return static_cast<int>(m_apps.size()); }
    int nearest_in_row(int page, int row, float x) const;
    void open_live();
    void receive_images();
    void free_live();

    void draw();
    void draw_background();
    void draw_status(float live_amount);
    void draw_home(float live_amount);
    void draw_empty();
    void draw_live(float live_amount);
    void draw_launch();
    void draw_hints(const std::vector<std::pair<char, const char *>> &hints, float alpha);
    void draw_bubble(const Texture &icon, float cx, float cy, float d, float focus, float alpha);
    void text_shadowed(const std::string &text, float x, float y, float size, Color color, Align align, bool bold = false, float max_width = 0);

    Host &m_host;
    std::vector<AppInfo> m_apps;
    const Options &m_options;
    Gfx m_gfx;
    Fonts m_fonts;
    std::unique_ptr<ImageLoader> m_loader;
    std::vector<Texture> m_icons;
    std::vector<float> m_focus_amount;

    Mode m_mode = Mode::home;
    int m_focus = 0;
    float m_page_scroll = 0;
    float m_live_t = 0; // 0 home .. 1 LiveArea
    float m_launch_t = 0;
    float m_time = 0;
    LiveTextures m_live;
    int m_live_app = -1;
    float m_live_content = 0; // the LiveArea's pictures fading in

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

    float m_notice_time = 0;
    bool m_done = false;
    Result m_result;
};

void Frontend::load() {
    m_icons.resize(m_apps.size());
    m_focus_amount.assign(m_apps.size(), 0.f);
    for (size_t i = 0; i < m_apps.size(); i++) {
        const Image icon = load_image(m_apps[i].app_dir + "/sce_sys/icon0.png");
        if (icon)
            m_icons[i] = m_gfx.create_texture(icon.width, icon.height, icon.rgba.data(), true);
        if (!m_options.focus_title_id.empty() && m_apps[i].title_id == m_options.focus_title_id)
            m_focus = static_cast<int>(i);
    }
    if (!m_apps.empty()) {
        m_focus_amount[m_focus] = 1.f;
        m_page_scroll = static_cast<float>(slot_of(m_focus, app_count()).page);
        m_backdrop_wanted = m_focus;
    }
    m_loader = std::make_unique<ImageLoader>();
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
}

Result Frontend::run() {
    if (!m_gfx.init())
        return { Action::exit, {} };
    m_fonts.init(m_gfx, m_options.regular_fonts, m_options.bold_fonts);
    load();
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
    unload();
    m_fonts.shutdown();
    m_gfx.shutdown();
    return m_result;
}

// ---------------------------------------------------------------------------

void Frontend::update(float dt, const Input &input) {
    m_time += dt;
    m_notice_time += dt;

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
    const uint32_t pressed = held & ~m_held;
    uint32_t repeated = pressed;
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

    receive_images();

    switch (m_mode) {
    case Mode::home:
        handle_home(pressed, repeated, input);
        break;
    case Mode::opening:
        m_live_t = std::min(1.f, m_live_t + dt / 0.42f);
        if (m_live_t >= 1.f)
            m_mode = Mode::live;
        handle_live(pressed, input);
        break;
    case Mode::live:
        handle_live(pressed, input);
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
    }
    m_touch_was = input.touching;

    // Bubbles grow into focus and back.
    for (size_t i = 0; i < m_focus_amount.size(); i++)
        m_focus_amount[i] = approach(m_focus_amount[i], static_cast<int>(i) == m_focus ? 1.f : 0.f, 14.f, dt);
    if (!m_apps.empty())
        m_page_scroll = approach(m_page_scroll, static_cast<float>(slot_of(m_focus, app_count()).page), 11.f, dt);
    if (m_live.loaded)
        m_live_content = approach(m_live_content, 1.f, 10.f, dt);

    // The backdrop follows the focus once it rests for a moment.
    if (!m_apps.empty() && m_backdrop_wanted != m_focus) {
        m_backdrop_wanted = m_focus;
        m_backdrop_wait = 0.f;
    }
    if (m_backdrop_wanted >= 0 && m_backdrop_wanted != m_backdrop_app) {
        m_backdrop_wait += dt;
        if (m_backdrop_wait >= 0.12f && m_backdrop_wait - dt < 0.12f)
            m_loader->request(m_backdrop_wanted, ImageLoader::Kind::backdrop, m_apps[m_backdrop_wanted].app_dir);
    }
    m_backdrop_mix = approach(m_backdrop_mix, 1.f, 5.f, dt);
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
        } else if (result.app == m_live_app && !m_live.loaded) {
            const LiveArea &area = result.livearea;
            if (area.background)
                m_live.background = m_gfx.create_texture(area.background.width, area.background.height, area.background.rgba.data(), true);
            if (area.gate)
                m_live.gate = m_gfx.create_texture(area.gate.width, area.gate.height, area.gate.rgba.data(), true);
            if (area.loaded)
                m_live.gate_rect = area.gate_rect;
            for (const LiveAreaFrame &frame : area.frames) {
                LiveTextures::Frame out;
                const auto upload = [this](const Image &image) {
                    return image ? m_gfx.create_texture(image.width, image.height, image.rgba.data(), true) : Texture{};
                };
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
    for (int i = page * PER_PAGE; i < std::min<int>((page + 1) * PER_PAGE, static_cast<int>(m_apps.size())); i++) {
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
    if (index < 0 || index >= static_cast<int>(m_apps.size()))
        return;
    m_focus = index;
}

void Frontend::open_live() {
    if (m_apps.empty())
        return;
    free_live();
    m_live_app = m_focus;
    m_loader->request(m_live_app, ImageLoader::Kind::livearea, m_apps[m_live_app].app_dir);
    m_mode = Mode::opening;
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
    if (m_apps.empty())
        return;

    const int count = static_cast<int>(m_apps.size());
    const int pages = (count + PER_PAGE - 1) / PER_PAGE;
    const Slot here = slot_of(m_focus, app_count());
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
            if (target >= 0 && target != m_focus)
                move_focus(target);
        }
    }
    if (pressed & (BUTTON_L | BUTTON_R)) {
        const int page = here.page + ((pressed & BUTTON_R) ? 1 : -1);
        if (page >= 0 && page < pages) {
            int target = nearest_in_row(page, here.row, here.x);
            if (target < 0)
                target = count - 1;
            move_focus(target);
        }
    }
    if (pressed & BUTTON_A) {
        open_live();
        return;
    }

    // Touch: a tap opens a bubble, a swipe turns the page.
    if (input.touching && !m_touch_was) {
        m_touch_start_x = input.touch_x;
        m_touch_start_y = input.touch_y;
        m_touch_start_time = m_host.seconds();
    } else if (!input.touching && m_touch_was) {
        const float dy = input.touch_y - m_touch_start_y;
        const float dx = input.touch_x - m_touch_start_x;
        if (std::fabs(dy) > 90.f && std::fabs(dy) > std::fabs(dx)) {
            const int page = here.page + (dy < 0 ? 1 : -1);
            if (page >= 0 && page < pages)
                move_focus(nearest_in_row(page, 0, SCREEN_W * 0.5f) >= 0 ? nearest_in_row(page, 0, SCREEN_W * 0.5f) : count - 1);
        } else if (std::hypot(dx, dy) < 24.f && m_host.seconds() - m_touch_start_time < 0.6) {
            const int page = static_cast<int>(std::lround(m_page_scroll));
            for (int i = page * PER_PAGE; i < std::min(count, (page + 1) * PER_PAGE); i++) {
                const Slot slot = slot_of(i, app_count());
                if (std::hypot(input.touch_x - slot.x, input.touch_y - slot.y) < BUBBLE * 0.58f) {
                    m_focus = i;
                    open_live();
                    break;
                }
            }
        }
    }
}

void Frontend::handle_live(uint32_t pressed, const Input &input) {
    if (pressed & BUTTON_B) {
        m_mode = Mode::closing;
        return;
    }
    if (pressed & BUTTON_A) {
        m_mode = Mode::launching;
        m_live_t = 1.f;
        return;
    }
    if (input.touching && !m_touch_was) {
        m_touch_start_x = input.touch_x;
        m_touch_start_y = input.touch_y;
        m_touch_start_time = m_host.seconds();
    } else if (!input.touching && m_touch_was) {
        if (std::hypot(input.touch_x - m_touch_start_x, input.touch_y - m_touch_start_y) < 24.f) {
            const Rect gate = live_rect(m_live.gate_rect);
            const float tx = input.touch_x, ty = input.touch_y;
            if (tx >= gate.x && tx <= gate.x + gate.w && ty >= gate.y && ty <= gate.y + gate.h) {
                m_mode = Mode::launching;
                m_live_t = 1.f;
            } else if (tx < LIVE_X + LIVEAREA_BACKGROUND_RECT.x * LIVE_SCALE) {
                m_mode = Mode::closing;
            }
        }
    }
}

// ---------------------------------------------------------------------------

void Frontend::text_shadowed(const std::string &text, float x, float y, float size, Color color, Align align, bool bold, float max_width) {
    m_fonts.draw(text, x, y + 2.f, size, SHADOW.with_alpha(color.a), align, bold, max_width);
    m_fonts.draw(text, x, y, size, color, align, bold, max_width);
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
        draw_status(m_mode == Mode::home ? 0.f : live);
    }
    if (m_mode == Mode::launching)
        draw_launch();
    m_gfx.end();
}

void Frontend::draw_background() {
    m_gfx.rect({ 0, 0, SCREEN_W, SCREEN_H }, Color::hex(0x132a4a), Color::hex(0x050912));
    const Rect full{ 0, 0, SCREEN_W, SCREEN_H };
    // The focused game's own picture, blurred, crossfading as the focus moves.
    if (m_backdrop_old)
        m_gfx.image(m_backdrop_old, full, 0, { 1, 1, 1, 0.62f * (1.f - m_backdrop_mix) });
    if (m_backdrop)
        m_gfx.image(m_backdrop, full, 0, { 1, 1, 1, 0.62f * m_backdrop_mix });
    m_gfx.rect(full, { 0, 0, 0, 0.38f }, { 0, 0, 0, 0.78f });
    // Light from above, as on the Vita's own wallpapers.
    m_gfx.rounded_rect(Rect::centered(SCREEN_W * 0.5f, -140.f, 1500.f, 420.f), 210.f, { 1, 1, 1, 0.07f }, 160.f);
}

void Frontend::draw_status(float live_amount) {
    // Left: the LiveArea's game.
    if (live_amount > 0.f && m_live_app >= 0) {
        const AppInfo &app = m_apps[m_live_app];
        const Color dim{ 1, 1, 1, 0.55f * live_amount };
        const float w = m_fonts.draw(app.title, 50.f, STATUS_BASELINE, 20.f, WHITE.with_alpha(live_amount), Align::left, true, 640.f);
        std::string detail = app.title_id;
        if (!app.version.empty())
            detail += "   " + app.version;
        m_fonts.draw(detail, 50.f + w + 16.f, STATUS_BASELINE, 16.f, dim);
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
        x -= m_fonts.draw(percent, x, STATUS_BASELINE, 17.f, { 1, 1, 1, 0.8f }, Align::right) + 18.f;
    }
    if (status.hour >= 0) {
        char clock[8];
        std::snprintf(clock, sizeof(clock), "%d:%02d", status.hour, status.minute);
        m_fonts.draw(clock, x, STATUS_BASELINE, 20.f, WHITE, Align::right, true);
    }

    // A note from the last session, for a few seconds.
    if (!m_options.notice.empty() && m_notice_time < 7.f) {
        const float alpha = clamp01(m_notice_time / 0.3f) * clamp01((7.f - m_notice_time) / 0.5f);
        const float w = m_fonts.measure(m_options.notice, 18.f) + 44.f;
        const Rect box = Rect::centered(SCREEN_W * 0.5f, 74.f, std::min(w, 1100.f), 42.f);
        m_gfx.rounded_rect(box, 21.f, { 0.04f, 0.05f, 0.08f, 0.82f * alpha }, 1.f);
        m_gfx.rounded_outline(box, 21.f, 1.2f, { 1, 1, 1, 0.16f * alpha });
        m_fonts.draw(m_options.notice, box.cx(), box.y + 27.f, 18.f, WHITE.with_alpha(alpha), Align::center, false, box.w - 40.f);
    }

    if (m_mode == Mode::home || live_amount < 1.f) {
        const float alpha = 1.f - live_amount;
        if (m_apps.empty())
            draw_hints({ { 'Y', "Install" }, { '+', "Exit" } }, alpha);
        else
            draw_hints({ { 'A', "Open" }, { 'Y', "Install" }, { '+', "Exit" } }, alpha);
    }
    if (live_amount > 0.f)
        draw_hints({ { 'A', "Start" }, { 'B', "Back" } }, live_amount);
}

void Frontend::draw_hints(const std::vector<std::pair<char, const char *>> &hints, float alpha) {
    if (alpha <= 0.f)
        return;
    float x = SCREEN_W - 44.f;
    for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
        const float label_w = m_fonts.measure(it->second, 19.f);
        m_fonts.draw(it->second, x, HINT_BASELINE, 19.f, { 1, 1, 1, 0.88f * alpha }, Align::right);
        x -= label_w + 10.f;
        // The button, as the Switch draws its own: a light disc with its letter.
        const float cx = x - 13.f, cy = HINT_BASELINE - 7.f;
        m_gfx.rounded_rect(Rect::centered(cx, cy, 27.f, 27.f), 13.5f, { 1, 1, 1, 0.94f * alpha });
        const char label[2] = { it->first, 0 };
        m_fonts.draw(label, cx, cy + 6.5f, it->first == '+' ? 21.f : 17.f, Color::hex(0x15181d, alpha), Align::center, true);
        x = cx - 13.f - 30.f;
    }
}

void Frontend::draw_bubble(const Texture &icon, float cx, float cy, float d, float focus, float alpha) {
    const float r = d * 0.5f;
    m_gfx.rounded_rect(Rect::centered(cx, cy + 7.f, d * 0.9f, d * 0.9f), r * 0.9f, { 0, 0, 0, 0.5f * alpha }, 18.f);
    if (focus > 0.01f)
        m_gfx.rounded_rect(Rect::centered(cx, cy, d + 10.f, d + 10.f), r + 5.f, ACCENT.with_alpha(0.6f * focus * alpha), 30.f);
    const Rect body = Rect::centered(cx, cy, d, d);
    if (icon) {
        const float light = 0.82f + 0.18f * focus;
        m_gfx.image(icon, body, r, { light, light, light, alpha });
    } else {
        m_gfx.rounded_rect(body, r, Color::hex(0x5a6b80, alpha), Color::hex(0x2c3644, alpha));
    }
    // The glass: a highlight across the top and a light rim.
    m_gfx.rounded_rect(Rect::centered(cx, cy - d * 0.25f, d * 0.72f, d * 0.34f), d * 0.17f,
        { 1, 1, 1, 0.24f * alpha }, { 1, 1, 1, 0.f });
    m_gfx.rounded_outline(body, r, 2.f + 1.5f * focus, { 1, 1, 1, (0.32f + 0.6f * focus) * alpha });
}

void Frontend::draw_home(float live_amount) {
    if (m_apps.empty()) {
        draw_empty();
        return;
    }
    // Opening a LiveArea zooms into the focused bubble.
    const Slot focus = slot_of(m_focus, app_count());
    const float focus_y = focus.y + (focus.page - m_page_scroll) * SCREEN_H;
    m_gfx.set_transform({ 1.f + 0.45f * live_amount, focus.x, focus_y, 0, 0, 1.f - live_amount });

    const int count = static_cast<int>(m_apps.size());
    const int pages = (count + PER_PAGE - 1) / PER_PAGE;
    const int first = std::max(0, static_cast<int>(std::floor(m_page_scroll)) * PER_PAGE);
    const int last = std::min(count, (static_cast<int>(std::ceil(m_page_scroll)) + 1) * PER_PAGE);
    for (int i = first; i < last; i++) {
        const Slot slot = slot_of(i, app_count());
        const float y = slot.y + (slot.page - m_page_scroll) * SCREEN_H;
        if (y < -BUBBLE || y > SCREEN_H + BUBBLE)
            continue;
        const float f = m_focus_amount[i];
        const float bob = std::sin(m_time * 2.1f) * 2.5f * f;
        draw_bubble(m_icons[i], slot.x, y + bob, BUBBLE * (1.f + 0.13f * f), f, 1.f);
    }
    // The focused game's name under its bubble.
    const float f = m_focus_amount[m_focus];
    text_shadowed(m_apps[m_focus].title, focus.x, focus_y + BUBBLE * 0.5f * 1.13f + 36.f, 21.f, WHITE.with_alpha(f), Align::center, true, 380.f);

    // Pages on the right, as on the Vita.
    if (pages > 1) {
        const float spacing = 22.f;
        const float top = SCREEN_H * 0.5f - (pages - 1) * spacing * 0.5f + 16.f;
        for (int p = 0; p < pages; p++) {
            const float near = clamp01(1.f - std::fabs(p - m_page_scroll));
            const float d = 8.f + 5.f * near;
            m_gfx.rounded_rect(Rect::centered(SCREEN_W - 30.f, top + p * spacing, d, d), d * 0.5f, { 1, 1, 1, 0.35f + 0.6f * near });
        }
    }
    m_gfx.reset_transform();
}

void Frontend::draw_empty() {
    const float cx = SCREEN_W * 0.5f, cy = 290.f;
    const float pulse = 0.5f + 0.5f * std::sin(m_time * 1.6f);
    m_gfx.rounded_rect(Rect::centered(cx, cy, 168.f, 168.f), 84.f, ACCENT.with_alpha(0.18f + 0.1f * pulse), 40.f);
    m_gfx.rounded_rect(Rect::centered(cx, cy, 150.f, 150.f), 75.f, { 1, 1, 1, 0.07f }, { 1, 1, 1, 0.02f });
    m_gfx.rounded_outline(Rect::centered(cx, cy, 150.f, 150.f), 75.f, 2.5f, { 1, 1, 1, 0.45f });
    m_gfx.rounded_rect(Rect::centered(cx, cy, 52.f, 7.f), 3.5f, { 1, 1, 1, 0.8f });
    m_gfx.rounded_rect(Rect::centered(cx, cy, 7.f, 52.f), 3.5f, { 1, 1, 1, 0.8f });
    text_shadowed("No games yet", cx, 430.f, 32.f, WHITE, Align::center, true);
    m_fonts.draw("Put .vpk, .zip or .pkg (with its work.bin) files and the firmware .PUP in", cx, 476.f, 19.f, { 1, 1, 1, 0.72f }, Align::center);
    std::string where = m_options.install_dir + ", then press Y.";
    m_fonts.draw(where, cx, 504.f, 19.f, { 1, 1, 1, 0.72f }, Align::center);
}

void Frontend::draw_live(float live_amount) {
    if (m_live_app < 0)
        return;
    const Slot focus = slot_of(m_live_app, app_count());
    const float focus_y = focus.y + (focus.page - m_page_scroll) * SCREEN_H;
    const Rect panel = live_rect(LIVEAREA_BACKGROUND_RECT);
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
            m_gfx.image(frame.background, live_rect(frame.background_rect), 0, { 1, 1, 1, content });
        if (frame.image)
            m_gfx.image(frame.image, live_rect(frame.image_rect), 0, { 1, 1, 1, content });
        if (!frame.lines.empty()) {
            const Rect block = live_rect(frame.text_rect);
            const float size = frame.text_size * LIVE_SCALE;
            const float line = frame.line_height * LIVE_SCALE;
            const Align align = frame.text_align < 0 ? Align::left : frame.text_align > 0 ? Align::right : Align::center;
            const float x = frame.text_align < 0 ? block.x : frame.text_align > 0 ? block.x + block.w : block.cx();
            for (size_t i = 0; i < frame.lines.size(); i++) {
                // Baselines: each line's cap height centred in its slot.
                const float baseline = block.y + line * (static_cast<float>(i) + 0.5f) + m_fonts.cap_height(size, frame.bold) * 0.5f;
                m_fonts.draw(frame.lines[i], x, baseline, size, frame.text_color.with_alpha(content), align, frame.bold, block.w);
            }
        }
    }

    // The game's bubble on the left edge.
    if (m_live_app < static_cast<int>(m_icons.size()))
        draw_bubble(m_icons[m_live_app], LIVE_X + 37.f, 150.f, 66.f, 0.f, 1.f);

    // The gate, which starts the game.
    if (m_mode != Mode::launching) {
        const Rect gate = live_rect(m_live.gate_rect);
        const float pulse = 0.5f + 0.5f * std::sin(m_time * 3.2f);
        m_gfx.rounded_rect(gate, 14.f, { 0, 0, 0, 0.5f }, 24.f);
        m_gfx.rounded_rect(Rect::centered(gate.cx(), gate.cy(), gate.w + 8.f, gate.h + 8.f), 18.f, ACCENT.with_alpha(0.25f + 0.25f * pulse), 22.f);
        if (m_live.gate) {
            m_gfx.image(m_live.gate, gate, 13.f, { 1, 1, 1, std::max(content, 0.f) });
        } else {
            m_gfx.rounded_rect(gate, 13.f, Color::hex(0x323836), Color::hex(0x1f2423));
            if (m_live_app < static_cast<int>(m_icons.size()) && m_icons[m_live_app])
                m_gfx.image(m_icons[m_live_app], Rect::centered(gate.cx(), gate.y + 76.f, 104.f, 104.f), 0);
        }
        m_gfx.rounded_outline(gate, 13.f, 3.5f, { 1, 1, 1, 0.62f + 0.3f * pulse });
        const Rect start = Rect::centered(gate.cx(), gate.y + gate.h - 30.f, 150.f, 40.f);
        m_gfx.rounded_rect(start, 20.f, { 0, 0, 0, 0.4f }, 12.f);
        m_gfx.rounded_rect(start, 20.f, Color::hex(0x2bb6ec), Color::hex(0x1590c8));
        m_gfx.rounded_rect(Rect::centered(start.cx(), start.y + 10.f, start.w - 16.f, 14.f), 7.f, { 1, 1, 1, 0.22f }, { 1, 1, 1, 0.f });
        m_fonts.draw("Start", start.cx(), start.y + 27.f, 20.f, WHITE, Align::center, true);
    }
    m_gfx.reset_transform();
}

void Frontend::draw_launch() {
    // The gate opens over the whole screen, then the game takes over.
    const float t = m_launch_t;
    const float grow = ease_in_out(t / 0.7f);
    const Rect gate = live_rect(m_live.gate_rect);
    const Rect full{ 0, 0, SCREEN_W, SCREEN_H };
    const Rect r = lerp(gate, full, grow);
    const float radius = lerp(13.f, 0.f, grow);
    if (m_live.gate)
        m_gfx.image(m_live.gate, r, radius);
    else if (m_live_app >= 0 && m_icons[m_live_app]) {
        m_gfx.rounded_rect(r, radius, Color::hex(0x323836), Color::hex(0x1f2423));
        m_gfx.image(m_icons[m_live_app], Rect::centered(r.cx(), r.cy(), 104.f * (1 + grow), 104.f * (1 + grow)), 0);
    }
    const float dark = clamp01((t - 0.55f) / 0.4f);
    m_gfx.rect(full, { 0, 0, 0, dark }, { 0, 0, 0, dark });
}

} // namespace

Result run(Host &host, const std::vector<AppInfo> &apps, const Options &options) {
    Frontend frontend(host, apps, options);
    return frontend.run();
}

} // namespace vfe
