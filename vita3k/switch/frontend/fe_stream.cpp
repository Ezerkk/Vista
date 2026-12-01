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

#include "fe_stream.h"

#include <algorithm>
#include <chrono>
#include <cmath>

// stb_vorbis (public domain), compiled here: only the home screen reads Ogg.
#define STB_VORBIS_NO_PUSHDATA_API
#include <stb_vorbis.c>
#undef L
#undef C
#undef R

namespace vfe {

namespace {

constexpr int RATE = 48000;
constexpr size_t RING_FRAMES = RATE * 2; // two seconds ahead

// An Ogg Vorbis file at its own rate, brought to 48 kHz by linear interpolation.
class OggSource final : public MusicSource {
public:
    explicit OggSource(stb_vorbis *vorbis)
        : m_vorbis(vorbis) {
        const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
        m_step = static_cast<double>(info.sample_rate) / RATE;
    }
    ~OggSource() override { stb_vorbis_close(m_vorbis); }

    int read(float *out, int frames) override {
        int made = 0;
        while (made < frames) {
            const size_t at = static_cast<size_t>(m_pos);
            if (at + 1 >= m_frames) {
                // More from the file, after what is still needed of the last.
                if (m_ended)
                    break;
                // (A song above 48 kHz can step past what is here: from its end, then.)
                const size_t from = std::min(at, m_frames);
                std::copy(m_in.begin() + static_cast<long>(from * 2), m_in.begin() + static_cast<long>(m_frames * 2), m_in.begin());
                m_frames -= from;
                m_pos -= static_cast<double>(from);
                m_in.resize(m_frames * 2 + 4096 * 2);
                const int got = stb_vorbis_get_samples_float_interleaved(m_vorbis, 2, m_in.data() + m_frames * 2, 4096 * 2);
                if (got <= 0)
                    m_ended = true;
                m_frames += static_cast<size_t>(std::max(0, got));
                m_in.resize(m_frames * 2);
                continue;
            }
            const float f = static_cast<float>(m_pos - static_cast<double>(at));
            out[made * 2] = m_in[at * 2] + (m_in[at * 2 + 2] - m_in[at * 2]) * f;
            out[made * 2 + 1] = m_in[at * 2 + 1] + (m_in[at * 2 + 3] - m_in[at * 2 + 1]) * f;
            m_pos += m_step;
            made++;
        }
        return made;
    }

private:
    stb_vorbis *m_vorbis;
    double m_step = 1.0, m_pos = 0.0;
    std::vector<float> m_in;
    size_t m_frames = 0;
    bool m_ended = false;
};

} // namespace

std::unique_ptr<MusicSource> open_ogg(const std::string &path) {
    int error = 0;
    stb_vorbis *vorbis = stb_vorbis_open_filename(path.c_str(), &error, nullptr);
    if (!vorbis)
        return nullptr;
    return std::make_unique<OggSource>(vorbis);
}

Playlist::Playlist(std::vector<std::string> files, Opener open)
    : m_files(std::move(files))
    , m_open(std::move(open))
    , m_ring(RING_FRAMES * 2, 0.f) {
    if (m_files.empty())
        return;
    // Decoding (ffmpeg, stb_vorbis) wants more stack than a thread's default.
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 512 * 1024);
    m_running = pthread_create(&m_thread, &attributes, thread_main, this) == 0;
    pthread_attr_destroy(&attributes);
}

Playlist::~Playlist() {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = true;
    }
    m_room.notify_all();
    if (m_running)
        pthread_join(m_thread, nullptr);
}

void *Playlist::thread_main(void *self) {
    static_cast<Playlist *>(self)->run();
    return nullptr;
}

void Playlist::run() {
    // Shuffled each time round, never the same song twice in a row.
    uint32_t rng = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
    const auto random = [&rng](size_t below) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<size_t>(rng % below);
    };
    std::vector<size_t> order(m_files.size());
    size_t next = order.size(), last = order.size();
    std::unique_ptr<MusicSource> song;
    size_t failures = 0;
    std::vector<float> chunk(4096 * 2);
    for (;;) {
        {
            const std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stop)
                return;
        }
        if (!song) {
            if (next >= order.size()) {
                for (size_t i = 0; i < order.size(); i++)
                    order[i] = i;
                for (size_t i = order.size(); i > 1; i--)
                    std::swap(order[i - 1], order[random(i)]);
                if (order.size() > 1 && order[0] == last)
                    std::swap(order[0], order[1]);
                next = 0;
            }
            last = order[next];
            song = m_open(m_files[order[next++]]);
            if (!song) {
                // None of them can be read: silence (Vista's own music is not
                // brought back, as the folder asked for these).
                if (++failures >= m_files.size())
                    return;
                continue;
            }
            failures = 0;
        }
        const int got = song->read(chunk.data(), 4096);
        if (got <= 0) {
            song.reset();
            continue;
        }
        std::unique_lock<std::mutex> lock(m_mutex);
        m_room.wait(lock, [&] { return m_stop || m_count + static_cast<size_t>(got) * 2 <= m_ring.size(); });
        if (m_stop)
            return;
        size_t write = (m_read + m_count) % m_ring.size();
        for (int i = 0; i < got * 2; i++) {
            m_ring[write] = chunk[i];
            if (++write == m_ring.size())
                write = 0;
        }
        m_count += static_cast<size_t>(got) * 2;
    }
}

void Playlist::pull(float *mix, int frames, float gain) {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        const size_t n = std::min(static_cast<size_t>(frames) * 2, m_count);
        for (size_t i = 0; i < n; i++) {
            mix[i] += m_ring[m_read] * gain;
            if (++m_read == m_ring.size())
                m_read = 0;
        }
        m_count -= n;
    }
    m_room.notify_one();
}

} // namespace vfe
