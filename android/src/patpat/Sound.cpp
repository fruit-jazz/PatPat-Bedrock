#include "Sound.h"

#include "Crash.h"
#include "Embed.h"
#include "Settings.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include <aaudio/AAudio.h>
#include <pl/Logger.hpp>

extern "C" int
stb_vorbis_decode_memory(unsigned char const* data, int size, int* channels, int* rate, short** output);

#define PATPAT_SOUND(NUMBER, PATH) PATPAT_EMBED(patpat_sound##NUMBER, PATPAT_ASSETS "/" PATH);
#include "generated/Sounds.inc"
#undef PATPAT_SOUND

namespace patpat::sound {
namespace {

#define PATPAT_SOUND(NUMBER, PATH) std::span(patpat_sound##NUMBER, patpat_sound##NUMBER##_end),
std::span<unsigned char const> const kFiles[] = {
#include "generated/Sounds.inc"
};
#undef PATPAT_SOUND

struct Sound {
    bool   isRead  = false;
    short* samples = nullptr; // one channel
    int    count   = 0;
    int    rate    = 0;
};

struct Voice {
    std::atomic<bool> playing{false};
    Sound const*      sound    = nullptr;
    double            position = 0, step = 1;
    float             volume = 1;
};

std::array<Sound, std::size(kFiles)> gSounds;
std::array<Voice, 24>                gVoices;
std::atomic<bool>                    gBroken{false}; // the output went away, e.g. headphones were pulled out
AAudioStream*                        gStream = nullptr;
std::mutex                           gMutex;
std::condition_variable              gWake;
std::vector<animations::PatSound>    gRequests;

pl::log::Logger& logger() { return pl::log::Logger::getOrCreate("PatPat"); }

aaudio_data_callback_result_t fill(AAudioStream*, void*, void* data, int32_t frames) {
    auto* output = static_cast<float*>(data);
    std::fill_n(output, frames, 0.F);
    for (auto& voice : gVoices) {
        if (voice.playing.load(std::memory_order_acquire)
            && !mix(voice.sound->samples, voice.sound->count, voice.position, voice.step, voice.volume, output, frames)) {
            voice.playing.store(false, std::memory_order_release);
        }
    }
    for (int i = 0; i < frames; ++i) {
        output[i] = std::clamp(output[i], -1.F, 1.F);
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void onError(AAudioStream*, void*, aaudio_result_t) { gBroken = true; }

// Reads a file the first time it is needed.
Sound const& decoded(int index) {
    auto& sound = gSounds[static_cast<std::size_t>(index)];
    if (std::exchange(sound.isRead, true)) {
        return sound;
    }
    auto const file     = kFiles[index];
    int        channels = 0;
    short*     samples  = nullptr;
    int const  count = stb_vorbis_decode_memory(file.data(), static_cast<int>(file.size()), &channels, &sound.rate, &samples);
    if (count <= 0 || channels <= 0) {
        logger().error("Sound {} can't be read", index);
        return sound;
    }
    for (int sample = 0; sample < count; ++sample) {
        int sum = 0;
        for (int channel = 0; channel < channels; ++channel) {
            sum += samples[sample * channels + channel];
        }
        samples[sample] = static_cast<short>(sum / channels);
    }
    sound.samples = samples;
    sound.count   = count;
    return sound;
}

void close() {
    if (gStream != nullptr) {
        AAudioStream_close(gStream);
        gStream = nullptr;
    }
    for (auto& voice : gVoices) {
        voice.playing = false;
    }
}

bool open() {
    if (gBroken.exchange(false)) {
        close();
    }
    if (gStream == nullptr) {
        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) {
            return false;
        }
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder, 1);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_SONIFICATION);
        AAudioStreamBuilder_setDataCallback(builder, fill, nullptr);
        AAudioStreamBuilder_setErrorCallback(builder, onError, nullptr);
        auto const result = AAudioStreamBuilder_openStream(builder, &gStream);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK) {
            logger().error("No sound output: {}", AAudio_convertResultToText(result));
            gStream = nullptr;
            return false;
        }
    }
    auto const state = AAudioStream_getState(gStream);
    if (state != AAUDIO_STREAM_STATE_STARTING && state != AAUDIO_STREAM_STATE_STARTED
        && AAudioStream_requestStart(gStream) != AAUDIO_OK) {
        close();
        return false;
    }
    return true;
}

void play(animations::PatSound const& request, std::mt19937& random) {
    auto const& sound = decoded(request.first + static_cast<int>(random() % static_cast<unsigned>(request.count)));
    if (sound.samples == nullptr || !open()) {
        return;
    }
    for (auto& voice : gVoices) {
        if (voice.playing.load(std::memory_order_acquire)) {
            continue;
        }
        voice.sound    = &sound;
        voice.position = 0;
        voice.step     = stepFor(sound.rate, AAudioStream_getSampleRate(gStream), std::uniform_real_distribution<double>(request.minPitch, request.maxPitch)(random));
        voice.volume   = request.volume * static_cast<float>(settings().volume) / 100;
        voice.playing.store(true, std::memory_order_release);
        return;
    }
}

void work() {
    std::mt19937 random{std::random_device{}()};
    for (;;) {
        std::vector<animations::PatSound> requests;
        {
            std::unique_lock lock(gMutex);
            // Nobody has patted for a while: no need to keep the output going.
            if (!gWake.wait_for(lock, std::chrono::seconds(5), [] { return !gRequests.empty(); })) {
                lock.unlock();
                {
                    crash::Scope step(crash::Sound);
                    close();
                }
                lock.lock();
                gWake.wait(lock, [] { return !gRequests.empty(); });
            }
            requests.swap(gRequests);
        }
        crash::Scope step(crash::Sound);
        for (auto const& request : requests) {
            play(request, random);
        }
    }
}

} // namespace

double stepFor(int soundRate, int outputRate, double pitch) {
    return outputRate > 0 ? pitch * soundRate / outputRate : 1;
}

bool mix(short const* samples, int count, double& position, double step, float volume, float* output, int frames) {
    for (int i = 0; i < frames; ++i, position += step) {
        auto const index = static_cast<int>(position);
        if (index >= count) {
            return false;
        }
        float const next     = index + 1 < count ? samples[index + 1] : 0;
        auto const  fraction = static_cast<float>(position - index);
        output[i] += (static_cast<float>(samples[index]) * (1 - fraction) + next * fraction) / 32768 * volume;
    }
    return static_cast<int>(position) < count;
}

void play(animations::PatSound sound, float pitch, float volume) {
    if (!settings().sound || settings().volume <= 0 || !crash::isAllowed(crash::Sound)) {
        return;
    }
    sound.minPitch *= pitch;
    sound.maxPitch *= pitch;
    sound.volume   *= volume;
    static std::once_flag started;
    std::call_once(started, [] { std::thread(work).detach(); });
    {
        std::scoped_lock lock(gMutex);
        if (gRequests.size() < 4) {
            gRequests.push_back(sound);
        }
    }
    gWake.notify_one();
}

} // namespace patpat::sound
