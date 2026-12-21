// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "audio.hpp"
#include <memory>

namespace artillery {

// Optional PC adapter. Native Vita adapter will use the same fixed-size PCM
// blocks via its own queue and AudioOut device.
class PcAudio {
public:
    explicit PcAudio(bool requested);
    ~PcAudio();
    PcAudio(const PcAudio&) = delete;
    PcAudio& operator=(const PcAudio&) = delete;
    void replace_effect(EventKind kind, std::vector<std::int16_t> samples);
    void tick(const std::vector<Event>& events);
    void reset();
    bool enabled() const;
    unsigned blocks() const { return blocks_; }
    unsigned drops() const { return drops_; }

private:
    struct Device;
    std::unique_ptr<Device> device_;
    AudioMixer mixer_;
    std::array<std::int16_t, audio_frames_per_tick * 2> pcm_{};
    unsigned blocks_ = 0, drops_ = 0;
};
}
