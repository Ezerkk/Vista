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

// The player's own music: songs put on the SD card play on the home screen or
// in the Store in place of the music Vista makes. Vista ships no songs.

#include <pthread.h>

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace vfe {

// A song decoded as it plays: stereo float frames at 48 kHz.
class MusicSource {
public:
    virtual ~MusicSource() = default;
    // Up to `frames` frames into `out` (interleaved); fewer, then none, at its end.
    virtual int read(float *out, int frames) = 0;
};

// An Ogg Vorbis file (stb_vorbis), at 48 kHz; nullptr when it cannot be read.
std::unique_ptr<MusicSource> open_ogg(const std::string &path);

// One place's songs (the home screen's or the Store's), shuffled, again and
// again. A thread of its own decodes a couple of seconds ahead, so the sound
// never waits for the card; it stops where it is while it is not heard.
class Playlist {
public:
    using Opener = std::function<std::unique_ptr<MusicSource>(const std::string &)>;
    Playlist(std::vector<std::string> files, Opener open);
    ~Playlist();
    Playlist(const Playlist &) = delete;
    Playlist &operator=(const Playlist &) = delete;
    // Adds `frames` frames at `gain` to `mix`; where the decoder is behind, nothing.
    void pull(float *mix, int frames, float gain);

private:
    static void *thread_main(void *self);
    void run();

    std::vector<std::string> m_files;
    Opener m_open;
    std::vector<float> m_ring;
    size_t m_read = 0, m_count = 0; // in floats
    std::mutex m_mutex;
    std::condition_variable m_room;
    bool m_stop = false;
    pthread_t m_thread{};
    bool m_running = false;
};

} // namespace vfe
