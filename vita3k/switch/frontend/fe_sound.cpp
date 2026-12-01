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

#include "fe_sound.h"

#include <chrono>

#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace vfe {

namespace {

constexpr float TAU = 6.28318530718f;
constexpr float PI = 3.14159265359f;
constexpr float SR = static_cast<float>(Mixer::RATE);

using Mono = std::vector<float>;

struct Partial {
    float ratio, amp;
};

// A glass's partials: the overtones sit off the harmonic series, as a wine
// glass's or a small bowl's do, and die away sooner than the fundamental.
const std::initializer_list<Partial> GLASS = { { 1.f, 1.f }, { 2.32f, 0.16f }, { 4.25f, 0.05f } };
const std::initializer_list<Partial> DROP = { { 1.f, 1.f }, { 2.f, 0.1f } };

void reserve(Mono &out, size_t frames) {
    if (out.size() < frames)
        out.resize(frames, 0.f);
}

// A sine starting at `at` seconds whose pitch glides from `from` to `to` (an
// exponential approach with time constant `glide`), with a smooth attack and
// an exponential decay; each partial decays faster than the one below it.
void tone(Mono &out, float at, float from, float to, float glide, float attack, float decay, float gain,
    std::initializer_list<Partial> partials) {
    const size_t start = static_cast<size_t>(at * SR);
    const size_t frames = static_cast<size_t>((attack + decay * 7.f) * SR);
    reserve(out, start + frames);
    for (const Partial &p : partials) {
        const float partial_decay = decay / std::sqrt(p.ratio);
        float phase = 0.f;
        for (size_t i = 0; i < frames; i++) {
            const float t = static_cast<float>(i) / SR;
            const float pitch = glide > 0.f ? to + (from - to) * std::exp(-t / glide) : to;
            phase += TAU * pitch * p.ratio / SR;
            if (phase > TAU)
                phase -= TAU;
            float env;
            if (t < attack) {
                const float s = std::sin(0.5f * PI * t / attack);
                env = s * s;
            } else {
                env = std::exp(-(t - attack) / partial_decay);
            }
            out[start + i] += gain * p.amp * env * std::sin(phase);
        }
    }
}

// Air: noise through a band-pass whose centre sweeps from `from` to `to` Hz,
// swelling and fading over `length` seconds.
void swish(Mono &out, float at, float length, float from, float to, float gain, uint32_t seed) {
    const size_t start = static_cast<size_t>(at * SR);
    const size_t frames = static_cast<size_t>(length * SR);
    reserve(out, start + frames);
    float low = 0.f, band = 0.f;
    uint32_t state = seed;
    for (size_t i = 0; i < frames; i++) {
        const float progress = static_cast<float>(i) / static_cast<float>(frames);
        const float centre = from * std::pow(to / from, progress);
        const float f = 2.f * std::sin(PI * std::min(centre, SR * 0.2f) / SR);
        state = state * 1664525u + 1013904223u;
        const float noise = static_cast<float>(state >> 8) / 8388608.f - 1.f;
        const float high = noise - low - 0.7f * band;
        band += f * high;
        low += f * band;
        float env;
        if (progress < 0.35f) {
            const float s = std::sin(0.5f * PI * progress / 0.35f);
            env = s * s;
        } else {
            const float c = std::cos(0.5f * PI * (progress - 0.35f) / 0.65f);
            env = c * c;
        }
        out[start + i] += gain * env * band;
    }
}

// A small room (Freeverb's design: eight damped combs, then four all-passes,
// the right channel a little longer than the left).
class Room {
public:
    explicit Room(int spread) {
        static const int combs[] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static const int allpasses[] = { 556, 441, 341, 225 };
        for (int length : combs)
            m_combs.push_back({ std::vector<float>(scaled(length + spread), 0.f) });
        for (int length : allpasses)
            m_allpasses.push_back({ std::vector<float>(scaled(length + spread), 0.f) });
    }

    float process(float in) {
        float out = 0.f;
        for (Comb &comb : m_combs) {
            const float y = comb.buffer[comb.at];
            comb.store = y * (1.f - DAMP) + comb.store * DAMP;
            comb.buffer[comb.at] = in + comb.store * FEEDBACK;
            comb.at = (comb.at + 1) % comb.buffer.size();
            out += y;
        }
        for (Allpass &pass : m_allpasses) {
            const float b = pass.buffer[pass.at];
            pass.buffer[pass.at] = out + b * 0.5f;
            pass.at = (pass.at + 1) % pass.buffer.size();
            out = b - out;
        }
        return out;
    }

private:
    static constexpr float FEEDBACK = 0.82f;
    static constexpr float DAMP = 0.45f;
    struct Comb {
        std::vector<float> buffer;
        size_t at = 0;
        float store = 0.f;
    };
    struct Allpass {
        std::vector<float> buffer;
        size_t at = 0;
    };
    static size_t scaled(int length) { return static_cast<size_t>(length * SR / 44100.f); }
    std::vector<Comb> m_combs;
    std::vector<Allpass> m_allpasses;
};

// The dry sound in the middle with the room around it, ending where it falls
// silent, at `peak` at its loudest.
std::vector<float> finish(Mono dry, float wet, float peak) {
    dry.resize(dry.size() + static_cast<size_t>(1.4f * SR), 0.f);
    Room left(0), right(23);
    std::vector<float> stereo(dry.size() * 2);
    for (size_t i = 0; i < dry.size(); i++) {
        const float in = dry[i] * 0.015f;
        stereo[i * 2] = dry[i] + wet * left.process(in);
        stereo[i * 2 + 1] = dry[i] + wet * right.process(in);
    }
    float loudest = 0.f;
    for (float s : stereo)
        loudest = std::max(loudest, std::fabs(s));
    if (loudest <= 0.f)
        return {};
    const float scale = peak / loudest;
    size_t frames = dry.size();
    while (frames > 0 && std::fabs(stereo[frames * 2 - 1] * scale) < 2e-4f && std::fabs(stereo[frames * 2 - 2] * scale) < 2e-4f)
        frames--;
    stereo.resize(frames * 2);
    const size_t fade = std::min<size_t>(frames, static_cast<size_t>(0.03f * SR));
    for (size_t i = 0; i < frames; i++) {
        float s = scale;
        if (i >= frames - fade)
            s *= static_cast<float>(frames - i) / static_cast<float>(fade);
        stereo[i * 2] *= s;
        stereo[i * 2 + 1] *= s;
    }
    return stereo;
}

// The intro's notes, in D major (the home screen's music starts on D).
constexpr float D2 = 73.42f, D3 = 146.83f, A3 = 220.f, D4 = 293.66f, E4D = 329.63f, FS4 = 369.99f, A4 = 440.f, D5 = 587.33f,
                FS5 = 739.99f, A5 = 880.f, CS6 = 1108.73f, D6 = 1174.66f, E6D = 1318.51f;
const std::initializer_list<Partial> WARM = { { 1.f, 1.f }, { 2.f, 0.16f }, { 3.f, 0.04f } };

// The notes, in E major.
constexpr float E4 = 329.63f, E5 = 659.26f, GS5 = 830.61f, B5 = 987.77f, E6 = 1318.51f,
                GS6 = 1661.22f, B6 = 1975.53f, E7 = 2637.02f;

std::vector<float> make(Sound sound) {
    Mono dry;
    switch (sound) {
    case Sound::move:
        // A small drop of water: a quick rise in pitch that dies at once.
        tone(dry, 0.f, 1150.f, 1480.f, 0.012f, 0.0015f, 0.028f, 1.f, DROP);
        tone(dry, 0.f, E7 * 1.12f, E7 * 1.12f, 0.f, 0.0008f, 0.007f, 0.12f, { { 1.f, 1.f } });
        return finish(std::move(dry), 0.12f, 0.15f);
    case Sound::page:
        tone(dry, 0.f, 620.f, B5, 0.02f, 0.002f, 0.06f, 1.f, DROP);
        swish(dry, 0.f, 0.17f, 1400.f, 4800.f, 0.55f, 0x9e3779b9u);
        return finish(std::move(dry), 0.2f, 0.19f);
    case Sound::edge:
        tone(dry, 0.f, 210.f, 168.f, 0.02f, 0.003f, 0.04f, 1.f, { { 1.f, 1.f }, { 2.f, 0.22f } });
        return finish(std::move(dry), 0.06f, 0.13f);
    case Sound::open:
        // A bubble, then two notes of glass rising out of it.
        tone(dry, 0.f, 520.f, 880.f, 0.03f, 0.002f, 0.07f, 0.9f, DROP);
        tone(dry, 0.035f, E6, E6, 0.f, 0.003f, 0.18f, 0.55f, GLASS);
        tone(dry, 0.085f, B6, B6, 0.f, 0.003f, 0.2f, 0.4f, GLASS);
        swish(dry, 0.f, 0.22f, 800.f, 3200.f, 0.35f, 0x85ebca6bu);
        return finish(std::move(dry), 0.28f, 0.3f);
    case Sound::back:
        // The same, falling.
        tone(dry, 0.f, B5, E5, 0.025f, 0.002f, 0.065f, 1.f, DROP);
        tone(dry, 0.03f, GS5, GS5, 0.f, 0.003f, 0.12f, 0.32f, GLASS);
        swish(dry, 0.f, 0.16f, 3000.f, 900.f, 0.25f, 0xc2b2ae35u);
        return finish(std::move(dry), 0.2f, 0.22f);
    case Sound::select:
        tone(dry, 0.f, 1500.f, GS6, 0.006f, 0.0015f, 0.055f, 1.f, GLASS);
        tone(dry, 0.045f, E7, E7, 0.f, 0.002f, 0.08f, 0.32f, GLASS);
        return finish(std::move(dry), 0.18f, 0.21f);
    case Sound::launch:
        // A bubble and a rising chord of glass over a low swell.
        tone(dry, 0.f, 440.f, 740.f, 0.04f, 0.002f, 0.08f, 0.7f, DROP);
        tone(dry, 0.03f, E5, E5, 0.f, 0.003f, 0.34f, 0.5f, GLASS);
        tone(dry, 0.09f, GS5, GS5, 0.f, 0.003f, 0.34f, 0.45f, GLASS);
        tone(dry, 0.15f, B5, B5, 0.f, 0.003f, 0.34f, 0.42f, GLASS);
        tone(dry, 0.21f, E6, E6, 0.f, 0.003f, 0.32f, 0.38f, GLASS);
        tone(dry, 0.27f, GS6, GS6, 0.f, 0.003f, 0.3f, 0.26f, GLASS);
        tone(dry, 0.f, E4, E4, 0.f, 0.12f, 0.45f, 0.35f, { { 1.f, 1.f }, { 2.f, 0.3f } });
        swish(dry, 0.f, 0.55f, 400.f, 5000.f, 0.3f, 0x27d4eb2fu);
        return finish(std::move(dry), 0.32f, 0.34f);
    case Sound::notice:
        tone(dry, 0.f, B5, B5, 0.f, 0.003f, 0.2f, 0.8f, GLASS);
        tone(dry, 0.11f, GS5, GS5, 0.f, 0.003f, 0.28f, 0.8f, GLASS);
        return finish(std::move(dry), 0.25f, 0.24f);
    case Sound::intro:
        // In time with the name's card. The sun sets: a warm chord swells
        // and the air sinks with it.
        tone(dry, 0.f, D3, D3, 0.f, 1.5f, 2.4f, 0.30f, WARM);
        tone(dry, 0.1f, A3, A3, 0.f, 1.5f, 2.2f, 0.22f, WARM);
        tone(dry, 0.25f, FS4, FS4, 0.f, 1.4f, 2.0f, 0.13f, WARM);
        tone(dry, 0.4f, E4D, E4D, 0.f, 1.3f, 1.8f, 0.09f, WARM);
        swish(dry, 0.f, 1.9f, 3200.f, 520.f, 0.05f, 0x51ed270bu);
        // "vita2hos" folds into "vista": glass climbing with the letters, the
        // s landing on the top note.
        tone(dry, 1.55f, A4, A4, 0.f, 0.004f, 0.55f, 0.20f, GLASS);
        tone(dry, 1.71f, D5, D5, 0.f, 0.004f, 0.55f, 0.18f, GLASS);
        tone(dry, 1.87f, FS5, FS5, 0.f, 0.004f, 0.6f, 0.16f, GLASS);
        tone(dry, 2.03f, A5, A5, 0.f, 0.004f, 0.6f, 0.15f, GLASS);
        tone(dry, 2.26f, E6D, E6D, 0.f, 0.004f, 0.9f, 0.13f, GLASS);
        // The word's entry: the chord opens out and rings away.
        tone(dry, 2.5f, D2, D2, 0.f, 0.35f, 1.9f, 0.20f, WARM);
        tone(dry, 2.5f, D4, D4, 0.f, 0.22f, 1.7f, 0.16f, WARM);
        tone(dry, 2.55f, FS4, FS4, 0.f, 0.22f, 1.7f, 0.12f, WARM);
        tone(dry, 2.6f, A4, A4, 0.f, 0.22f, 1.6f, 0.11f, WARM);
        tone(dry, 2.65f, CS6 * 0.5f, CS6 * 0.5f, 0.f, 0.25f, 1.5f, 0.06f, WARM);
        tone(dry, 2.62f, D6, D6, 0.f, 0.006f, 1.2f, 0.07f, GLASS);
        tone(dry, 3.0f, A5, A5, 0.f, 0.006f, 1.1f, 0.06f, GLASS);
        // Gone by 7.5 seconds: the home screen's music takes over.
        if (dry.size() > static_cast<size_t>(7.5f * SR)) {
            const size_t end = static_cast<size_t>(7.5f * SR), fade = static_cast<size_t>(2.f * SR);
            for (size_t i = end - fade; i < end; i++) {
                const float k = static_cast<float>(end - i) / static_cast<float>(fade);
                dry[i] *= k * k;
            }
            dry.resize(end);
        }
        return finish(std::move(dry), 0.55f, 0.30f);
    default:
        return {};
    }
}

} // namespace

void Mixer::prepare() {
    // Made once, by whichever thread asks first (the audio thread, or one
    // that prepares them ahead).
    std::call_once(m_prepared, [this] {
        const auto start = std::chrono::steady_clock::now();
        // The kept copy, else the copy that comes with the app (made with the
        // app, so the first start has its sounds at once), else made here.
        if (load_cache(m_cache_file))
            m_source = "kept copy";
        else if (load_cache(m_bundle_file))
            m_source = "the app's copy";
        else {
            for (int i = 0; i < static_cast<int>(Sound::count); i++)
                m_sounds[i] = make(static_cast<Sound>(i));
            save_cache(m_cache_file);
            m_source = "made";
        }
        m_prepare_seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
        m_ready = true;
    });
}

// Raise when a sound's making changes, so kept copies are made again.
static constexpr uint32_t SOUND_VERSION = 2;

bool Mixer::load_cache(const std::string &path) {
    if (path.empty())
        return false;
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    uint32_t head[3] = {};
    bool ok = std::fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x314E5356u /* VSN1 */ && head[1] == SOUND_VERSION
        && head[2] == static_cast<uint32_t>(Sound::count);
    std::vector<int16_t> pcm;
    for (int i = 0; ok && i < static_cast<int>(Sound::count); i++) {
        uint32_t count = 0;
        ok = std::fread(&count, sizeof(count), 1, f) == 1 && count < 48000 * 2 * 10;
        if (!ok)
            break;
        pcm.resize(count);
        ok = std::fread(pcm.data(), sizeof(int16_t), count, f) == count;
        m_sounds[i].resize(count);
        for (uint32_t j = 0; ok && j < count; j++)
            m_sounds[i][j] = pcm[j] / 32767.f;
    }
    std::fclose(f);
    if (!ok)
        for (auto &sound : m_sounds)
            sound.clear();
    return ok;
}

bool Mixer::save_cache(const std::string &path) const {
    if (path.empty())
        return false;
    const std::string part = path + ".part";
    if (const size_t slash = path.find_last_of('/'); slash != std::string::npos)
        mkdir(path.substr(0, slash).c_str(), 0777);
    FILE *f = std::fopen(part.c_str(), "wb");
    if (!f)
        return false;
    const uint32_t head[3] = { 0x314E5356u, SOUND_VERSION, static_cast<uint32_t>(Sound::count) };
    std::fwrite(head, sizeof(head), 1, f);
    std::vector<int16_t> pcm;
    for (const auto &sound : m_sounds) {
        const uint32_t count = static_cast<uint32_t>(sound.size());
        std::fwrite(&count, sizeof(count), 1, f);
        pcm.resize(count);
        for (uint32_t j = 0; j < count; j++)
            pcm[j] = static_cast<int16_t>(std::lround(std::clamp(sound[j], -1.f, 1.f) * 32767.f));
        std::fwrite(pcm.data(), sizeof(int16_t), count, f);
    }
    // The SD card's rename does not replace a file: the old copy goes first.
    bool ok = std::fclose(f) == 0;
    if (ok) {
        std::remove(path.c_str());
        ok = std::rename(part.c_str(), path.c_str()) == 0;
    }
    if (!ok)
        std::remove(part.c_str());
    return ok;
}

void Mixer::resume() {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_fading = false;
    m_master = 1.f;
    m_voices.clear();
}

const char *Mixer::name(Sound sound) {
    switch (sound) {
    case Sound::move: return "move";
    case Sound::page: return "page";
    case Sound::edge: return "edge";
    case Sound::open: return "open";
    case Sound::back: return "back";
    case Sound::select: return "select";
    case Sound::launch: return "launch";
    case Sound::notice: return "notice";
    case Sound::intro: return "intro";
    default: return "sound";
    }
}

void Mixer::play(Sound sound, float gain) {
    const int index = static_cast<int>(sound);
    if (index < 0 || index >= static_cast<int>(Sound::count))
        return;
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_fading)
        return;
    // Quick repeats (a held direction) keep only the newest few of a sound.
    int same = 0;
    for (auto it = m_voices.rbegin(); it != m_voices.rend(); ++it)
        if (it->sound == index && ++same >= 3) {
            m_voices.erase(std::next(it).base());
            break;
        }
    if (m_voices.size() >= 12)
        m_voices.erase(m_voices.begin());
    m_voices.push_back({ index, 0, gain });
}

void Mixer::fade_out() {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_fading = true;
}

void Mixer::render(int16_t *out, int frames) {
    prepare();
    std::vector<float> mix(static_cast<size_t>(frames) * 2, 0.f);
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        for (Voice &voice : m_voices) {
            const std::vector<float> &samples = m_sounds[voice.sound];
            const size_t total = samples.size() / 2;
            const size_t count = std::min<size_t>(frames, total - voice.frame);
            for (size_t i = 0; i < count; i++) {
                mix[i * 2] += samples[(voice.frame + i) * 2] * voice.gain;
                mix[i * 2 + 1] += samples[(voice.frame + i) * 2 + 1] * voice.gain;
            }
            voice.frame += count;
        }
        m_voices.erase(std::remove_if(m_voices.begin(), m_voices.end(),
                           [this](const Voice &v) { return v.frame * 2 >= m_sounds[v.sound].size(); }),
            m_voices.end());
        // The music, in short runs so its fades stay smooth: the home screen's,
        // or the Store's while it is open, crossfading; the player's own songs
        // in place of either. Songs are mastered far louder than the made music:
        // they come down to sit about as quietly.
        constexpr float MUSIC_LEVEL = 1.6f, SONG_LEVEL = 0.14f;
        const float target = m_music_on ? MUSIC_LEVEL : 0.f;
        const bool store = m_store_on;
        for (int done = 0; done < frames && (m_music_gain > 0.f || target > 0.f);) {
            const int run = std::min(64, frames - done);
            const float seconds = run / static_cast<float>(SR);
            m_music_gain = target > m_music_gain ? std::min(target, m_music_gain + MUSIC_LEVEL * seconds / 2.5f)
                                                 : std::max(target, m_music_gain - MUSIC_LEVEL * seconds / 1.2f);
            m_store_mix = store ? std::min(1.f, m_store_mix + seconds / 1.2f) : std::max(0.f, m_store_mix - seconds / 1.2f);
            const float home_gain = m_music_gain * std::cos(m_store_mix * 1.5707963f);
            const float store_gain = m_music_gain * std::sin(m_store_mix * 1.5707963f);
            float *at = mix.data() + static_cast<size_t>(done) * 2;
            if (home_gain > 0.0005f) {
                if (m_playlists[0])
                    m_playlists[0]->pull(at, run, home_gain * SONG_LEVEL);
                else
                    m_music.render(at, run, home_gain);
            }
            if (store_gain > 0.0005f) {
                if (m_playlists[1])
                    m_playlists[1]->pull(at, run, store_gain * SONG_LEVEL);
                else
                    m_store_music.render(at, run, store_gain);
            }
            done += run;
        }
        for (size_t i = 0; i < mix.size(); i += 2) {
            if (m_fading)
                m_master = std::max(0.f, m_master - 1.f / (0.04f * SR));
            mix[i] *= m_master;
            mix[i + 1] *= m_master;
        }
    }
    for (size_t i = 0; i < mix.size(); i++)
        out[i] = static_cast<int16_t>(std::lround(std::clamp(mix[i], -1.f, 1.f) * 32767.f));
}

void Mixer::set_playlist(int place, std::unique_ptr<Playlist> playlist) {
    if (place < 0 || place > 1)
        return;
    std::unique_ptr<Playlist> old;
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        old = std::move(m_playlists[place]);
        m_playlists[place] = std::move(playlist);
    }
    // (The old one's thread ends here, outside the lock the sound takes.)
}

bool write_wav(const std::string &path, const std::vector<float> &stereo, int rate) {
    FILE *file = std::fopen(path.c_str(), "wb");
    if (!file)
        return false;
    const uint32_t data_size = static_cast<uint32_t>(stereo.size() * 2);
    const auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, file); };
    const auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, file); };
    std::fwrite("RIFF", 1, 4, file);
    u32(36 + data_size);
    std::fwrite("WAVEfmt ", 1, 8, file);
    u32(16);
    u16(1);
    u16(2);
    u32(static_cast<uint32_t>(rate));
    u32(static_cast<uint32_t>(rate) * 4);
    u16(4);
    u16(16);
    std::fwrite("data", 1, 4, file);
    u32(data_size);
    for (float s : stereo) {
        const int16_t v = static_cast<int16_t>(std::lround(std::clamp(s, -1.f, 1.f) * 32767.f));
        std::fwrite(&v, 2, 1, file);
    }
    return std::fclose(file) == 0;
}

} // namespace vfe
