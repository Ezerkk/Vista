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

#include "fe_assets.h"
#include "fe_look.h"

// Static, so this copy does not clash with the texture replacement's.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include <stb_image.h>

#include <pugixml.hpp>

#include <algorithm>
#include <map>

namespace vfe {

Image load_image(const std::string &path) {
    Image image;
    int channels = 0;
    stbi_uc *pixels = stbi_load(path.c_str(), &image.width, &image.height, &channels, 4);
    if (!pixels) {
        image.width = image.height = 0;
        return image;
    }
    image.rgba.assign(pixels, pixels + static_cast<size_t>(image.width) * image.height * 4);
    stbi_image_free(pixels);
    return image;
}

const char *image_error() {
    const char *reason = stbi_failure_reason();
    return reason ? reason : "unknown";
}

Image blurred(const Image &source, int width, int passes) {
    if (!source)
        return {};
    Image out;
    out.width = std::max(1, std::min(width, source.width));
    out.height = std::max(1, source.height * out.width / source.width);
    out.rgba.resize(static_cast<size_t>(out.width) * out.height * 4);
    // Box downscale: each output pixel averages the source pixels it covers.
    for (int y = 0; y < out.height; y++) {
        const int sy0 = y * source.height / out.height, sy1 = std::max(sy0 + 1, (y + 1) * source.height / out.height);
        for (int x = 0; x < out.width; x++) {
            const int sx0 = x * source.width / out.width, sx1 = std::max(sx0 + 1, (x + 1) * source.width / out.width);
            uint32_t sum[4] = {};
            for (int sy = sy0; sy < sy1; sy++)
                for (int sx = sx0; sx < sx1; sx++)
                    for (int c = 0; c < 4; c++)
                        sum[c] += source.rgba[(static_cast<size_t>(sy) * source.width + sx) * 4 + c];
            const uint32_t n = static_cast<uint32_t>((sy1 - sy0) * (sx1 - sx0));
            for (int c = 0; c < 4; c++)
                out.rgba[(static_cast<size_t>(y) * out.width + x) * 4 + c] = static_cast<uint8_t>(sum[c] / n);
        }
    }
    // Box blur passes (three approach a Gaussian), edges clamped.
    std::vector<uint8_t> tmp(out.rgba.size());
    const int r = 2;
    for (int pass = 0; pass < passes; pass++) {
        for (int y = 0; y < out.height; y++)
            for (int x = 0; x < out.width; x++)
                for (int c = 0; c < 4; c++) {
                    uint32_t sum = 0;
                    for (int k = -r; k <= r; k++) {
                        const int sx = std::clamp(x + k, 0, out.width - 1);
                        sum += out.rgba[(static_cast<size_t>(y) * out.width + sx) * 4 + c];
                    }
                    tmp[(static_cast<size_t>(y) * out.width + x) * 4 + c] = static_cast<uint8_t>(sum / (2 * r + 1));
                }
        for (int y = 0; y < out.height; y++)
            for (int x = 0; x < out.width; x++)
                for (int c = 0; c < 4; c++) {
                    uint32_t sum = 0;
                    for (int k = -r; k <= r; k++) {
                        const int sy = std::clamp(y + k, 0, out.height - 1);
                        sum += tmp[(static_cast<size_t>(sy) * out.width + x) * 4 + c];
                    }
                    out.rgba[(static_cast<size_t>(y) * out.width + x) * 4 + c] = static_cast<uint8_t>(sum / (2 * r + 1));
                }
    }
    return out;
}

// ---------------------------------------------------------------------------
// LiveArea templates. The layouts are the Vita's, as Vita3K's LiveArea view
// has them: positions measured from the bottom right of the 960x544 screen.

namespace {

struct FrameLayout {
    float right, bottom, width, height;
};

struct StyleLayout {
    float gate_right, gate_bottom;
    std::map<std::string, FrameLayout> frames;
};

const std::map<std::string, StyleLayout> &styles() {
    // clang-format off
    static const std::map<std::string, StyleLayout> layouts = {
        { "a1", { 620, 361, {
            { "frame1", { 900, 414, 260, 260 } },
            { "frame2", { 320, 414, 260, 260 } },
            { "frame3", { 900, 154, 840, 150 } } } } },
        { "a2", { 620, 395, {
            { "frame1", { 900, 404, 260, 400 } },
            { "frame2", { 320, 404, 260, 400 } },
            { "frame3", { 640, 204, 320, 200 } } } } },
        { "a3", { 620, 395, {
            { "frame1", { 900, 414, 260, 200 } },
            { "frame2", { 320, 414, 260, 200 } },
            { "frame3", { 900, 214, 260, 210 } },
            { "frame4", { 640, 214, 320, 210 } },
            { "frame5", { 320, 214, 260, 210 } } } } },
        { "a4", { 620, 395, {
            { "frame1", { 900, 414, 260, 200 } },
            { "frame2", { 320, 414, 260, 200 } },
            { "frame3", { 900, 214, 840, 70 } },
            { "frame4", { 900, 144, 840, 70 } },
            { "frame5", { 900, 74, 840, 70 } } } } },
        { "a5", { 380, 395, {
            { "frame1", { 900, 412, 480, 68 } },
            { "frame2", { 900, 344, 480, 68 } },
            { "frame3", { 900, 276, 480, 68 } },
            { "frame4", { 900, 208, 480, 68 } },
            { "frame5", { 900, 140, 480, 68 } },
            { "frame6", { 900, 72, 480, 68 } },
            { "frame7", { 420, 214, 360, 210 } } } } },
        { "psmobile", { 380, 345, {
            { "frame1", { 866, 414, 446, 154 } },
            { "frame2", { 866, 249.5f, 446, 109 } },
            { "frame3", { 866, 119, 196, 58 } },
            { "frame4", { 866, 34, 772, 30 } } } } },
    };
    // clang-format on
    return layouts;
}

std::string trimmed(const char *text) {
    std::string out;
    for (const char *p = text; *p; p++)
        if (*p != '\n' && *p != '\r' && *p != ' ' && *p != '\t')
            out += *p;
    return out;
}

// The default-language entry of a list of localised children (or the only one).
std::string pick_localised(const pugi::xml_node &parent, const char *child_name) {
    std::string any;
    for (const pugi::xml_node &child : parent.children(child_name)) {
        const std::string value = trimmed(child.text().as_string());
        if (value.empty())
            continue;
        if (child.child("lang").empty() || std::string(child.attribute("default").as_string()) == "on")
            return value;
        if (any.empty())
            any = value;
    }
    return any;
}

Color parse_color(const char *text) {
    std::string hex = text;
    if (!hex.empty() && hex[0] == '#')
        hex.erase(0, 1);
    if (hex.size() != 6)
        return { 1, 1, 1, 1 };
    return Color::hex(static_cast<uint32_t>(std::strtoul(hex.c_str(), nullptr, 16)));
}

// A background or image: its own size (fitted into the frame), centred, then
// moved by x (right) and y (up), or snapped to an edge by align/valign; it
// stays inside the frame.
void place_item(LiveAreaItem &out, const pugi::xml_node &node, const std::string &contents, const Rect &frame) {
    if (!node)
        return;
    const std::string name = trimmed(node.text().as_string());
    if (name.empty())
        return;
    out.picture = load_image(contents + name);
    if (!out.picture)
        return;
    float w = static_cast<float>(out.picture.width), h = static_cast<float>(out.picture.height);
    if (w > frame.w || h > frame.h) {
        const float fit = std::min(frame.w / w, frame.h / h);
        w *= fit;
        h *= fit;
    }
    const float x_offset = node.attribute("x").as_float(0.f), y_offset = node.attribute("y").as_float(0.f);
    const std::string align = node.attribute("align").as_string(), valign = node.attribute("valign").as_string();
    float x = frame.x + (frame.w - w) * 0.5f, y = frame.y + (frame.h - h) * 0.5f;
    if (align == "left" && x_offset >= 0)
        x = frame.x + x_offset;
    else if (align == "right" && x_offset <= 0)
        x = frame.x + frame.w - w + x_offset;
    else
        x += x_offset;
    if (valign == "top" && y_offset <= 0)
        y = frame.y - y_offset;
    else if (valign == "bottom" && y_offset >= 0)
        y = frame.y + frame.h - h - y_offset;
    else
        y -= y_offset;
    x = std::clamp(x, frame.x, frame.x + frame.w - w);
    y = std::clamp(y, frame.y, frame.y + frame.h - h);
    out.rect = { x, y, w, h };
}

} // namespace

LiveArea load_livearea(const std::string &app_dir) {
    LiveArea area;
    const std::string contents = app_dir + "/sce_sys/livearea/contents/";
    pugi::xml_document doc;
    if (!doc.load_file((contents + "template.xml").c_str()))
        return area;
    const pugi::xml_node root = doc.child("livearea");
    std::string style = root.attribute("style").as_string("a1");
    if (!styles().contains(style))
        style = "a1";
    const StyleLayout &layout = styles().at(style);

    const std::string background = pick_localised(root.child("livearea-background"), "image");
    if (!background.empty())
        area.background = load_image(contents + background);
    const std::string gate = pick_localised(root.child("gate"), "startup-image");
    if (!gate.empty())
        area.gate = load_image(contents + gate);
    area.gate_rect = { 960.f - layout.gate_right, 544.f - layout.gate_bottom, 280.f, 158.f };

    for (const pugi::xml_node &node : root.children("frame")) {
        const std::string id = node.attribute("id").as_string();
        const auto placed = layout.frames.find(id);
        if (placed == layout.frames.end())
            continue;
        const pugi::xml_node item = node.child("liveitem");
        if (!item)
            continue;
        LiveAreaFrame frame;
        const FrameLayout &f = placed->second;
        frame.rect = { 960.f - f.right, 544.f - f.bottom, f.width, f.height };
        place_item(frame.background, item.child("background"), contents, frame.rect);
        place_item(frame.image, item.child("image"), contents, frame.rect);

        const pugi::xml_node text = item.child("text");
        if (const pugi::xml_node str = text.child("str")) {
            std::string all = str.text().as_string();
            size_t start = 0;
            while (start <= all.size()) {
                const size_t end = all.find('\n', start);
                std::string line = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                frame.lines.push_back(line);
                if (end == std::string::npos)
                    break;
                start = end + 1;
            }
            while (!frame.lines.empty() && frame.lines.back().empty())
                frame.lines.pop_back();
            if (str.attribute("color"))
                frame.text_color = parse_color(str.attribute("color").as_string());
            if (str.attribute("size").as_float(0.f) > 0.f)
                frame.text_size = str.attribute("size").as_float();
            frame.bold = std::string(str.attribute("bold").as_string()) == "on";
            frame.line_height = frame.text_size * 1.15f + text.attribute("line-space").as_float(0.f);
            // Text sits on the background (or the image, if it says so), else on the frame.
            const std::string origin = text.attribute("origin").as_string();
            Rect on = frame.rect;
            if (origin == "image" && frame.image.picture)
                on = frame.image.rect;
            else if (origin != "frame" && frame.background.picture)
                on = frame.background.rect;
            std::string align = text.attribute("align").as_string();
            if (align.empty())
                align = text.attribute("text-align").as_string();
            if (align.empty())
                align = text.attribute("line-align").as_string();
            frame.text_align = align == "left" ? -1 : align == "right" ? 1 : 0;
            const float block_h = frame.line_height * static_cast<float>(frame.lines.size());
            frame.text_rect = { on.x + text.attribute("x").as_float(0.f), on.cy() - block_h * 0.5f - text.attribute("y").as_float(0.f),
                on.w, block_h };
        }
        if (frame.background.picture || frame.image.picture || !frame.lines.empty())
            area.frames.push_back(std::move(frame));
    }
    area.loaded = true;
    return area;
}

// ---------------------------------------------------------------------------

ImageLoader::ImageLoader()
    : m_thread([this] { run(); }) {}

ImageLoader::~ImageLoader() {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
        m_requests.clear();
    }
    m_cv.notify_all();
    m_thread.join();
}

void ImageLoader::request(int app, Kind kind, const std::string &app_dir) {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        // Only the newest backdrop matters while the focus is moving.
        if (kind == Kind::backdrop || kind == Kind::wallpaper)
            std::erase_if(m_requests, [kind](const Request &r) { return r.kind == kind; });
        if (kind == Kind::picture)
            std::erase_if(m_requests, [app](const Request &r) { return r.kind == Kind::picture && r.app == app; });
        // Warming waits behind everything the screen asks for.
        const auto first_warm = std::find_if(m_requests.begin(), m_requests.end(), [](const Request &r) { return r.kind == Kind::warm; });
        if (kind == Kind::warm)
            m_requests.push_back({ app, kind, app_dir });
        else
            m_requests.insert(first_warm, { app, kind, app_dir });
    }
    m_cv.notify_one();
}

bool ImageLoader::take(Result &out) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_results.empty())
        return false;
    out = std::move(m_results.front());
    m_results.pop_front();
    return true;
}

void ImageLoader::run() {
    while (true) {
        Request request;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this] { return m_stop || !m_requests.empty(); });
            if (m_stop)
                return;
            request = std::move(m_requests.front());
            m_requests.pop_front();
        }
        if (request.kind == Kind::warm) {
            Theme theme;
            theme.wallpaper = request.app_dir;
            if (!wallpaper_cached(theme, m_cache_dir)) {
                Image full, blur;
                make_theme_wallpaper(theme, m_cache_dir, full, blur);
            }
            continue;
        }
        Result result;
        result.app = request.app;
        result.kind = request.kind;
        if (request.kind == Kind::picture) {
            result.image = load_image(request.app_dir);
        } else if (request.kind == Kind::wallpaper) {
            Theme theme;
            theme.wallpaper = request.app_dir;
            make_theme_wallpaper(theme, m_cache_dir, result.image, result.extra);
        } else if (request.kind == Kind::backdrop) {
            Image picture = load_image(request.app_dir + "/sce_sys/pic0.png");
            if (!picture)
                picture = load_image(request.app_dir + "/sce_sys/icon0.png");
            result.image = blurred(picture, 112, 4);
        } else {
            result.livearea = load_livearea(request.app_dir);
        }
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stop)
            return;
        m_results.push_back(std::move(result));
    }
}

} // namespace vfe
