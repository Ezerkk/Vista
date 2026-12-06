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
    phase -= std::floor(phase);
    if (phase >= 1.f || phase < 0.f)
        phase = 0.f;
    const float at = phase * TABLE;
    const int i = static_cast<int>(at) & (TABLE - 1);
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

// ---- The Store's music -------------------------------------------------

namespace {

constexpr float STORE_BPM = 96.f;
constexpr float SWING = 0.16f; // the off sixteenths come this much of one late
// A lounge loop in D, a bar each: G maj9, F#m9, Em9, A13 (IV, iii, ii, V).
// The electric piano's voicings (Hz), and the bass's root and fifth.
constexpr float STORE_CHORDS[4][4] = {
    { 246.94f, 293.66f, 369.99f, 440.00f }, // B D F# A over G
    { 220.00f, 277.18f, 329.63f, 415.30f }, // A C# E G# over F#
    { 196.00f, 246.94f, 293.66f, 369.99f }, // G B D F# over E
    { 196.00f, 277.18f, 369.99f, 493.88f }, // G C# F# B over A
};
constexpr float STORE_ROOTS[4] = { 98.00f, 92.50f, 82.41f, 110.00f };
constexpr float STORE_FIFTHS[4] = { 146.83f, 138.59f, 123.47f, 164.81f };
// The tune's notes: D major's pentatonic from D4 to A5, and those that sit on
// each chord (for the strong beats).
constexpr float PENTATONIC[9] = { 293.66f, 329.63f, 369.99f, 440.00f, 493.88f, 587.33f, 659.26f, 739.99f, 880.00f };
constexpr int CHORD_TONES[4][4] = { { 2, 3, 4, 5 }, { 1, 2, 3, 7 }, { 1, 2, 4, 5 }, { 1, 3, 4, 7 } };
// The tune's rhythms, a bar each (sixteenths; -1 ends).
constexpr int RHYTHMS[6][5] = { { 0, 3, 6, 10, -1 }, { 2, 6, 8, 12, -1 }, { 0, 6, 10, 14, -1 }, { 4, 7, 10, -1, -1 }, { 0, 2, 4, 8, -1 },
    { 0, 8, 11, -1, -1 } };

} // namespace

StoreMusic::StoreMusic(int rate, uint32_t seed)
    : m_rate(rate)
    , m_rng(seed ? seed : 1u) {
    m_table.resize(TABLE + 1);
    for (int i = 0; i <= TABLE; i++)
        m_table[i] = std::sin(2.f * 3.14159265f * i / TABLE);
    m_step_samples = static_cast<int>(rate * 60.f / STORE_BPM / 4.f);
    m_echo_l.assign(static_cast<size_t>(m_step_samples) * 3, 0.f);
    m_echo_r.assign(static_cast<size_t>(m_step_samples) * 3, 0.f);
    make_melody();
}

float StoreMusic::random01() {
    m_rng ^= m_rng << 13;
    m_rng ^= m_rng >> 17;
    m_rng ^= m_rng << 5;
    return (m_rng & 0xffffff) / static_cast<float>(0x1000000);
}

float StoreMusic::noise() {
    return random01() * 2.f - 1.f;
}

float StoreMusic::sine(float phase) const {
    phase -= std::floor(phase);
    if (phase >= 1.f || phase < 0.f)
        phase = 0.f;
    const float at = phase * TABLE;
    const int i = static_cast<int>(at) & (TABLE - 1);
    const float f = at - i;
    return m_table[i] + (m_table[i + 1] - m_table[i]) * f;
}

// A new tune for the next eight bars: a walk through the pentatonic that lands
// on the chord on the strong beats, played twice, ending differently the second
// time.
void StoreMusic::make_melody() {
    m_melody.clear();
    m_melody_end.clear();
    int at = CHORD_TONES[0][static_cast<int>(random01() * 4.f) % 4];
    const auto walk = [&](int bar, int step) {
        if (step == 0 || step == 8) {
            // The chord tone nearest where the tune is, now and then one further.
            int best = CHORD_TONES[bar][0];
            for (int tone : CHORD_TONES[bar])
                if (std::abs(tone - at) < std::abs(best - at) || (std::abs(tone - at) == std::abs(best - at) && random01() < 0.5f))
                    best = tone;
            at = best;
        } else {
            const float r = random01();
            at += r < 0.35f ? -1 : r < 0.7f ? 1 : r < 0.85f ? -2 : 2;
        }
        at = std::clamp(at, 0, 8);
        return at;
    };
    const auto bar_of = [&](std::vector<Melody> &out, int bar, const int *rhythm, bool closing) {
        int count = 0;
        while (count < 5 && rhythm[count] >= 0)
            count++;
        for (int i = 0; i < count; i++) {
            const int step = rhythm[i];
            const int next = i + 1 < count ? rhythm[i + 1] : 16;
            const int length = closing && i == count - 1 ? 14 : std::min(6, next - step);
            out.push_back({ bar, step, length, PENTATONIC[walk(bar, step)] });
        }
    };
    for (int bar = 0; bar < 3; bar++)
        bar_of(m_melody, bar, RHYTHMS[static_cast<int>(random01() * 5.f) % 5], false);
    // The fourth bar: fewer notes, the last one held; the second time it comes
    // home to D or A.
    static constexpr int CLOSING[3] = { 0, 6, -1 };
    bar_of(m_melody, 3, CLOSING, true);
    m_melody_end.push_back({ 3, 0, 6, PENTATONIC[4] });
    m_melody_end.push_back({ 3, 6, 14, PENTATONIC[random01() < 0.5f ? 5 : 3] });
}

void StoreMusic::strike(float frequency, float level, int length, float pan, bool vibes) {
    Note *slot = nullptr;
    for (Note &n : m_notes)
        if (!n.live) {
            slot = &n;
            break;
        }
    if (!slot) {
        // All ringing: the quietest makes way.
        slot = &m_notes[0];
        for (Note &n : m_notes)
            if (n.amp < slot->amp)
                slot = &n;
    }
    Note &n = *slot;
    n = {};
    n.live = true;
    n.vibes = vibes;
    n.step = frequency / m_rate;
    n.mod_step = frequency * (vibes ? 4.f : 1.f) / m_rate;
    n.peak = level;
    n.held = length;
    n.pan = pan;
    if (vibes) {
        n.index = 0.32f; // the bar's bright partial, gone in a moment
        n.index_decay = std::exp(-1.f / (0.07f * m_rate));
        n.decay = std::exp(-1.f / (1.3f * m_rate));
        n.release = std::exp(-1.f / (0.45f * m_rate));
    } else {
        n.index = 0.5f + 0.55f * level / 0.06f; // harder, brighter
        n.index_decay = std::exp(-1.f / (0.22f * m_rate));
        n.decay = std::exp(-1.f / (1.6f * m_rate));
        n.release = std::exp(-1.f / (0.1f * m_rate));
    }
}

// Each sixteenth: what the band plays on it.
void StoreMusic::on_step(int step) {
    const int chord = m_bar % 4;
    const bool intro = m_bar < 4; // the piano alone, then the shaker joins
    const int length = m_step_samples;
    // The electric piano: a light bossa comp, and a pickup into the loop's top.
    struct Comp {
        int step, length;
        float velocity;
    };
    static constexpr Comp COMP[4] = { { 0, 6, 1.f }, { 6, 3, 0.62f }, { 10, 5, 0.8f }, { 14, 2, 0.5f } };
    for (const Comp &c : COMP) {
        if (c.step != step || (c.step == 14 && chord != 3))
            continue;
        for (int n = 0; n < 4; n++)
            strike(STORE_CHORDS[chord][n], 0.06f * c.velocity * (n == 3 ? 0.8f : 1.f), c.length * length - length / 4, 0.38f + 0.08f * n,
                false);
    }
    if (!intro || m_bar >= 2) {
        static constexpr float SHAKE[4] = { 0.55f, 0.26f, 0.42f, 0.3f };
        m_shaker_peak = SHAKE[step % 4] * (0.9f + 0.2f * random01());
        m_shaker_amp = m_shaker_peak;
    }
    if (!intro) {
        // The bass: root, fifth, root, and the next chord's root ahead of it.
        struct Bass {
            int step, length;
            bool fifth, next;
        };
        static constexpr Bass BASS[4] = { { 0, 5, false, false }, { 6, 2, true, false }, { 8, 5, false, false }, { 14, 2, false, true } };
        for (const Bass &b : BASS) {
            if (b.step != step)
                continue;
            const float f = b.next ? STORE_ROOTS[(chord + 1) % 4] : b.fifth ? STORE_FIFTHS[chord] : STORE_ROOTS[chord];
            m_bass_step = f / m_rate;
            m_bass_held = b.length * length - length / 5;
            m_bass_target = b.fifth || b.next ? 0.75f : 1.f;
        }
        if (step == 0 || step == 10) {
            m_kick_freq = 105.f;
            m_kick_amp = step == 0 ? 1.f : 0.7f;
        }
        if (step == 4 || step == 12) {
            m_rim_amp = 1.f;
            m_rim_phase = 0.f;
        }
        // The tune: eight bars on, eight bars off, a new one each time it comes.
        const int bar = m_bar - 4;
        const int section = bar / 8, in_section = bar % 8;
        if (in_section == 0 && step == 0 && section % 2 == 0 && section > 0)
            make_melody();
        if (section % 2 == 0) {
            const bool second = in_section >= 4;
            for (const Melody &m : m_melody)
                if (m.bar == in_section % 4 && m.step == step && !(second && m.bar == 3))
                    strike(m.frequency, 0.09f, m.length * length, 0.5f + 0.2f * (random01() - 0.5f), true);
            if (second && in_section == 7)
                for (const Melody &m : m_melody_end)
                    if (m.step == step)
                        strike(m.frequency, 0.09f, m.length * length, 0.5f, true);
        } else if (in_section % 4 == 1 && step == 10) {
            // Between tunes, a two-note answer now and then.
            const int tone = CHORD_TONES[chord][static_cast<int>(random01() * 4.f) % 4];
            strike(PENTATONIC[tone], 0.055f, 3 * length, 0.62f, true);
            strike(PENTATONIC[std::min(8, tone + 2)], 0.045f, 5 * length, 0.62f, true);
        }
    }
}

void StoreMusic::render(float *mix, int frames, float gain) {
    const float attack_step = 1.f / (0.003f * m_rate);
    const float bass_attack = 1.f / (0.005f * m_rate), bass_release = std::exp(-1.f / (0.04f * m_rate));
    const float bass_sag = std::exp(-1.f / (1.2f * m_rate));
    const float kick_drop = std::exp(-1.f / (0.04f * m_rate)), kick_decay = std::exp(-1.f / (0.13f * m_rate));
    const float rim_decay = std::exp(-1.f / (0.018f * m_rate)), shaker_decay = std::exp(-1.f / (0.035f * m_rate));
    const float lp_rim_hi = 1.f - std::exp(-2.f * 3.14159265f * 4000.f / m_rate), lp_rim_lo = 1.f - std::exp(-2.f * 3.14159265f * 900.f / m_rate);
    const float lp_shaker = 1.f - std::exp(-2.f * 3.14159265f * 5000.f / m_rate);
    const float rim_step = 1850.f / m_rate, tremolo_step = 3.8f / m_rate;
    for (int i = 0; i < frames; i++) {
        if (m_sample >= m_next_step) {
            on_step(m_step);
            m_step++;
            if (m_step == 16) {
                m_step = 0;
                m_bar++;
            }
            // Swung: the off sixteenths a little late.
            const long long base = (static_cast<long long>(m_bar) * 16 + m_step) * m_step_samples;
            m_next_step = base + ((m_step & 1) ? static_cast<long long>(SWING * m_step_samples) : 0);
        }
        m_sample++;
        m_tremolo += tremolo_step;
        if (m_tremolo >= 1.f)
            m_tremolo -= 1.f;
        const float sway = sine(m_tremolo) * 0.14f; // the piano's stereo tremolo
        float motor = m_tremolo * 1.45f; // the vibraphone's
        motor -= static_cast<int>(motor);
        const float vibes_tremolo = 1.f - 0.2f * (0.5f + 0.5f * sine(motor));

        float left = 0.f, right = 0.f, send_l = 0.f, send_r = 0.f;
        for (Note &n : m_notes) {
            if (!n.live)
                continue;
            if (n.rising) {
                n.amp += n.peak * attack_step;
                if (n.amp >= n.peak) {
                    n.amp = n.peak;
                    n.rising = false;
                }
            } else {
                n.amp *= n.held > 0 ? n.decay : n.release;
            }
            n.held--;
            float v;
            if (n.vibes) {
                v = (sine(n.phase) + n.index * sine(n.mod_phase)) * n.amp * vibes_tremolo;
                n.index *= n.index_decay;
            } else {
                float fm = n.phase + n.index * sine(n.mod_phase) * 0.159f;
                fm -= std::floor(fm);
                v = sine(fm) * n.amp;
                n.index = std::max(0.12f, n.index * n.index_decay);
            }
            const float pan = n.vibes ? n.pan : std::clamp(n.pan + sway, 0.f, 1.f);
            left += v * (1.f - pan);
            right += v * pan;
            if (n.vibes) {
                send_l += v * (1.f - pan);
                send_r += v * pan;
            }
            n.phase += n.step;
            if (n.phase >= 1.f)
                n.phase -= 1.f;
            n.mod_phase += n.mod_step;
            if (n.mod_phase >= 1.f)
                n.mod_phase -= std::floor(n.mod_phase);
            if (!n.rising && n.amp < 0.00002f)
                n.live = false;
        }

        // The bass, warm and round, slightly softened at its peaks.
        if (m_bass_held > 0) {
            m_bass_amp = std::min(m_bass_target, m_bass_amp + bass_attack);
            m_bass_target *= bass_sag;
            m_bass_held--;
        } else {
            m_bass_amp *= bass_release;
        }
        if (m_bass_amp > 0.00002f) {
            float p2 = m_bass_phase * 2.f, p3 = m_bass_phase * 3.f;
            p2 -= static_cast<int>(p2);
            p3 -= static_cast<int>(p3);
            float b = sine(m_bass_phase) + 0.25f * sine(p2) + 0.08f * sine(p3);
            b = b / (1.f + 0.3f * std::fabs(b));
            b *= m_bass_amp * 0.05f;
            left += b;
            right += b;
            m_bass_phase += m_bass_step;
            if (m_bass_phase >= 1.f)
                m_bass_phase -= 1.f;
        }

        // The kick, the rim and the shaker.
        const float n = noise();
        if (m_kick_amp > 0.0001f) {
            m_kick_freq = 48.f + (m_kick_freq - 48.f) * kick_drop;
            m_kick_phase += m_kick_freq / m_rate;
            if (m_kick_phase >= 1.f)
                m_kick_phase -= 1.f;
            const float k = sine(m_kick_phase) * m_kick_amp * 0.09f;
            left += k;
            right += k;
            m_kick_amp *= kick_decay;
        }
        m_lp1 += lp_rim_hi * (n - m_lp1);
        m_lp2 += lp_rim_lo * (n - m_lp2);
        if (m_rim_amp > 0.0001f) {
            m_rim_phase += rim_step;
            if (m_rim_phase >= 1.f)
                m_rim_phase -= 1.f;
            const float r = ((m_lp1 - m_lp2) * 0.7f + sine(m_rim_phase) * 0.3f) * m_rim_amp * 0.04f;
            left += r * 0.55f;
            right += r * 0.45f;
            m_rim_amp *= rim_decay;
        }
        m_lp3 += lp_shaker * (n - m_lp3);
        if (m_shaker_amp > 0.0001f) {
            const float sh = (n - m_lp3) * m_shaker_amp * 0.022f;
            left += sh * 0.4f;
            right += sh * 0.6f;
            m_shaker_amp *= shaker_decay;
        }

        // The vibraphone's echo, three sixteenths on, crossing sides.
        const float delayed_l = m_echo_l[m_echo_at], delayed_r = m_echo_r[m_echo_at];
        left += delayed_l * 0.35f;
        right += delayed_r * 0.35f;
        m_echo_l[m_echo_at] = send_l + delayed_r * 0.32f;
        m_echo_r[m_echo_at] = send_r + delayed_l * 0.32f;
        if (++m_echo_at == m_echo_l.size())
            m_echo_at = 0;

        // As loud as the home screen's music (its RMS), so opening the Store
        // does not jump.
        constexpr float LEVEL = 0.59f;
        mix[i * 2] += left * gain * LEVEL;
        mix[i * 2 + 1] += right * gain * LEVEL;
    }
}

} // namespace vfe
