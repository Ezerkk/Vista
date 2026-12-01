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

// The player's own songs for the home screen and the Store: found in
// sdmc:/switch/vista/music/home and /store, MP3 and M4A (AAC) decoded with
// the FFmpeg Vista carries for games' videos, Ogg with stb_vorbis
// (frontend/fe_stream.cpp). Vista ships no songs.

#include "switch_music.h"

#include <util/log.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace {

constexpr int RATE = 48000;

std::string lower_extension(const std::string &path) {
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

// A song FFmpeg reads: its audio stream decoded and brought to 48 kHz stereo floats.
class FfmpegSong final : public vfe::MusicSource {
public:
    ~FfmpegSong() override {
        swr_free(&m_swr);
        av_frame_free(&m_frame);
        av_packet_free(&m_packet);
        avcodec_free_context(&m_codec);
        avformat_close_input(&m_format);
    }

    bool open(const std::string &path) {
        if (avformat_open_input(&m_format, path.c_str(), nullptr, nullptr) < 0)
            return false;
        if (avformat_find_stream_info(m_format, nullptr) < 0)
            return false;
        const AVCodec *codec = nullptr;
        m_stream = av_find_best_stream(m_format, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
        if (m_stream < 0 || !codec)
            return false;
        m_codec = avcodec_alloc_context3(codec);
        if (!m_codec || avcodec_parameters_to_context(m_codec, m_format->streams[m_stream]->codecpar) < 0
            || avcodec_open2(m_codec, codec, nullptr) < 0)
            return false;
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        if (swr_alloc_set_opts2(&m_swr, &stereo, AV_SAMPLE_FMT_FLT, RATE, &m_codec->ch_layout, m_codec->sample_fmt, m_codec->sample_rate, 0,
                nullptr)
                < 0
            || swr_init(m_swr) < 0)
            return false;
        m_packet = av_packet_alloc();
        m_frame = av_frame_alloc();
        return m_packet && m_frame;
    }

    int read(float *out, int frames) override {
        int made = 0;
        while (made < frames) {
            const size_t ready = (m_pending.size() - m_at) / 2;
            if (ready > 0) {
                const size_t n = std::min(ready, static_cast<size_t>(frames - made));
                std::copy(m_pending.begin() + static_cast<long>(m_at), m_pending.begin() + static_cast<long>(m_at + n * 2), out + made * 2);
                m_at += n * 2;
                made += static_cast<int>(n);
                continue;
            }
            if (!decode_more())
                break;
        }
        return made;
    }

private:
    // The next decoded frame's samples into m_pending; false at the song's end.
    bool decode_more() {
        m_pending.clear();
        m_at = 0;
        for (;;) {
            const int got = avcodec_receive_frame(m_codec, m_frame);
            if (got == 0) {
                const int room = swr_get_out_samples(m_swr, m_frame->nb_samples);
                m_pending.resize(static_cast<size_t>(std::max(room, 0)) * 2);
                uint8_t *to = reinterpret_cast<uint8_t *>(m_pending.data());
                const int n = swr_convert(m_swr, &to, room, const_cast<const uint8_t **>(m_frame->extended_data), m_frame->nb_samples);
                av_frame_unref(m_frame);
                if (n > 0) {
                    m_pending.resize(static_cast<size_t>(n) * 2);
                    return true;
                }
                m_pending.clear();
                continue;
            }
            if (got == AVERROR_EOF) {
                // What the resampler still holds.
                if (m_drained)
                    return false;
                m_drained = true;
                const int room = swr_get_out_samples(m_swr, 0);
                if (room <= 0)
                    return false;
                m_pending.resize(static_cast<size_t>(room) * 2);
                uint8_t *to = reinterpret_cast<uint8_t *>(m_pending.data());
                const int n = swr_convert(m_swr, &to, room, nullptr, 0);
                if (n <= 0)
                    return false;
                m_pending.resize(static_cast<size_t>(n) * 2);
                return true;
            }
            if (got != AVERROR(EAGAIN))
                return false;
            // The decoder wants more: the next packet of the song's audio.
            if (av_read_frame(m_format, m_packet) < 0) {
                if (m_flushed)
                    return false;
                m_flushed = true;
                avcodec_send_packet(m_codec, nullptr);
                continue;
            }
            if (m_packet->stream_index == m_stream)
                avcodec_send_packet(m_codec, m_packet);
            av_packet_unref(m_packet);
        }
    }

    AVFormatContext *m_format = nullptr;
    AVCodecContext *m_codec = nullptr;
    SwrContext *m_swr = nullptr;
    AVPacket *m_packet = nullptr;
    AVFrame *m_frame = nullptr;
    int m_stream = -1;
    std::vector<float> m_pending;
    size_t m_at = 0;
    bool m_flushed = false, m_drained = false;
};

} // namespace

std::vector<std::string> switch_music_files(int place) {
    const std::filesystem::path dir = std::string("sdmc:/switch/vista/music/") + (place == 1 ? "store" : "home");
    std::vector<std::string> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec))
        return files;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string path = it->path().string(), name = it->path().filename().string();
        const std::string ext = lower_extension(path);
        if (!name.empty() && name[0] != '.' && (ext == ".mp3" || ext == ".m4a" || ext == ".aac" || ext == ".ogg"))
            files.push_back(path);
    }
    std::sort(files.begin(), files.end());
    if (!files.empty())
        LOG_INFO("Music: {} songs of your own for the {}", files.size(), place == 1 ? "Store" : "home screen");
    return files;
}

std::unique_ptr<vfe::MusicSource> switch_open_music(const std::string &path) {
    if (lower_extension(path) == ".ogg") {
        auto song = vfe::open_ogg(path);
        if (!song)
            LOG_WARN("Music: {} could not be read (not Ogg Vorbis?)", path);
        return song;
    }
    auto song = std::make_unique<FfmpegSong>();
    if (!song->open(path)) {
        LOG_WARN("Music: {} could not be read (MP3, M4A and Ogg are)", path);
        return nullptr;
    }
    return song;
}
