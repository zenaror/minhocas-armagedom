// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"
#include "music.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace artillery {

constexpr unsigned audio_sample_rate = 48000;
constexpr unsigned audio_frames_per_tick = audio_sample_rate / 60;

// Procedural sound effects driven only by published simulation events.
// The mixer generates original mono effects at construction, then uses
// preallocated voices and a fixed PCM block at playback time.
class AudioMixer {
public:
    AudioMixer();
    void replace_effect(EventKind kind, std::vector<std::int16_t> samples);
    void consume(const std::vector<Event>& events);
    void render(std::int16_t* stereo, std::size_t frames);
    // Background music mixed under the effects; gain is a percentage of full scale.
    void set_music(std::shared_ptr<MusicSource> music, int gain_percent = 35);
    void reset();
    std::size_t active_voices() const;

private:
    struct Voice {
        std::size_t effect = 0;
        std::size_t cursor = 0;
        int pan = 0;
        bool active = false;
    };
    std::array<std::vector<std::int16_t>, 9> effects_;
    std::array<Voice, 16> voices_{};
    std::shared_ptr<MusicSource> music_;
    int music_gain_ = 0;  // 0..256
};

}
