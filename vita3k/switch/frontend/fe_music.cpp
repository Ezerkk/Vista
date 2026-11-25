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

#include "fe_music.h"

#include <algorithm>
#include <cmath>

namespace vfe {

namespace {

constexpr int TABLE = 4096;
constexpr float CHORD_SECONDS = 10.f;
constexpr float FADE_SECONDS = 3.5f;

// Open voicings in a warm middle register (Hz): D add9, Bm9, G maj7, A sus2.
constexpr float CHORDS[4][4] = {
    { 146.83f, 220.00f, 329.63f, 369.99f },
    { 123.47f, 185.00f, 277.18f, 293.66f },
    { 98.00f, 146.83f, 246.94f, 369.99f },
    { 110.00f, 164.81f, 246.94f, 329.63f },
};

} // namespace

AmbientMusic::AmbientMusic(int rate, uint32_t seed)
    : m_rate(rate)
    , m_rng(seed ? seed : 1u) {
    m_table.resize(TABLE + 1);
    for (int i = 0; i <= TABLE; i++)
        m_table[i] = std::sin(2.f * 3.14159265f * i / TABLE);
    set_chord(0, 0);
    m_newer = 0;
    m_fade = 1.f;
}

float AmbientMusic::random01() {
    m_rng ^= m_rng << 13;
    m_rng ^= m_rng >> 17;
    m_rng ^= m_rng << 5;
    return (m_rng & 0xffffff) / static_cast<float>(0x1000000);
}

float AmbientMusic::sine(float phase) const {
    const float at = phase * TABLE;
    const int i = static_cast<int>(at);
    const float f = at - i;
    return m_table[i] + (m_table[i + 1] - m_table[i]) * f;
}

// A chord's eight oscillators: each note twice, a little apart in pitch
// (a slow shimmer between them) and in the stereo field.
void AmbientMusic::set_chord(int slot, int chord) {
    for (int n = 0; n < 4; n++)
        for (int k = 0; k < 2; k++) {
            Osc &o = m_pad[slot][n * 2 + k];
            const float detune = k == 0 ? 0.9982f : 1.0018f;
            o.step = CHORDS[chord][n] * detune / m_rate;
            o.phase = random01();
            o.pan = k == 0 ? 0.36f : 0.64f;
            o.level = n == 0 ? 0.030f : 0.022f; // the root a little fuller
        }
}

void AmbientMusic::start_bell(float frequency, float level) {
    for (Bell &b : m_bells) {
        if (b.live)
            continue;
        b = {};
        b.live = true;
        b.carrier_step = frequency / m_rate;
        b.modulator_step = frequency * 2.f / m_rate;
        b.amp = 0.f;
        b.attack = level;
        b.decay = std::exp(-1.f / (1.8f * m_rate));
        b.index = 0.9f;
        b.index_decay = std::exp(-1.f / (0.5f * m_rate));
        b.pan = 0.3f + 0.4f * random01();
        return;
    }
}

void AmbientMusic::render(float *mix, int frames, float gain) {
    const float dt = 1.f / m_rate;
    const float attack_step = 1.f / (0.006f * m_rate);
    for (int i = 0; i < frames; i++) {
        // The chords: the next one fades in over a few seconds.
        m_chord_time += dt;
        if (m_chord_time >= CHORD_SECONDS) {
            m_chord_time = 0.f;
            m_chord = (m_chord + 1) % 4;
            m_newer ^= 1;
            set_chord(m_newer, m_chord);
            m_fade = 0.f;
        }
        if (m_fade < 1.f)
            m_fade = std::min(1.f, m_fade + dt / FADE_SECONDS);
        const float newer_gain = std::sin(m_fade * 1.5707963f), older_gain = std::cos(m_fade * 1.5707963f);
        m_breath += dt / 14.f;
        if (m_breath >= 1.f)
            m_breath -= 1.f;
        const float breath = 0.86f + 0.14f * sine(m_breath);

        float left = 0.f, right = 0.f;
        for (int slot = 0; slot < 2; slot++) {
            const float slot_gain = (slot == m_newer ? newer_gain : older_gain) * breath;
            if (slot_gain <= 0.0005f)
                continue;
            for (Osc &o : m_pad[slot]) {
                // A soft second harmonic for warmth.
                float h = o.phase * 2.f;
                h -= static_cast<int>(h);
                const float s = (sine(o.phase) + 0.12f * sine(h)) * o.level * slot_gain;
                left += s * (1.f - o.pan);
                right += s * o.pan;
                o.phase += o.step;
                if (o.phase >= 1.f)
                    o.phase -= 1.f;
            }
        }

        // Now and then a bell from the chord, an octave or two up.
        m_next_bell -= dt;
        if (m_next_bell <= 0.f) {
            m_next_bell = 2.4f + 3.4f * random01();
            const int note = 1 + static_cast<int>(random01() * 3.f) % 3;
            const float frequency = CHORDS[m_chord][note] * (random01() < 0.6f ? 2.f : 4.f);
            start_bell(std::min(frequency, 1500.f), 0.040f * (0.7f + 0.3f * random01()));
            if (random01() < 0.35f) {
                m_echo_at = 0.22f;
                m_echo_frequency = CHORDS[m_chord][1 + (note % 3)] * 2.f;
            }
        }
        if (m_echo_at >= 0.f) {
            m_echo_at -= dt;
            if (m_echo_at < 0.f)
                start_bell(m_echo_frequency, 0.024f);
        }
        for (Bell &b : m_bells) {
            if (!b.live)
                continue;
            if (b.attack > 0.f) {
                // A 6 ms rise to its level (held in `attack`), then the long fade.
                b.amp = std::min(b.attack, b.amp + b.attack * attack_step);
                if (b.amp >= b.attack)
                    b.attack = 0.f;
            } else {
                b.amp *= b.decay;
            }
            b.index *= b.index_decay;
            float mod_phase = b.carrier + b.index * sine(b.modulator) * 0.159f;
            mod_phase -= std::floor(mod_phase);
            const float s = sine(mod_phase) * b.amp;
            left += s * (1.f - b.pan);
            right += s * b.pan;
            b.carrier += b.carrier_step;
            if (b.carrier >= 1.f)
                b.carrier -= 1.f;
            b.modulator += b.modulator_step;
            if (b.modulator >= 1.f)
                b.modulator -= 1.f;
            if (b.attack == 0.f && b.amp < 0.0002f)
                b.live = false;
        }
        mix[i * 2] += left * gain;
        mix[i * 2 + 1] += right * gain;
    }
}

} // namespace vfe
