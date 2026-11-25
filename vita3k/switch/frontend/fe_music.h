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

// The home screen's music, made as it plays: soft pad chords that change
// slowly, and now and then a quiet bell from the chord. No beat and no tune to
// follow, so it stays in the background. Original, so nothing to license.

#include <cstdint>
#include <vector>

namespace vfe {

class AmbientMusic {
public:
    explicit AmbientMusic(int rate = 48000, uint32_t seed = 0x5eed1234u);
    // Adds `frames` stereo frames to `mix` (interleaved), at `gain`.
    void render(float *mix, int frames, float gain);

private:
    struct Osc {
        float phase = 0.f, step = 0.f, pan = 0.5f, level = 0.f;
    };
    struct Bell {
        float carrier = 0.f, modulator = 0.f, carrier_step = 0.f, modulator_step = 0.f;
        float amp = 0.f, decay = 0.f, index = 0.f, index_decay = 0.f, attack = 0.f, pan = 0.5f;
        bool live = false;
    };
    float sine(float phase) const;
    void set_chord(int slot, int chord);
    void start_bell(float frequency, float level);
    float random01();

    int m_rate;
    uint32_t m_rng;
    std::vector<float> m_table;
    // Two chords: the one playing and the one fading in.
    Osc m_pad[2][8];
    int m_chord = 0;
    float m_chord_time = 0.f; // seconds into the current chord
    float m_fade = 1.f; // 0..1: the newer slot's share
    int m_newer = 0;
    float m_breath = 0.f; // a very slow swell
    Bell m_bells[6];
    float m_next_bell = 2.5f;
    float m_echo_at = -1.f; // a second, quieter note after some bells
    float m_echo_frequency = 0.f;
};

} // namespace vfe
