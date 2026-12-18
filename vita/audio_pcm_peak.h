#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

inline double vita_pcm_peak(const uint8_t *pcm, size_t bytes, int bits)
{
    uint32_t maximum = 0;
    if (bits == 8) {
        for (size_t i = 0; i < bytes; ++i) {
            const uint32_t sample = pcm[i];
            const uint32_t magnitude = sample >= 128 ? sample - 128 : 128 - sample;
            maximum = std::max(maximum, magnitude);
        }
        return maximum * (1.0 / 128.0);
    }
    for (size_t i = 0; i < bytes / 2; ++i) {
        const uint32_t sample = pcm[2 * i] | (uint32_t(pcm[2 * i + 1]) << 8);
        const uint32_t magnitude = sample < 0x8000 ? sample : 0x10000 - sample;
        maximum = std::max(maximum, magnitude);
    }
    // The original divides by a power of two, so normalizing before or
    // after taking the maximum produces the same binary64 value.
    return maximum * (1.0 / 32768.0);
}
