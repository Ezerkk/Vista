/* music.cpp -- the home screen's music while the launcher works (updating
 * Vista's files): the same synthesizer (vita3k/switch/frontend/fe_music.cpp,
 * copied into shared/ by build.sh), played through audout on its own thread,
 * faded in and out. Off when the home screen's music is (config.yml). */

#include "music.h"

#include "fe_music.h"

#include <switch.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int RATE = 48000;
constexpr int FRAMES = 1024; // 21 ms a buffer; 1024 stereo s16 frames = 0x1000 bytes
constexpr int BUFFERS = 4;
constexpr float LEVEL = 0.32f; // the home screen's music level

Thread g_thread;
bool g_running = false;
volatile bool g_stop = false;

bool music_wanted() {
    FILE *f = std::fopen("sdmc:/switch/vita3k32/config.yml", "r");
    if (!f)
        return true;
    char line[256];
    bool on = true;
    while (std::fgets(line, sizeof line, f)) {
        if (std::strncmp(line, "switch-home-music:", 18) == 0) {
            on = std::strstr(line + 18, "false") == nullptr;
            break;
        }
    }
    std::fclose(f);
    return on;
}

void play(void *) {
    AudioOutBuffer buffers[BUFFERS] = {};
    int16_t *data[BUFFERS] = {};
    const size_t bytes = FRAMES * 2 * sizeof(int16_t);
    for (int i = 0; i < BUFFERS; i++) {
        data[i] = static_cast<int16_t *>(aligned_alloc(0x1000, bytes));
        if (!data[i])
            return;
    }
    vfe::AmbientMusic music(RATE);
    static float mix[FRAMES * 2];
    float gain = 0.f;
    const auto fill = [&](int i) {
        std::fill(std::begin(mix), std::end(mix), 0.f);
        music.render(mix, FRAMES, gain);
        for (int s = 0; s < FRAMES * 2; s++)
            data[i][s] = static_cast<int16_t>(std::clamp(mix[s], -1.f, 1.f) * 32767.f);
        buffers[i] = {};
        buffers[i].buffer = data[i];
        buffers[i].buffer_size = bytes;
        buffers[i].data_size = bytes;
        audoutAppendAudioOutBuffer(&buffers[i]);
    };
    for (int i = 0; i < BUFFERS; i++)
        fill(i);
    const float step = static_cast<float>(FRAMES) / RATE;
    while (true) {
        // In over two seconds; out over half a second once stopped.
        gain = g_stop ? std::max(0.f, gain - LEVEL * step / 0.5f) : std::min(LEVEL, gain + LEVEL * step / 2.f);
        if (g_stop && gain <= 0.f)
            break;
        AudioOutBuffer *released = nullptr;
        u32 count = 0;
        if (R_FAILED(audoutWaitPlayFinish(&released, &count, UINT64_MAX)) || !released)
            break;
        for (int i = 0; i < BUFFERS; i++)
            if (&buffers[i] == released)
                fill(i);
    }
    audoutStopAudioOut();
    for (int i = 0; i < BUFFERS; i++)
        free(data[i]);
}

} // namespace

extern "C" void music_start(void) {
    if (g_running || !music_wanted())
        return;
    if (R_FAILED(audoutInitialize()))
        return;
    if (R_FAILED(audoutStartAudioOut())) {
        audoutExit();
        return;
    }
    g_stop = false;
    if (R_FAILED(threadCreate(&g_thread, play, nullptr, nullptr, 0x10000, 0x2B, -2))) {
        audoutStopAudioOut();
        audoutExit();
        return;
    }
    threadStart(&g_thread);
    g_running = true;
}

extern "C" void music_stop(void) {
    if (!g_running)
        return;
    g_stop = true;
    threadWaitForExit(&g_thread);
    threadClose(&g_thread);
    audoutExit();
    g_running = false;
}
