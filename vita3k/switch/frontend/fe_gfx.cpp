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

#include "fe_gfx.h"

#include <glad/glad.h>

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstdio>

namespace vfe {

namespace {

constexpr float LOGICAL_W = 1280.f;
constexpr float LOGICAL_H = 720.f;

// mode 0: a solid shape, 1: an RGBA texture, 2: an alpha texture (glyphs)
constexpr float MODE_SOLID = 0.f;
constexpr float MODE_TEXTURE = 1.f;
constexpr float MODE_ALPHA = 2.f;

const char *const VERTEX_SHADER = R"(#version 330 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;
layout(location = 3) in vec4 a_shape;
layout(location = 4) in vec4 a_params;
uniform vec2 u_screen;
out vec2 v_uv;
out vec4 v_color;
out vec4 v_shape;
out vec4 v_params;
void main() {
    vec2 ndc = a_pos / u_screen * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    v_uv = a_uv;
    v_color = a_color;
    v_shape = a_shape;
    v_params = a_params;
}
)";

// The shape is a rounded box (lx, ly from its centre, hx, hy its half size).
// A radius below zero turns the mask off; `soft` is the width of its edge in
// logical pixels (at least one physical pixel); `ring` keeps only a band
// that thick inside the edge.
const char *const FRAGMENT_SHADER = R"(#version 330 core
in vec2 v_uv;
in vec4 v_color;
in vec4 v_shape;
in vec4 v_params;
uniform sampler2D u_texture;
uniform sampler2D u_font;
uniform float u_pixel;
out vec4 o_color;
float rounded_box(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}
void main() {
    vec4 color = v_color;
    float mode = v_params.z;
    if (mode > 1.5)
        color *= texture(u_font, v_uv).r;
    else if (mode > 0.5)
        color *= texture(u_texture, v_uv);
    float radius = v_params.x;
    if (radius >= 0.0) {
        float soft = max(v_params.y, u_pixel);
        float d = rounded_box(v_shape.xy, v_shape.zw, radius);
        float mask = 1.0 - smoothstep(-soft * 0.5, soft * 0.5, d);
        if (v_params.w > 0.0)
            mask *= smoothstep(-soft * 0.5, soft * 0.5, d + v_params.w);
        color *= mask;
    }
    o_color = color;
}
)";

uint32_t compile(GLenum type, const char *source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::fprintf(stderr, "frontend: shader: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

Color premultiply(Color c) {
    return { c.r * c.a, c.g * c.a, c.b * c.a, c.a };
}

} // namespace

bool load_gl(void *(*get_proc)(const char *name)) {
    return gladLoadGLLoader(reinterpret_cast<GLADloadproc>(get_proc)) != 0;
}

bool Gfx::init() {
    const GLuint vs = compile(GL_VERTEX_SHADER, VERTEX_SHADER);
    const GLuint fs = compile(GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
    if (!vs || !fs)
        return false;
    m_program = glCreateProgram();
    glAttachShader(m_program, vs);
    glAttachShader(m_program, fs);
    glLinkProgram(m_program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(m_program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetProgramInfoLog(m_program, sizeof(log), nullptr, log);
        std::fprintf(stderr, "frontend: link: %s\n", log);
        return false;
    }
    m_u_screen = glGetUniformLocation(m_program, "u_screen");
    m_u_texture = glGetUniformLocation(m_program, "u_texture");

    glGenVertexArrays(1, &m_vao);
    glGenBuffers(1, &m_vbo);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    const GLsizei stride = sizeof(Vertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(offsetof(Vertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(offsetof(Vertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(offsetof(Vertex, r)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(offsetof(Vertex, lx)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(offsetof(Vertex, radius)));
    glBindVertexArray(0);

    const uint8_t white[4] = { 255, 255, 255, 255 };
    m_white = create_texture(1, 1, white).id;
    m_vertices.reserve(6 * 512);
    return true;
}

void Gfx::shutdown() {
    if (m_white)
        glDeleteTextures(1, &m_white);
    if (m_vbo)
        glDeleteBuffers(1, &m_vbo);
    if (m_vao)
        glDeleteVertexArrays(1, &m_vao);
    if (m_program)
        glDeleteProgram(m_program);
    m_white = m_vbo = m_vao = m_program = 0;
}

void Gfx::begin(int drawable_width, int drawable_height) {
    m_width = drawable_width;
    m_height = drawable_height;
    m_scale = std::min(drawable_width / LOGICAL_W, drawable_height / LOGICAL_H);
    glViewport(0, 0, drawable_width, drawable_height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(m_program);
    glUniform2f(m_u_screen, LOGICAL_W, LOGICAL_H);
    glUniform1i(m_u_texture, 0);
    glUniform1i(glGetUniformLocation(m_program, "u_font"), 1);
    glUniform1f(glGetUniformLocation(m_program, "u_pixel"), 1.f / m_scale);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(m_vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    m_bound = 0;
    m_font_bound = 0;
}

void Gfx::end() {
    flush();
    glBindVertexArray(0);
    glUseProgram(0);
}

Texture Gfx::create_texture(int width, int height, const uint8_t *rgba, bool mipmaps, bool premultiplied) {
    std::vector<uint8_t> pixels;
    if (!premultiplied) {
        pixels.resize(static_cast<size_t>(width) * height * 4);
        for (size_t i = 0; i < pixels.size(); i += 4) {
            const uint32_t a = rgba[i + 3];
            pixels[i + 0] = static_cast<uint8_t>((rgba[i + 0] * a + 127) / 255);
            pixels[i + 1] = static_cast<uint8_t>((rgba[i + 1] * a + 127) / 255);
            pixels[i + 2] = static_cast<uint8_t>((rgba[i + 2] * a + 127) / 255);
            pixels[i + 3] = static_cast<uint8_t>(a);
        }
        rgba = pixels.data();
    }
    flush();
    Texture texture;
    texture.width = width;
    texture.height = height;
    glGenTextures(1, &texture.id);
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (mipmaps)
        glGenerateMipmap(GL_TEXTURE_2D);
    m_bound = texture.id;
    return texture;
}

Texture Gfx::create_alpha_texture(int width, int height) {
    flush();
    Texture texture;
    texture.width = width;
    texture.height = height;
    texture.alpha_only = true;
    std::vector<uint8_t> zero(static_cast<size_t>(width) * height, 0);
    glGenTextures(1, &texture.id);
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, zero.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    m_bound = texture.id;
    return texture;
}

void Gfx::update_alpha_texture(const Texture &texture, int x, int y, int width, int height, const uint8_t *pixels) {
    flush();
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RED, GL_UNSIGNED_BYTE, pixels);
    m_bound = texture.id;
}

void Gfx::destroy_texture(Texture &texture) {
    if (!texture.id)
        return;
    flush();
    glDeleteTextures(1, &texture.id);
    if (m_bound == texture.id)
        m_bound = 0;
    if (m_font_bound == texture.id)
        m_font_bound = 0;
    texture = {};
}

void Gfx::push_quad(const Rect &in, const Rect &uv, Color top, Color bottom, float radius, float soft, float mode, float ring, uint32_t texture,
    bool across) {
    // Only a picture needs its texture bound: solid shapes read none, and glyphs read
    // the font's atlas on its own unit (glyph()), so neither ends a draw call.
    if (mode == MODE_TEXTURE && texture != m_bound) {
        flush();
        glBindTexture(GL_TEXTURE_2D, texture);
        m_bound = texture;
    }
    const Transform &xf = m_transform;
    if (xf.alpha <= 0.f)
        return;
    const float s = xf.scale;
    const Rect r{ (in.x - xf.ox) * s + xf.ox + xf.tx, (in.y - xf.oy) * s + xf.oy + xf.ty, in.w * s, in.h * s };
    radius = radius >= 0.f ? radius * s : radius;
    soft *= s;
    ring *= s;
    // The quad grows by the soft edge so a shadow is not cut off; the shape
    // keeps its own size.
    const float grow = soft > 1.5f ? soft : 0.f;
    const Rect q{ r.x - grow, r.y - grow, r.w + grow * 2, r.h + grow * 2 };
    const float hx = r.w * 0.5f, hy = r.h * 0.5f;
    const float cx = r.cx(), cy = r.cy();
    const Color t = premultiply(top.with_alpha(xf.alpha)), b = premultiply(bottom.with_alpha(xf.alpha));
    // Texture coordinates follow the quad's growth (only solid shapes grow).
    const auto vertex = [&](float x, float y, float u, float v, const Color &c) {
        m_vertices.push_back({ x, y, u, v, c.r, c.g, c.b, c.a, x - cx, y - cy, hx, hy, radius, soft, mode, ring });
    };
    const float u0 = uv.x, v0 = uv.y, u1 = uv.x + uv.w, v1 = uv.y + uv.h;
    // The gradient runs over the shape, so the grown margin takes the end colours.
    // Across: the first colour on the left, the second on the right.
    const Color &tl = t, &tr = across ? b : t, &bl = across ? t : b, &br = b;
    vertex(q.x, q.y, u0, v0, tl);
    vertex(q.x + q.w, q.y, u1, v0, tr);
    vertex(q.x, q.y + q.h, u0, v1, bl);
    vertex(q.x + q.w, q.y, u1, v0, tr);
    vertex(q.x + q.w, q.y + q.h, u1, v1, br);
    vertex(q.x, q.y + q.h, u0, v1, bl);
}

void Gfx::flush() {
    if (m_vertices.empty())
        return;
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_vertices.size() * sizeof(Vertex)), m_vertices.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_vertices.size()));
    m_draws++;
    m_quads += static_cast<uint32_t>(m_vertices.size() / 6);
    m_vertices.clear();
}

void Gfx::rounded_rect(const Rect &rect, float radius, Color top, Color bottom, float softness) {
    push_quad(rect, { 0, 0, 1, 1 }, top, bottom, std::max(radius, 0.f), softness, MODE_SOLID, 0.f, m_white);
}

void Gfx::rounded_rect_across(const Rect &rect, float radius, Color left, Color right) {
    push_quad(rect, { 0, 0, 1, 1 }, left, right, std::max(radius, 0.f), 1.f, MODE_SOLID, 0.f, m_white, true);
}

void Gfx::rounded_outline(const Rect &rect, float radius, float width, Color color) {
    push_quad(rect, { 0, 0, 1, 1 }, color, color, std::max(radius, 0.f), 1.f, MODE_SOLID, width, m_white);
}

void Gfx::image(const Texture &texture, const Rect &dest, float radius, Color tint, const Rect *source) {
    if (!texture)
        return;
    Rect uv{ 0, 0, 1, 1 };
    if (source)
        uv = { source->x / texture.width, source->y / texture.height, source->w / texture.width, source->h / texture.height };
    push_quad(dest, uv, tint, tint, radius > 0.f ? radius : -1.f, 1.f, MODE_TEXTURE, 0.f, texture.id);
}

void Gfx::image_across(const Texture &texture, const Rect &dest, Color left, Color right, const Rect *source) {
    if (!texture)
        return;
    Rect uv{ 0, 0, 1, 1 };
    if (source)
        uv = { source->x / texture.width, source->y / texture.height, source->w / texture.width, source->h / texture.height };
    push_quad(dest, uv, left, right, -1.f, 1.f, MODE_TEXTURE, 0.f, texture.id, true);
}

void Gfx::segment(float x0, float y0, float x1, float y1, float width, Color color) {
    const Transform &xf = m_transform;
    if (xf.alpha <= 0.f)
        return;
    const float s = xf.scale;
    const auto map = [&](float &x, float &y) {
        x = (x - xf.ox) * s + xf.ox + xf.tx;
        y = (y - xf.oy) * s + xf.oy + xf.ty;
    };
    map(x0, y0);
    map(x1, y1);
    width *= s;
    const float dx = x1 - x0, dy = y1 - y0;
    const float length = std::max(std::sqrt(dx * dx + dy * dy), 0.001f);
    const float tx = dx / length, ty = dy / length; // along
    const float nx = -ty, ny = tx; // across
    // A capsule in the segment's own frame; the quad leaves a pixel for its edge.
    const float hx = length * 0.5f + width * 0.5f, hy = width * 0.5f;
    const float pad = 1.5f / m_scale;
    const float ex = hx + pad, ey = hy + pad;
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    const Color c = premultiply(color.with_alpha(xf.alpha));
    const auto vertex = [&](float a, float b) {
        m_vertices.push_back({ cx + tx * a + nx * b, cy + ty * a + ny * b, 0.f, 0.f, c.r, c.g, c.b, c.a, a, b, hx, hy, hy, 1.f, MODE_SOLID, 0.f });
    };
    vertex(-ex, -ey);
    vertex(ex, -ey);
    vertex(-ex, ey);
    vertex(ex, -ey);
    vertex(ex, ey);
    vertex(-ex, ey);
}

void Gfx::glyph(const Texture &atlas, const Rect &dest, const Rect &source, Color color) {
    if (atlas.id != m_font_bound) {
        flush();
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, atlas.id);
        glActiveTexture(GL_TEXTURE0);
        m_font_bound = atlas.id;
    }
    const Rect uv{ source.x / atlas.width, source.y / atlas.height, source.w / atlas.width, source.h / atlas.height };
    push_quad(dest, uv, color, color, -1.f, 1.f, MODE_ALPHA, 0.f, atlas.id);
}

void Gfx::set_clip(const Rect *clip) {
    flush();
    if (!clip) {
        glDisable(GL_SCISSOR_TEST);
        return;
    }
    const float ox = (m_width - LOGICAL_W * m_scale) * 0.5f;
    const float oy = (m_height - LOGICAL_H * m_scale) * 0.5f;
    const int x = static_cast<int>(ox + clip->x * m_scale);
    const int w = static_cast<int>(clip->w * m_scale);
    const int h = static_cast<int>(clip->h * m_scale);
    const int y = static_cast<int>(m_height - (oy + (clip->y + clip->h) * m_scale));
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, std::max(w, 0), std::max(h, 0));
}

} // namespace vfe
