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
    // A sound used only when the event came from `weapon` (launch, explosion, ...); other weapons keep the default effect.
    void replace_weapon_effect(EventKind kind, Weapon weapon, std::vector<std::int16_t> samples);
    // Cues are sounds the front end triggers from visible state (footsteps, clock ticks); they never touch the simulation.
    int add_cue(std::vector<std::int16_t> samples);
    void play_cue(int cue, int x);
    void consume(const std::vector<Event>& events);
    void render(std::int16_t* stereo, std::size_t frames);
    // Background music mixed under the effects; gain is a percentage of full scale.
    void set_music(std::shared_ptr<MusicSource> music, int gain_percent = 35);
    void reset();
    std::size_t active_voices() const;

private:
    void start_voice(std::size_t effect, int x);
    struct Voice {
        std::size_t effect = 0;
        std::size_t cursor = 0;
        int pan = 0;
        bool active = false;
    };
    std::vector<std::vector<std::int16_t>> effects_;   // 9 default effects, then per-weapon replacements
    std::vector<std::array<int, 3>> weapon_slots_;      // {event kind, weapon, index into effects_}
    std::array<Voice, 16> voices_{};
    std::shared_ptr<MusicSource> music_;
    int music_gain_ = 0;  // 0..256
};

}
