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

// The Store's music, made as it plays: a relaxed shop tune at 96 beats a
// minute. Electric piano chords in a light bossa rhythm over a soft bass, a
// shaker and rim clicks, and a vibraphone tune that comes for eight bars and
// goes for eight, a new one each time. Original, so nothing to license.
class StoreMusic {
public:
    explicit StoreMusic(int rate = 48000, uint32_t seed = 0x5709e5u);
    // Adds `frames` stereo frames to `mix` (interleaved), at `gain`.
    void render(float *mix, int frames, float gain);

private:
    // A struck note: electric piano (FM, its brightness fading) or vibraphone
    // (a sine with a quick high partial and the motor's tremolo).
    struct Note {
        float phase = 0.f, step = 0.f, mod_phase = 0.f, mod_step = 0.f;
        float amp = 0.f, peak = 0.f, decay = 0.f, release = 0.f, index = 0.f, index_decay = 0.f;
        int held = 0; // samples until it is let go
        float pan = 0.5f;
        bool live = false, vibes = false, rising = true;
    };
    struct Melody {
        int bar = 0, step = 0, length = 0; // within the four-bar loop, in sixteenths
        float frequency = 0.f;
    };
    float sine(float phase) const;
    float random01();
    float noise();
    void strike(float frequency, float level, int length, float pan, bool vibes);
    void on_step(int step);
    void make_melody();

    int m_rate;
    uint32_t m_rng;
    std::vector<float> m_table;
    int m_step_samples;
    long long m_sample = 0, m_next_step = 0;
    int m_step = 0; // sixteenth within the bar
    int m_bar = 0;
    Note m_notes[24];
    // The bass: one voice.
    float m_bass_phase = 0.f, m_bass_step = 0.f, m_bass_amp = 0.f, m_bass_target = 0.f;
    int m_bass_held = 0;
    // The drums: a soft kick, the rim and the shaker.
    float m_kick_phase = 0.f, m_kick_freq = 0.f, m_kick_amp = 0.f;
    float m_rim_amp = 0.f, m_rim_phase = 0.f, m_shaker_amp = 0.f, m_shaker_peak = 0.f;
    float m_lp1 = 0.f, m_lp2 = 0.f, m_lp3 = 0.f;
    float m_tremolo = 0.f;
    // The vibraphone's echo, from one side to the other.
    std::vector<float> m_echo_l, m_echo_r;
    size_t m_echo_at = 0;
    std::vector<Melody> m_melody, m_melody_end; // the tune, and its last bar the second time
};

} // namespace vfe
