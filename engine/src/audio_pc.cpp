// SPDX-License-Identifier: MPL-2.0
#include "audio_pc.hpp"
#include <iostream>
#include <utility>

#ifdef ARTILLERY_HAVE_SDL3_AUDIO
#include <SDL3/SDL.h>
#endif

namespace artillery {
struct PcAudio::Device {
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    SDL_AudioStream* stream = nullptr;
    bool initialized = false;
    ~Device() {
        if (stream) SDL_DestroyAudioStream(stream);
        if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
#endif
};

PcAudio::PcAudio(bool requested) {
    if (!requested) return;
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    auto device = std::make_unique<Device>();
    device->initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (device->initialized) {
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_S16;
        spec.channels = 2;
        spec.freq = audio_sample_rate;
        device->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (device->stream && SDL_ResumeAudioStreamDevice(device->stream)) {
            device_ = std::move(device);
            return;
        }
    }
    std::cerr << "Audio unavailable: " << SDL_GetError() << '\n';
#else
    std::cerr << "Audio unavailable: build with SDL3 for PC playback\n";
#endif
}

PcAudio::~PcAudio() = default;
bool PcAudio::enabled() const { return device_ != nullptr; }

void PcAudio::replace_effect(EventKind kind, std::vector<std::int16_t> samples) {
    mixer_.replace_effect(kind, std::move(samples));
}

void PcAudio::tick(const std::vector<Event>& events) {
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    if (!device_) return;
    mixer_.consume(events);
    mixer_.render(pcm_.data(), audio_frames_per_tick);
    // Never block simulation on a full device queue. Keep a bounded latency
    // budget and count missed submissions rather than retaining stale audio.
    const auto queued = SDL_GetAudioStreamQueued(device_->stream);
    if (queued < 0 || queued >= static_cast<int>(pcm_.size() * sizeof(std::int16_t) * 8) ||
        !SDL_PutAudioStreamData(device_->stream, pcm_.data(), static_cast<int>(pcm_.size() * sizeof(std::int16_t)))) {
        ++drops_;
    } else {
        ++blocks_;
    }
#else
    (void)events;
#endif
}

void PcAudio::reset() {
    mixer_.reset();
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    if (device_) SDL_ClearAudioStream(device_->stream);
#endif
}
}
