// SPDX-License-Identifier: MPL-2.0
#include "audio.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace artillery {
namespace {
struct Effect {
    unsigned duration_ms;
    int start_hz, end_hz, gain, noise_weight;
};

Effect effect(EventKind kind) {
    switch (kind) {
    case EventKind::launch: return {180, 250, 80, 4100, 70};
    case EventKind::bounce: return {95, 220, 95, 2200, 20};
    case EventKind::split: return {150, 720, 430, 3000, 15};
    case EventKind::explosion: return {420, 125, 38, 6800, 190};
    case EventKind::damage: return {85, 410, 120, 1900, 95};
    case EventKind::lost_unit: return {300, 390, 85, 3000, 15};
    case EventKind::jump: return {115, 300, 500, 1700, 0};
    case EventKind::turn_started: return {100, 580, 720, 1300, 0};
    case EventKind::match_finished: return {500, 440, 660, 3000, 0};
    }
    return {0, 0, 0, 0, 0};
}

std::int16_t compress(int sample) {
    // Linear until 6 dB below full scale, soft-knee thereafter. Combining
    // several explosive voices cannot wrap or hard-clip the signed output.
    constexpr int threshold = 16000;
    constexpr int headroom = 15000;
    const int sign = sample < 0 ? -1 : 1;
    int magnitude = std::abs(sample);
    if (magnitude > threshold) {
        const auto delta = static_cast<std::int64_t>(magnitude - threshold);
        magnitude = threshold + static_cast<int>(delta * headroom / (delta + headroom));
    }
    return static_cast<std::int16_t>(sign * magnitude);
}
}

AudioMixer::AudioMixer() {
    effects_.resize(9);
    effects_.reserve(9 + 256);
    weapon_slots_.reserve(256);
    // Synthesis is preparation work, never repeated for explosions in-play.
    for (std::size_t i = 0; i < effects_.size(); ++i) {
        const auto spec = effect(static_cast<EventKind>(i));
        const int duration = static_cast<int>(spec.duration_ms * audio_sample_rate / 1000);
        std::uint32_t phase = 0;
        std::uint32_t noise_state = static_cast<std::uint32_t>(i + 1) * 1013904223u;
        auto& samples = effects_[i];
        samples.reserve(duration);
        for (int age = 0; age < duration; ++age) {
            const int remaining = duration - age;
            const int hz = spec.start_hz + (spec.end_hz - spec.start_hz) * age / duration;
            phase += static_cast<std::uint32_t>((static_cast<std::uint64_t>(hz) << 32) / audio_sample_rate);
            const int position = static_cast<int>(phase >> 16);
            const int triangle = 32767 - 2 * std::abs(position - 32768);
            noise_state = noise_state * 1664525u + 1013904223u;
            const int noise = static_cast<int>(noise_state >> 16) - 32768;
            const int waveform = (triangle * (256 - spec.noise_weight) + noise * spec.noise_weight) / 256;
            const int attack = std::min(64, age);
            const int envelope = static_cast<int>(static_cast<std::int64_t>(remaining) * remaining * 1024 /
                (duration * static_cast<std::int64_t>(duration)));
            const int sample = static_cast<int>(static_cast<std::int64_t>(waveform) * spec.gain *
                attack * envelope / (32768ll * 64 * 1024));
            samples.push_back(static_cast<std::int16_t>(sample));
        }
    }
}

void AudioMixer::replace_effect(EventKind kind, std::vector<std::int16_t> samples) {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= 9 || samples.empty() || samples.size() > audio_sample_rate * 30)
        throw std::invalid_argument("invalid external sound effect");
    reset();
    // Preserve relative dynamics with fixed headroom before mixing.
    for (auto& sample : samples) sample = static_cast<std::int16_t>(sample / 4);
    effects_[index] = std::move(samples);
}

void AudioMixer::replace_weapon_effect(EventKind kind, Weapon weapon, std::vector<std::int16_t> samples) {
    if (samples.empty() || samples.size() > audio_sample_rate * 30) throw std::invalid_argument("invalid external sound effect");
    reset();
    for (auto& sample : samples) sample = static_cast<std::int16_t>(sample / 4);
    for (auto& slot : weapon_slots_)
        if (slot[0] == static_cast<int>(kind) && slot[1] == static_cast<int>(weapon)) { effects_[slot[2]] = std::move(samples); return; }
    weapon_slots_.push_back({static_cast<int>(kind), static_cast<int>(weapon), static_cast<int>(effects_.size())});
    effects_.push_back(std::move(samples));
}

int AudioMixer::add_cue(std::vector<std::int16_t> samples) {
    if (samples.empty() || samples.size() > audio_sample_rate * 30 || effects_.size() >= effects_.capacity())
        throw std::invalid_argument("invalid external sound cue");
    reset();
    for (auto& sample : samples) sample = static_cast<std::int16_t>(sample / 4);
    effects_.push_back(std::move(samples));
    return static_cast<int>(effects_.size() - 1);
}

void AudioMixer::start_voice(std::size_t effect, int x) {
    auto slot = std::find_if(voices_.begin(), voices_.end(), [](const Voice& v) { return !v.active; });
    if (slot == voices_.end()) {
        slot = std::min_element(voices_.begin(), voices_.end(), [this](const Voice& a, const Voice& b) {
            return effects_[a.effect].size() - a.cursor < effects_[b.effect].size() - b.cursor;
        });
    }
    *slot = {effect, 0, 32 + 192 * std::clamp(x, 0, world_width) / world_width, true};
}

void AudioMixer::play_cue(int cue, int x) {
    if (cue < 9 || static_cast<std::size_t>(cue) >= effects_.size() || effects_[static_cast<std::size_t>(cue)].empty()) return;
    start_voice(static_cast<std::size_t>(cue), x);
}

void AudioMixer::consume(const std::vector<Event>& events) {
    for (const auto& event : events) {
        auto index = static_cast<std::size_t>(event.kind);
        for (const auto& slot : weapon_slots_)
            if (slot[0] == static_cast<int>(event.kind) && slot[1] == static_cast<int>(event.weapon)) index = static_cast<std::size_t>(slot[2]);
        if (index >= effects_.size() || effects_[index].empty()) continue;
        auto slot = std::find_if(voices_.begin(), voices_.end(),
            [](const Voice& v) { return !v.active; });
        if (slot == voices_.end()) {
            slot = std::min_element(voices_.begin(), voices_.end(), [this](const Voice& a, const Voice& b) {
                return effects_[a.effect].size() - a.cursor < effects_[b.effect].size() - b.cursor;
            });
        }
        const auto x = std::clamp(static_cast<int>(event.position.x), 0, world_width);
        *slot = {index, 0, 32 + 192 * x / world_width, true};
    }
}

void AudioMixer::set_music(std::shared_ptr<MusicSource> music, int gain_percent) {
    music_ = std::move(music);
    music_gain_ = std::clamp(gain_percent, 0, 100) * 256 / 100;
}

void AudioMixer::render(std::int16_t* stereo, std::size_t frames) {
    // Effects first (unchanged without music), then the music bed through the same limiter.
    std::int16_t bed[2 * 1024];
    std::size_t bed_at = 0, bed_len = 0;
    for (std::size_t i = 0; i < frames; ++i) {
        int left = 0, right = 0;
        if (music_) {
            if (bed_at == bed_len) {  // render exactly what this call needs: no skipped frames
                bed_len = std::min<std::size_t>(1024, frames - i);
                music_->render(bed, bed_len);
                bed_at = 0;
            }
            left = bed[2 * bed_at] * music_gain_ / 256;
            right = bed[2 * bed_at + 1] * music_gain_ / 256;
            ++bed_at;
        }
        for (auto& voice : voices_) {
            if (!voice.active) continue;
            const auto& samples = effects_[voice.effect];
            const int sample = samples[voice.cursor++];
            voice.active = voice.cursor < samples.size();
            left += sample * (256 - voice.pan) / 256;
            right += sample * voice.pan / 256;
        }
        stereo[2 * i] = compress(left);
        stereo[2 * i + 1] = compress(right);
    }
}

void AudioMixer::reset() { voices_ = {}; }

std::size_t AudioMixer::active_voices() const {
    return static_cast<std::size_t>(std::count_if(voices_.begin(), voices_.end(),
        [](const Voice& v) { return v.active; }));
}

}
