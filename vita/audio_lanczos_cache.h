#pragma once

#include <array>
#include <bit>
#include <cstdint>

bool vita_audio_lanczos_enabled();
void vita_audio_lanczos_select(bool enabled);
void vita_note_cached_audio_block();

// Only used under the mixer's render mutex. Keys keep the exact fraction
// computed by the original mixer, including the sign of zero.
class VitaLanczosCache {
public:
    bool prepare(uint32_t fpscr)
    {
        constexpr uint32_t exception_enables = 0x9f00;
        if (fpscr & exception_enables)
            return false;
        constexpr uint32_t controls = 0x07c00000;
        const uint32_t mode = fpscr & controls;
        if (mode != controls_) {
            if (controls_ != UINT32_MAX) {
                for (auto &entry : entries_)
                    entry.key = UINT32_MAX;
            }
            controls_ = mode;
        }
        return true;
    }

    template<class Kernel>
    const std::array<float, 6> &weights(float fraction, Kernel kernel)
    {
        const uint32_t key = std::bit_cast<uint32_t>(fraction);
        const uint32_t hash = (key ^ (key >> 12) ^ (key >> 21)) * 0x9e3779b1u;
        auto &entry = entries_[hash >> 21];
        if (entry.key != key) {
            for (int tap = -2; tap <= 3; ++tap)
                entry.weight[tap + 2] = kernel(fraction - float(tap));
            entry.key = key;
        }
        return entry.weight;
    }

private:
    struct Entry {
        uint32_t key = UINT32_MAX;
        std::array<float, 6> weight;
    };

    std::array<Entry, 2048> entries_{};
    uint32_t controls_ = UINT32_MAX;
};
