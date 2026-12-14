#pragma once

#include <bit>
#include <cstdint>

template <unsigned SampleBytes>
inline int32_t decode_vita_sample(const uint8_t *source)
{
    if constexpr (SampleBytes == 1) {
        return int32_t(source[0]) - 128;
    } else {
        const uint16_t raw = source[0] | (uint16_t(source[1]) << 8);
        return std::bit_cast<int16_t>(raw);
    }
}

template <unsigned Channels, unsigned SampleBytes>
inline void decode_vita_pan(const uint8_t *source, uint32_t frames, float left_gain,
                            float right_gain, float *left, float *right)
{
    // DirectSound's nonzero pan gains are normal even after this power-of-two scale.
    constexpr float normalize = SampleBytes == 1 ? (1.0f / 128.0f) : (1.0f / 32768.0f);
    const float left_scale = left_gain * normalize;
    const float right_scale = right_gain * normalize;
    for (uint32_t i = 0; i < frames; ++i) {
        const float first = decode_vita_sample<SampleBytes>(source);
        const float second = Channels == 1 ? first : decode_vita_sample<SampleBytes>(source + SampleBytes);
        left[i] = first * left_scale;
        right[i] = second * right_scale;
        source += Channels * SampleBytes;
    }
}

inline void decode_vita_pan(const uint8_t *source, uint32_t frames, int bits, int channels,
                            float left_gain, float right_gain, float *left, float *right)
{
    if (bits == 8) {
        if (channels == 1)
            decode_vita_pan<1, 1>(source, frames, left_gain, right_gain, left, right);
        else
            decode_vita_pan<2, 1>(source, frames, left_gain, right_gain, left, right);
    } else if (channels == 1) {
        decode_vita_pan<1, 2>(source, frames, left_gain, right_gain, left, right);
    } else {
        decode_vita_pan<2, 2>(source, frames, left_gain, right_gain, left, right);
    }
}
