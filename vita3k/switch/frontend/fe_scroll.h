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

// A list a finger scrolls the way a phone's does: it follows the finger, with
// some give past its ends; a flick keeps it gliding and slowing down; past an
// end it springs back. Header-only, so the in-game menu shares it.

#include <algorithm>
#include <cmath>

namespace vfe {

class Fling {
public:
    // A finger came down on the list. True when that caught the list while it
    // was moving (that touch is not a tap).
    bool press(float finger, double now) {
        const bool caught = m_active && std::fabs(m_velocity) > 90.f;
        m_active = false;
        m_velocity = 0.f;
        m_count = 0;
        m_held = true;
        sample(finger, now);
        return caught;
    }

    // The finger moved by `delta` (screen units; the list moves the other way).
    void drag(float &pos, float max, float finger, float delta, double now) {
        sample(finger, now);
        float next = pos - delta;
        const float over = overshoot(pos, max);
        if (next < 0.f || next > max) {
            // Past an end the list moves at half the finger's speed, less the further it is.
            const float give = 0.5f / (1.f + over / 70.f);
            next = pos - delta * give;
            next = std::clamp(next, -MAX_OVER, max + MAX_OVER);
        }
        pos = next;
    }

    // The finger lifted: the list glides on at the speed it was moving.
    void release() {
        m_held = false;
        m_velocity = 0.f;
        if (m_count >= 2) {
            // The finger's speed over its last ~90 ms (a finger that stopped
            // before lifting leaves the list where it is).
            const int newest = (m_head + SAMPLES - 1) % SAMPLES;
            int oldest = newest;
            for (int i = 1; i < m_count; i++) {
                const int k = (newest - i + SAMPLES) % SAMPLES;
                if (m_time[newest] - m_time[k] > 0.09)
                    break;
                oldest = k;
            }
            const double span = m_time[newest] - m_time[oldest];
            if (span > 0.008)
                m_velocity = -static_cast<float>((m_finger[newest] - m_finger[oldest]) / span);
        }
        m_velocity = std::clamp(m_velocity, -MAX_SPEED, MAX_SPEED);
        if (std::fabs(m_velocity) < 60.f)
            m_velocity = 0.f;
        m_active = true;
    }

    // Each frame while no finger holds it. True while it moves the list.
    bool step(float &pos, float max, float dt) {
        if (m_held || !m_active)
            return false;
        max = std::max(0.f, max);
        dt = std::min(dt, 0.05f);
        constexpr int STEPS = 4;
        const float h = dt / STEPS;
        for (int i = 0; i < STEPS; i++) {
            if (pos < 0.f || pos > max) {
                // A critically damped spring back to the end it passed.
                const bool low = pos < 0.f;
                const float edge = low ? 0.f : max;
                const float accel = -SPRING * (pos - edge) - DAMPING * m_velocity;
                m_velocity += accel * h;
                pos += m_velocity * h;
                // Crossing back in: it settles on the end.
                if (low ? pos >= 0.f : pos <= max) {
                    pos = edge;
                    m_velocity = 0.f;
                }
            } else {
                pos += m_velocity * h;
                m_velocity *= std::exp(-FRICTION * h);
            }
        }
        pos = std::clamp(pos, -MAX_OVER, max + MAX_OVER);
        if (overshoot(pos, max) < 0.5f && std::fabs(m_velocity) < 20.f)
            pos = std::clamp(pos, 0.f, max);
        if (std::fabs(m_velocity) < 8.f && pos >= 0.f && pos <= max) {
            m_velocity = 0.f;
            m_active = false;
        }
        return true;
    }

    // Buttons took over: the glide stops (a list past an end still springs back).
    void stop() { m_velocity = 0.f; }

    bool held() const { return m_held; }
    // Held, gliding or springing back: the list is the finger's, not the focus's.
    bool busy() const { return m_held || m_active; }
    float velocity() const { return m_velocity; }

private:
    static constexpr int SAMPLES = 8;
    static constexpr float MAX_SPEED = 6000.f; // px/s
    static constexpr float MAX_OVER = 150.f; // px past an end
    static constexpr float FRICTION = 2.6f; // the glide slows by e every 1/2.6 s
    static constexpr float SPRING = 190.f;
    static constexpr float DAMPING = 27.6f; // 2 * sqrt(SPRING): no wobble

    static float overshoot(float pos, float max) {
        return pos < 0.f ? -pos : (pos > max ? pos - max : 0.f);
    }
    void sample(float finger, double now) {
        m_finger[m_head] = finger;
        m_time[m_head] = now;
        m_head = (m_head + 1) % SAMPLES;
        m_count = std::min(m_count + 1, SAMPLES);
    }

    float m_velocity = 0.f;
    bool m_active = false, m_held = false;
    float m_finger[SAMPLES] = {};
    double m_time[SAMPLES] = {};
    int m_head = 0, m_count = 0;
};

} // namespace vfe
