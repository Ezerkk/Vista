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

// The install screen: what is installing on a glass card (its bubble, name,
// what is happening and a bar), what has finished in rows under it, questions
// as the home screen's dialogs, over the game's own blurred picture.

#include "fe_install.h"

#include "fe_assets.h"
#include "fe_gfx.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>

#include <sys/stat.h>

namespace vfe {

// ---------------------------------------------------------------------------
// The report

void InstallReport::begin(const std::string &kind, const std::string &title, const std::string &detail,
    const std::vector<std::string> &icons) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_state.item++;
    m_state.kind = kind;
    m_state.title = title;
    m_state.detail = detail;
    m_state.icons = icons;
    m_state.phase.clear();
    m_state.progress = -1.f;
    m_state.phase_serial++;
}

void InstallReport::phase(const std::string &text) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_state.phase = text;
    m_state.progress = -1.f;
    m_state.phase_serial++;
}

void InstallReport::progress(float fraction) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_state.progress = std::clamp(fraction, 0.f, 1.f);
}

void InstallReport::result(Outcome outcome, const std::string &name, const std::string &text) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_state.rows.push_back({ outcome, name, text });
}

void InstallReport::finish(const std::string &title, const std::string &text, bool success) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_state.finished = true;
    m_state.success = success;
    m_state.finish_title = title;
    m_state.finish_text = text;
}

bool InstallReport::ask(const std::string &prompt, const std::string &yes, const std::string &no) {
    std::unique_lock<std::mutex> lock(m_mutex);
    if (m_abandoned)
        return false;
    m_state.asking = true;
    m_state.question++;
    m_state.prompt = prompt;
    m_state.yes = yes;
    m_state.no = no;
    m_has_answer = false;
    m_answered.wait(lock, [this] { return m_has_answer || m_abandoned; });
    m_state.asking = false;
    return m_has_answer && m_answer;
}

InstallReport::State InstallReport::snapshot() {
    const std::lock_guard<std::mutex> lock(m_mutex);
    return m_state;
}

void InstallReport::answer(bool yes) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_state.asking || m_has_answer)
        return;
    m_answer = yes;
    m_has_answer = true;
    m_state.asking = false;
    m_answered.notify_all();
}

void InstallReport::abandon() {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_abandoned = true;
    m_state.asking = false;
    m_answered.notify_all();
}

// ---------------------------------------------------------------------------
// The screen

namespace {

constexpr float SCREEN_W = 1280.f;
constexpr float SCREEN_H = 720.f;

constexpr float HEADER_X = 50.f;
constexpr float HEADER_Y = 86.f;
constexpr float HINT_BAR_Y = 666.f;
constexpr float HINT_BAR_H = SCREEN_H - HINT_BAR_Y;

// The card, the bubble on its left and the text beside it.
constexpr Rect CARD{ 200.f, 176.f, 880.f, 244.f };
constexpr float BUBBLE = 148.f;
constexpr float BUBBLE_CX = CARD.x + 52.f + BUBBLE * 0.5f;
constexpr float BUBBLE_CY = CARD.y + CARD.h * 0.5f;
constexpr float TEXT_X = CARD.x + 52.f + BUBBLE + 44.f;
constexpr float TEXT_W = CARD.x + CARD.w - 52.f - TEXT_X;
constexpr float BAR_Y = CARD.y + 190.f;
constexpr float BAR_H = 8.f;

// Finished things, under the card.
constexpr float ROWS_Y = CARD.y + CARD.h + 30.f;
constexpr float ROW_H = 42.f;
constexpr int ROWS_SHOWN = 4;

const Color ACCENT = Color::hex(0x1aa2df);
const Color ACCENT_LIGHT = Color::hex(0x7fd6ff);
const Color GLASS_TOP{ 0.06f, 0.08f, 0.11f, 0.8f };
const Color GLASS_BOTTOM{ 0.03f, 0.04f, 0.06f, 0.86f };
const Color WHITE{ 1, 1, 1, 1 };
const Color SHADOW{ 0, 0, 0, 0.55f };
const Color GREEN = Color::hex(0x34b86a);
const Color AMBER = Color::hex(0xe8a33a);
const Color RED = Color::hex(0xe5483f);

float clamp01(float t) { return std::clamp(t, 0.f, 1.f); }
float ease_out(float t) {
    t = 1.f - clamp01(t);
    return 1.f - t * t * t;
}
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float approach(float value, float target, float rate, float dt) {
    return target + (value - target) * std::exp(-rate * dt);
}
bool inside(const Rect &r, float x, float y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

bool file_ready(const std::string &path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

// The folder two levels up from an icon: the app's own (sce_sys/icon0.png).
std::string app_dir_of(const std::string &icon) {
    const size_t a = icon.find_last_of('/');
    if (a == std::string::npos || a == 0)
        return {};
    const size_t b = icon.find_last_of('/', a - 1);
    return b == std::string::npos ? std::string() : icon.substr(0, b);
}

std::string upper(std::string text) {
    for (char &c : text)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

Color outcome_color(Outcome outcome) {
    switch (outcome) {
    case Outcome::installed: return GREEN;
    case Outcome::skipped: return AMBER;
    case Outcome::failed: return RED;
    case Outcome::info: break;
    }
    return { 1, 1, 1, 0.35f };
}

class InstallScreen {
public:
    InstallScreen(Host &host, const Options &options, InstallReport &report)
        : m_host(host)
        , m_options(options)
        , m_report(report) {}

    void run();

private:
    void update(float dt, const Input &input);
    void take_state();
    void load_pictures(float dt);
    void play(Sound sound) {
        if (m_host.sounds_enabled())
            m_mixer.play(sound);
    }

    void draw();
    void draw_background();
    void draw_status();
    void draw_header();
    void draw_card();
    void draw_working(float alpha);
    void draw_finished(float alpha);
    void draw_bar(float alpha);
    void draw_rows();
    void draw_question();
    void draw_hints(const std::vector<std::pair<char, std::string>> &hints, float alpha);
    void draw_button(char letter, float cx, float cy, float alpha);
    void draw_glass(const Rect &rect, float radius, float alpha);
    void draw_badge(Outcome outcome, float cx, float cy, float size, float alpha);
    void draw_orbit(float cx, float cy, float radius, float alpha);
    std::vector<std::string> wrap(const std::string &text, float size, float width, bool bold = false);
    Rect yes_pill() const { return m_yes_pill; }

    Host &m_host;
    const Options &m_options;
    InstallReport &m_report;
    Gfx m_gfx;
    Fonts m_fonts;
    std::unique_ptr<ImageLoader> m_loader;
    Mixer m_mixer;

    InstallReport::State m_state;
    float m_time = 0;
    float m_enter = 0; // the screen coming up
    float m_leave = -1; // and going (from 0 once OK is pressed)

    // The card's item and its pictures.
    int m_item = 0;
    float m_item_t = 1; // a new item's content fading in
    Texture m_icon;
    float m_icon_t = 0;
    bool m_icon_loading = false;
    int m_icon_tries = 0;
    float m_icon_wait = 0;
    std::string m_backdrop_dir;
    Texture m_backdrop, m_backdrop_old;
    float m_backdrop_mix = 1;

    // The bar follows the report smoothly; it only jumps back.
    float m_shown = 0;
    float m_bar_visible = 0;

    size_t m_rows_seen = 0;
    std::vector<float> m_row_t;

    int m_question = 0;
    float m_question_t = 0;
    std::string m_prompt, m_yes, m_no;
    Rect m_yes_pill, m_no_pill;

    float m_finish_t = 0;
    bool m_finished_seen = false;

    uint32_t m_held = 0;
    bool m_touch_was = false;
    float m_touch_x = 0, m_touch_y = 0;
};

void InstallScreen::run() {
    if (!m_gfx.init()) {
        m_report.abandon();
        return;
    }
    m_fonts.init(m_gfx, m_options.regular_fonts, m_options.bold_fonts);
    m_loader = std::make_unique<ImageLoader>();
    m_host.start_audio(m_mixer);
    play(Sound::open);
    double last = m_host.seconds();
    Input input;
    bool running = true;
    while (running) {
        if (!m_host.poll(input)) {
            m_report.abandon();
            break;
        }
        const double now = m_host.seconds();
        const float dt = static_cast<float>(std::clamp(now - last, 0.0, 0.1));
        last = now;
        update(dt, input);
        draw();
        m_host.present();
        running = !(m_leave >= 1.f);
    }
    m_host.stop_audio();
    m_loader.reset();
    m_gfx.destroy_texture(m_icon);
    m_gfx.destroy_texture(m_backdrop);
    m_gfx.destroy_texture(m_backdrop_old);
    m_fonts.shutdown();
    m_gfx.shutdown();
}

void InstallScreen::take_state() {
    m_state = m_report.snapshot();

    if (m_state.item != m_item) {
        m_item = m_state.item;
        m_item_t = 0;
        m_gfx.destroy_texture(m_icon);
        m_icon_t = 0;
        m_icon_loading = false;
        m_icon_tries = 0;
        m_icon_wait = 0;
        m_shown = 0;
        // Something without pictures lets the last one's backdrop go.
        if (m_state.icons.empty() && m_backdrop) {
            m_gfx.destroy_texture(m_backdrop_old);
            m_backdrop_old = m_backdrop;
            m_backdrop = {};
            m_backdrop_mix = 0;
            m_backdrop_dir.clear();
        }
    }

    while (m_rows_seen < m_state.rows.size()) {
        switch (m_state.rows[m_rows_seen].outcome) {
        case Outcome::installed: play(Sound::select); break;
        case Outcome::failed: play(Sound::edge); break;
        case Outcome::skipped: play(Sound::back); break;
        case Outcome::info: break;
        }
        m_rows_seen++;
        m_row_t.push_back(0.f);
    }

    if (m_state.asking && m_state.question != m_question) {
        m_question = m_state.question;
        m_prompt = m_state.prompt;
        m_yes = m_state.yes;
        m_no = m_state.no;
        play(Sound::notice);
    }

    if (m_state.finished && !m_finished_seen) {
        m_finished_seen = true;
        play(Sound::notice);
    }
}

void InstallScreen::load_pictures(float dt) {
    ImageLoader::Result result;
    while (m_loader->take(result)) {
        if (result.app != m_item)
            continue;
        if (result.kind == ImageLoader::Kind::picture) {
            m_icon_loading = false;
            if (result.image) {
                m_icon = m_gfx.create_texture(result.image.width, result.image.height, result.image.rgba.data(), true);
                m_icon_t = 0;
            } else {
                // Still being written, most likely: look again shortly.
                m_icon_wait = 0.6f;
            }
        } else if (result.kind == ImageLoader::Kind::backdrop && result.image) {
            m_gfx.destroy_texture(m_backdrop_old);
            m_backdrop_old = m_backdrop;
            m_backdrop = m_gfx.create_texture(result.image.width, result.image.height, result.image.rgba.data());
            m_backdrop_mix = 0;
        }
    }

    // The icon: the first of the item's places that has a file, looked for
    // again while the package unpacks.
    m_icon_wait -= dt;
    if (!m_icon && !m_icon_loading && m_icon_wait <= 0.f && !m_state.icons.empty() && m_icon_tries < 120) {
        m_icon_wait = 0.5f;
        for (const std::string &path : m_state.icons) {
            if (!file_ready(path))
                continue;
            m_icon_tries++;
            m_icon_loading = true;
            m_loader->request(m_item, ImageLoader::Kind::picture, path);
            const std::string dir = app_dir_of(path);
            if (!dir.empty() && dir != m_backdrop_dir) {
                m_backdrop_dir = dir;
                m_loader->request(m_item, ImageLoader::Kind::backdrop, dir);
            }
            break;
        }
    }
}

void InstallScreen::update(float dt, const Input &input) {
    m_time += dt;
    m_enter = std::min(1.f, m_enter + dt / 0.35f);
    if (m_leave >= 0.f)
        m_leave = std::min(1.f, m_leave + dt / 0.25f);

    take_state();
    load_pictures(dt);

    // Buttons and taps.
    const uint32_t pressed = input.held & ~m_held;
    m_held = input.held;
    bool tapped = false;
    if (input.touching) {
        m_touch_x = input.touch_x;
        m_touch_y = input.touch_y;
    } else if (m_touch_was) {
        tapped = true;
    }
    m_touch_was = input.touching;

    if (m_state.asking && m_question_t > 0.6f) {
        if ((pressed & BUTTON_A) || (tapped && inside(m_yes_pill, m_touch_x, m_touch_y))) {
            play(Sound::select);
            m_report.answer(true);
        } else if ((pressed & BUTTON_B) || (tapped && inside(m_no_pill, m_touch_x, m_touch_y))) {
            play(Sound::back);
            m_report.answer(false);
        }
    } else if (m_state.finished && !m_state.asking && m_finish_t > 0.5f && m_leave < 0.f
        && ((pressed & (BUTTON_A | BUTTON_B | BUTTON_PLUS)) || tapped)) {
        play(Sound::select);
        m_leave = 0.f;
    }

    // Animations.
    m_item_t = std::min(1.f, m_item_t + dt / 0.4f);
    if (m_icon)
        m_icon_t = std::min(1.f, m_icon_t + dt / 0.35f);
    m_backdrop_mix = std::min(1.f, m_backdrop_mix + dt / 0.6f);
    for (float &t : m_row_t)
        t = std::min(1.f, t + dt / 0.35f);
    m_question_t = m_state.asking ? std::min(1.f, m_question_t + dt / 0.22f) : std::max(0.f, m_question_t - dt / 0.18f);
    if (m_state.finished)
        m_finish_t = std::min(1.f, m_finish_t + dt / 0.5f);

    const bool has_progress = m_state.progress >= 0.f && !m_state.finished;
    if (has_progress) {
        if (m_state.progress < m_shown - 0.02f)
            m_shown = m_state.progress; // a new phase starts again
        else
            m_shown = approach(m_shown, m_state.progress, 7.f, dt);
    }
    m_bar_visible = approach(m_bar_visible, m_state.finished ? 0.f : 1.f, 10.f, dt);
}

// ---------------------------------------------------------------------------
// Drawing

void InstallScreen::draw() {
    int width = 0, height = 0;
    m_host.drawable_size(width, height);
    m_gfx.begin(width, height);
    draw_background();
    draw_status();
    draw_header();
    draw_card();
    draw_rows();
    if (m_finish_t > 0.f && !m_state.asking) {
        const float a = ease_out(m_finish_t) * (1.f - m_question_t);
        m_gfx.rect({ 0, HINT_BAR_Y, SCREEN_W, HINT_BAR_H }, { 0.03f, 0.04f, 0.06f, 0.62f * a }, { 0.02f, 0.02f, 0.03f, 0.78f * a });
        m_gfx.rect({ 0, HINT_BAR_Y, SCREEN_W, 1.f }, { 1, 1, 1, 0.14f * a }, { 1, 1, 1, 0.14f * a });
        draw_hints({ { 'A', "OK" } }, a);
    }
    if (m_question_t > 0.f)
        draw_question();
    // Coming up from black, and going back to it.
    const float dark = std::max(1.f - ease_out(m_enter), m_leave > 0.f ? m_leave : 0.f);
    if (dark > 0.f)
        m_gfx.rect({ 0, 0, SCREEN_W, SCREEN_H }, { 0, 0, 0, dark }, { 0, 0, 0, dark });
    m_gfx.end();
}

void InstallScreen::draw_background() {
    const Rect full{ 0, 0, SCREEN_W, SCREEN_H };
    m_gfx.rect(full, Color::hex(0x132a4a), Color::hex(0x050912));
    if (m_backdrop_old)
        m_gfx.image(m_backdrop_old, full, 0, { 1, 1, 1, 0.62f * (1.f - m_backdrop_mix) });
    if (m_backdrop)
        m_gfx.image(m_backdrop, full, 0, { 1, 1, 1, 0.62f * m_backdrop_mix });
    m_gfx.rect(full, { 0, 0, 0, 0.42f }, { 0, 0, 0, 0.8f });
    // Light from above.
    m_gfx.rounded_rect(Rect::centered(SCREEN_W * 0.5f, -140.f, 1500.f, 420.f), 210.f, { 1, 1, 1, 0.07f }, 160.f);
}

void InstallScreen::draw_status() {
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

void InstallScreen::draw_header() {
    const char *title = !m_state.finished ? "Installing"
        : m_state.success                 ? "Installed"
                                          : "Install";
    m_fonts.draw(title, HEADER_X, HEADER_Y + 2.f, 30.f, SHADOW, Align::left, true);
    m_fonts.draw(title, HEADER_X, HEADER_Y, 30.f, WHITE, Align::left, true);
    if (!m_options.install_dir.empty())
        m_fonts.draw(m_options.install_dir, HEADER_X, HEADER_Y + 30.f, 17.f, { 1, 1, 1, 0.5f });
}

void InstallScreen::draw_glass(const Rect &rect, float radius, float alpha) {
    m_gfx.rounded_rect(rect, radius, { 0, 0, 0, 0.45f * alpha }, 34.f);
    m_gfx.rounded_rect(rect, radius, GLASS_TOP.with_alpha(alpha), GLASS_BOTTOM.with_alpha(alpha));
    m_gfx.rounded_outline(rect, radius, 1.2f, { 1, 1, 1, 0.1f * alpha });
}

void InstallScreen::draw_card() {
    const float enter = ease_out(m_enter);
    m_gfx.set_transform({ lerp(0.96f, 1.f, enter), CARD.cx(), CARD.cy(), 0, 0, enter });
    draw_glass(CARD, 26.f, 1.f);
    const float finished = ease_out(m_finish_t);
    if (finished < 1.f)
        draw_working(1.f - finished);
    if (finished > 0.f)
        draw_finished(finished);
    m_gfx.reset_transform();
}

void InstallScreen::draw_orbit(float cx, float cy, float radius, float alpha) {
    // A light going round the bubble while it works, with a fading trail.
    constexpr int DOTS = 28;
    const float head = std::fmod(m_time / 1.7f, 1.f);
    for (int i = 0; i < DOTS; i++) {
        const float f = static_cast<float>(i) / DOTS;
        float behind = head - f;
        if (behind < 0.f)
            behind += 1.f;
        const float glow = std::pow(1.f - behind, 3.f);
        if (glow < 0.02f)
            continue;
        const float angle = f * 6.2831853f - 1.5707963f;
        const float x = cx + std::cos(angle) * radius, y = cy + std::sin(angle) * radius;
        const float size = lerp(2.5f, 5.5f, glow);
        m_gfx.rounded_rect(Rect::centered(x, y, size, size), size * 0.5f, ACCENT_LIGHT.with_alpha(glow * 0.9f * alpha));
    }
}

void InstallScreen::draw_working(float alpha) {
    const float a = alpha * ease_out(m_item_t);
    const float rise = (1.f - ease_out(m_item_t)) * 10.f;

    // The bubble: the game's icon once it can be read, glass until then.
    const float r = BUBBLE * 0.5f;
    const Rect body = Rect::centered(BUBBLE_CX, BUBBLE_CY, BUBBLE, BUBBLE);
    m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY + 8.f, BUBBLE * 0.9f, BUBBLE * 0.9f), r * 0.9f, { 0, 0, 0, 0.5f * alpha }, 20.f);
    m_gfx.rounded_rect(body, r, Color::hex(0x41536a, alpha), Color::hex(0x1f2834, alpha));
    if (m_icon_t < 1.f) {
        // A down arrow, falling gently.
        const float bob = std::sin(m_time * 2.6f) * 4.f;
        const float s = BUBBLE * 0.2f;
        const Color c{ 1, 1, 1, 0.85f * alpha * (1.f - m_icon_t) };
        const float top = BUBBLE_CY - s * 1.1f + bob, tip = BUBBLE_CY + s * 0.8f + bob;
        m_gfx.segment(BUBBLE_CX, top, BUBBLE_CX, tip, 5.f, c);
        m_gfx.segment(BUBBLE_CX - s * 0.8f, tip - s * 0.8f, BUBBLE_CX, tip, 5.f, c);
        m_gfx.segment(BUBBLE_CX + s * 0.8f, tip - s * 0.8f, BUBBLE_CX, tip, 5.f, c);
        m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY + s * 1.55f, s * 2.2f, 4.f), 2.f, c);
    }
    if (m_icon)
        m_gfx.image(m_icon, body, r, { 1, 1, 1, alpha * ease_out(m_icon_t) });
    m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY - BUBBLE * 0.25f, BUBBLE * 0.72f, BUBBLE * 0.34f), BUBBLE * 0.17f,
        { 1, 1, 1, 0.22f * alpha }, { 1, 1, 1, 0.f });
    m_gfx.rounded_outline(body, r, 2.f, { 1, 1, 1, 0.38f * alpha });
    if (!m_state.finished)
        draw_orbit(BUBBLE_CX, BUBBLE_CY, r + 13.f, alpha);

    // What it is, its name and its title ID.
    float y = CARD.y + 66.f + rise;
    if (!m_state.kind.empty())
        m_fonts.draw(upper(m_state.kind), TEXT_X, y, 15.f, ACCENT_LIGHT.with_alpha(0.95f * a), Align::left, true);
    y += 40.f;
    const std::string title = m_state.title.empty() ? std::string("Getting ready") : m_state.title;
    m_fonts.draw(title, TEXT_X, y + 2.f, 30.f, SHADOW.with_alpha(a), Align::left, true, TEXT_W);
    m_fonts.draw(title, TEXT_X, y, 30.f, WHITE.with_alpha(a), Align::left, true, TEXT_W);
    y += 32.f;
    if (!m_state.detail.empty())
        m_fonts.draw(m_state.detail, TEXT_X, y, 17.f, { 1, 1, 1, 0.55f * a }, Align::left, false, TEXT_W);

    draw_bar(alpha);
}

void InstallScreen::draw_bar(float alpha) {
    const float a = alpha * m_bar_visible;
    if (a <= 0.01f)
        return;
    // What is happening, and how far it has got.
    const float label_y = BAR_Y - 16.f;
    const bool known = m_state.progress >= 0.f;
    float pct_w = 0.f;
    if (known) {
        char pct[8];
        std::snprintf(pct, sizeof(pct), "%d%%", static_cast<int>(std::floor(m_shown * 100.f + 0.001f)));
        pct_w = m_fonts.draw(pct, TEXT_X + TEXT_W, label_y, 18.f, WHITE.with_alpha(a), Align::right, true);
    }
    if (!m_state.phase.empty())
        m_fonts.draw(m_state.phase, TEXT_X, label_y, 18.f, { 1, 1, 1, 0.85f * a }, Align::left, false, TEXT_W - pct_w - 20.f);

    const Rect track{ TEXT_X, BAR_Y, TEXT_W, BAR_H };
    m_gfx.rounded_rect(track, BAR_H * 0.5f, { 1, 1, 1, 0.1f * a });
    Rect fill = track;
    if (known) {
        fill.w = std::max(BAR_H, TEXT_W * m_shown);
    } else {
        // No figure yet: a short light sweeping back and forth.
        const float span = TEXT_W * 0.22f;
        const float s = 0.5f - 0.5f * std::cos(m_time * 2.4f);
        fill = { TEXT_X + (TEXT_W - span) * s, BAR_Y, span, BAR_H };
    }
    m_gfx.rounded_rect(Rect::centered(fill.cx(), fill.cy(), fill.w + 6.f, fill.h + 6.f), BAR_H, ACCENT.with_alpha(0.45f * a), 12.f);
    m_gfx.rounded_rect(fill, BAR_H * 0.5f, ACCENT_LIGHT.with_alpha(a), ACCENT.with_alpha(a));
    if (known && fill.w > 30.f) {
        // A sheen running along the filled part.
        const float sheen_w = 90.f;
        const float travel = fill.w + sheen_w;
        const float x = fill.x - sheen_w + std::fmod(m_time * 260.f, travel + 220.f);
        m_gfx.set_clip(&fill);
        m_gfx.rounded_rect({ x, fill.y, sheen_w, fill.h }, fill.h * 0.5f, { 1, 1, 1, 0.38f * a }, { 1, 1, 1, 0.08f * a }, 10.f);
        m_gfx.set_clip(nullptr);
    }
}

void InstallScreen::draw_finished(float alpha) {
    // The outcome where the bubble was, and the summary beside it.
    const Color color = m_state.success ? GREEN : (m_state.rows.empty() ? Color{ 0.45f, 0.52f, 0.62f, 1 } : AMBER);
    const float pop = lerp(0.7f, 1.f, ease_out(m_finish_t));
    const float d = BUBBLE * pop;
    m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY + 8.f, d * 0.9f, d * 0.9f), d * 0.45f, { 0, 0, 0, 0.45f * alpha }, 20.f);
    m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY, d + 16.f, d + 16.f), d * 0.5f + 8.f, color.with_alpha(0.3f * alpha), 26.f);
    const Rect body = Rect::centered(BUBBLE_CX, BUBBLE_CY, d, d);
    m_gfx.rounded_rect(body, d * 0.5f, Color{ color.r * 1.12f, color.g * 1.12f, color.b * 1.12f, alpha }, Color{ color.r * 0.72f, color.g * 0.72f, color.b * 0.72f, alpha });
    const Color mark = WHITE.with_alpha(alpha);
    const float s = d * 0.5f;
    if (m_state.success) {
        const float w = std::max(4.f, s * 0.15f);
        m_gfx.segment(BUBBLE_CX - s * 0.38f, BUBBLE_CY + s * 0.02f, BUBBLE_CX - s * 0.1f, BUBBLE_CY + s * 0.3f, w, mark);
        m_gfx.segment(BUBBLE_CX - s * 0.1f, BUBBLE_CY + s * 0.3f, BUBBLE_CX + s * 0.4f, BUBBLE_CY - s * 0.3f, w, mark);
    } else {
        m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY - s * 0.12f, s * 0.15f, s * 0.6f), s * 0.075f, mark);
        m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY + s * 0.36f, s * 0.17f, s * 0.17f), s * 0.085f, mark);
    }
    m_gfx.rounded_rect(Rect::centered(BUBBLE_CX, BUBBLE_CY - d * 0.25f, d * 0.72f, d * 0.34f), d * 0.17f, { 1, 1, 1, 0.24f * alpha }, { 1, 1, 1, 0.f });
    m_gfx.rounded_outline(body, d * 0.5f, 2.f, { 1, 1, 1, 0.4f * alpha });

    const float text_size = 20.f, line_h = 29.f;
    const std::vector<std::string> lines = wrap(m_state.finish_text, text_size, TEXT_W);
    const size_t shown = std::min<size_t>(lines.size(), 3);
    const float block = 38.f + shown * line_h;
    float y = BUBBLE_CY - block * 0.5f + 24.f;
    m_fonts.draw(m_state.finish_title, TEXT_X, y + 2.f, 30.f, SHADOW.with_alpha(alpha), Align::left, true, TEXT_W);
    m_fonts.draw(m_state.finish_title, TEXT_X, y, 30.f, WHITE.with_alpha(alpha), Align::left, true, TEXT_W);
    y += 40.f;
    for (size_t i = 0; i < shown; i++) {
        m_fonts.draw(lines[i], TEXT_X, y, text_size, { 1, 1, 1, 0.78f * alpha }, Align::left, false, TEXT_W);
        y += line_h;
    }
}

void InstallScreen::draw_badge(Outcome outcome, float cx, float cy, float size, float alpha) {
    const Color color = outcome_color(outcome);
    if (outcome == Outcome::info) {
        m_gfx.rounded_rect(Rect::centered(cx, cy, 8.f, 8.f), 4.f, color.with_alpha(alpha));
        return;
    }
    m_gfx.rounded_rect(Rect::centered(cx, cy, size, size), size * 0.5f, color.with_alpha(alpha),
        Color{ color.r * 0.78f, color.g * 0.78f, color.b * 0.78f, alpha });
    const Color mark = WHITE.with_alpha(alpha);
    const float s = size, w = std::max(2.2f, s * 0.12f);
    if (outcome == Outcome::installed) {
        m_gfx.segment(cx - s * 0.22f, cy + s * 0.01f, cx - s * 0.06f, cy + s * 0.17f, w, mark);
        m_gfx.segment(cx - s * 0.06f, cy + s * 0.17f, cx + s * 0.24f, cy - s * 0.17f, w, mark);
    } else if (outcome == Outcome::skipped) {
        m_gfx.segment(cx - s * 0.2f, cy, cx + s * 0.2f, cy, w, mark);
    } else {
        m_gfx.segment(cx - s * 0.17f, cy - s * 0.17f, cx + s * 0.17f, cy + s * 0.17f, w, mark);
        m_gfx.segment(cx + s * 0.17f, cy - s * 0.17f, cx - s * 0.17f, cy + s * 0.17f, w, mark);
    }
}

void InstallScreen::draw_rows() {
    // The newest few, the newest at the bottom; older ones move up and out.
    const size_t count = m_state.rows.size();
    const size_t first = count > ROWS_SHOWN ? count - ROWS_SHOWN : 0;
    const float enter = ease_out(m_enter);
    for (size_t i = first; i < count; i++) {
        const InstallReport::Row &row = m_state.rows[i];
        const float t = i < m_row_t.size() ? ease_out(m_row_t[i]) : 1.f;
        const int slot = static_cast<int>(i - first);
        // The newest row slides in from below; the rest slide up a step.
        const bool newest = i + 1 == count;
        const float y = ROWS_Y + slot * ROW_H + (newest ? (1.f - t) * 16.f : 0.f);
        const float age = static_cast<float>(count - 1 - i);
        const float a = t * enter * (1.f - 0.16f * age);
        const float cx = CARD.x + 40.f;
        draw_badge(row.outcome, cx, y + ROW_H * 0.5f, 24.f, a);
        float x = cx + 28.f;
        const float base = y + ROW_H * 0.5f + m_fonts.cap_height(18.f, true) * 0.5f;
        const float right = CARD.x + CARD.w - 28.f;
        if (!row.name.empty())
            x += m_fonts.draw(row.name, x, base, 18.f, WHITE.with_alpha(a), Align::left, true, std::min(420.f, right - x)) + 14.f;
        if (!row.text.empty() && x < right - 40.f)
            m_fonts.draw(row.text, x, base, 17.f, { 1, 1, 1, 0.62f * a }, Align::left, false, right - x);
    }
}

void InstallScreen::draw_button(char letter, float cx, float cy, float alpha) {
    m_gfx.rounded_rect(Rect::centered(cx, cy, 27.f, 27.f), 13.5f, { 1, 1, 1, 0.95f * alpha });
    m_fonts.draw_centered(static_cast<char32_t>(letter), cx, cy, 16.f, Color::hex(0x15181d, alpha), true);
}

void InstallScreen::draw_hints(const std::vector<std::pair<char, std::string>> &hints, float alpha) {
    const float cy = HINT_BAR_Y + HINT_BAR_H * 0.5f;
    const float label_size = 19.f;
    const float baseline = cy + m_fonts.cap_height(label_size) * 0.5f;
    float x = SCREEN_W - 44.f;
    for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
        const float label_w = m_fonts.measure(it->second, label_size);
        m_fonts.draw(it->second, x, baseline, label_size, { 1, 1, 1, 0.9f * alpha }, Align::right);
        x -= label_w + 10.f;
        const float bx = x - 13.f;
        draw_button(it->first, bx, cy, alpha);
        x = bx - 13.f - 30.f;
    }
}

void InstallScreen::draw_question() {
    // The home screen's dialog: a glass card over the dimmed screen, the
    // question, and its two answers on their buttons.
    const float t = ease_out(m_question_t);
    m_gfx.rect({ 0, 0, SCREEN_W, SCREEN_H }, { 0, 0, 0, 0.5f * t }, { 0, 0, 0, 0.5f * t });
    const float w = 760.f;
    const float text_size = 21.f, line_h = 31.f;
    const std::vector<std::string> lines = wrap(m_prompt, text_size, w - 100.f);
    const float h = 58.f + lines.size() * line_h + 30.f + 50.f + 36.f;
    const Rect card = Rect::centered(SCREEN_W * 0.5f, SCREEN_H * 0.5f - 10.f, w, h);
    m_gfx.set_transform({ lerp(0.94f, 1.f, t), card.cx(), card.cy(), 0, 0, t });
    m_gfx.rounded_rect(card, 22.f, { 0, 0, 0, 0.55f }, 36.f);
    m_gfx.rounded_rect(card, 22.f, Color::hex(0x1d2532, 0.98f), Color::hex(0x10141b, 0.98f));
    m_gfx.rounded_outline(card, 22.f, 1.2f, { 1, 1, 1, 0.1f });
    float y = card.y + 58.f;
    for (const std::string &line : lines) {
        m_fonts.draw(line, card.cx(), y + m_fonts.cap_height(text_size) * 0.5f, text_size, WHITE, Align::center);
        y += line_h;
    }

    // Yes on A (lit), no on B (glass), side by side.
    const float label = 19.f, pill_h = 50.f, gap = 22.f;
    const float yes_w = m_fonts.measure(m_yes, label, true) + 92.f;
    const float no_w = m_fonts.measure(m_no, label) + 92.f;
    const float total = yes_w + gap + no_w;
    const float pill_y = card.y + card.h - 36.f - pill_h;
    m_yes_pill = { card.cx() - total * 0.5f, pill_y, yes_w, pill_h };
    m_no_pill = { m_yes_pill.x + yes_w + gap, pill_y, no_w, pill_h };
    const float glow = 0.5f + 0.5f * std::sin(m_time * 3.2f);
    m_gfx.rounded_rect(Rect::centered(m_yes_pill.cx(), m_yes_pill.cy(), yes_w + 12.f, pill_h + 12.f), pill_h * 0.5f + 6.f,
        ACCENT.with_alpha(0.3f + 0.25f * glow), 24.f);
    m_gfx.rounded_rect(m_yes_pill, pill_h * 0.5f, Color::hex(0x2bb6ec), Color::hex(0x1590c8));
    m_gfx.rounded_rect(Rect::centered(m_yes_pill.cx(), m_yes_pill.y + 12.f, yes_w - 22.f, 16.f), 8.f, { 1, 1, 1, 0.22f }, { 1, 1, 1, 0.f });
    m_gfx.rounded_outline(m_yes_pill, pill_h * 0.5f, 2.f, { 1, 1, 1, 0.7f + 0.3f * glow });
    m_gfx.rounded_rect(m_no_pill, pill_h * 0.5f, { 1, 1, 1, 0.1f }, { 1, 1, 1, 0.05f });
    m_gfx.rounded_outline(m_no_pill, pill_h * 0.5f, 1.2f, { 1, 1, 1, 0.16f });
    const float base = pill_y + pill_h * 0.5f + m_fonts.cap_height(label) * 0.5f;
    draw_button('A', m_yes_pill.x + 33.f, m_yes_pill.cy(), 1.f);
    m_fonts.draw(m_yes, m_yes_pill.x + 58.f, base, label, WHITE, Align::left, true);
    draw_button('B', m_no_pill.x + 33.f, m_no_pill.cy(), 0.9f);
    m_fonts.draw(m_no, m_no_pill.x + 58.f, base, label, { 1, 1, 1, 0.9f }, Align::left);
    m_gfx.reset_transform();
}

std::vector<std::string> InstallScreen::wrap(const std::string &text, float size, float width, bool bold) {
    std::vector<std::string> lines;
    std::string line, word;
    const auto flush_word = [&] {
        if (word.empty())
            return;
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && m_fonts.measure(candidate, size, bold) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (const char c : text) {
        if (c == ' ' || c == '\n') {
            flush_word();
            if (c == '\n' && !line.empty()) {
                lines.push_back(line);
                line.clear();
            }
        } else {
            word += c;
        }
    }
    flush_word();
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

} // namespace

void show_install(Host &host, const Options &options, InstallReport &report) {
    InstallScreen screen(host, options, report);
    screen.run();
}

} // namespace vfe
