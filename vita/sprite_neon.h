#pragma once

#include <arm_neon.h>
#include <stdint.h>

// The caller has admitted ordinary guest RAM, with disjoint source and
// destination and no write observers until the translated poll boundary.
static inline void vita_copy_keyed_pixels(uint8_t *dst, const uint8_t *src,
    uint32_t count, uint8_t key)
{
    const uint8x16_t transparent = vdupq_n_u8(key);
    uint32_t i = 0;
    for (; count - i >= 16; i += 16) {
        const uint8x16_t indices = vld1q_u8(src + i);
        const uint8x16_t mask = vceqq_u8(indices, transparent);
        const uint8x16_t original = vld1q_u8(dst + i);
        vst1q_u8(dst + i, vbslq_u8(mask, original, indices));
    }
    for (; i < count; ++i) {
        if (src[i] != key)
            dst[i] = src[i];
    }
}

// The admitted rows have disjoint source/destination ranges and no observer
// before the original poll. Interleave two rows without changing their bytes.
__attribute__((noinline, noclone)) static void vita_copy_keyed_row_pairs(uint8_t *dst, const uint8_t *src, uint32_t width,
                                                       uint32_t rows, uint32_t dp, uint32_t sp, uint8_t key)
{
    const uint8x16_t transparent = vdupq_n_u8(key);
    const uint32_t vector_width = width & ~15u;
    for (; rows >= 2; rows -= 2, src += 2 * sp, dst += 2 * dp) {
        const uint8_t *src2 = src + sp;
        uint8_t *dst2 = dst + dp;
        for (uint32_t x = 0; x < vector_width; x += 16) {
            const uint8x16_t a = vld1q_u8(src + x), b = vld1q_u8(src2 + x);
            const uint8x16_t mask_a = vceqq_u8(a, transparent), mask_b = vceqq_u8(b, transparent);
            const uint8x16_t orig_a = vld1q_u8(dst + x), orig_b = vld1q_u8(dst2 + x);
            const uint8x16_t out_a = vbslq_u8(mask_a, orig_a, a), out_b = vbslq_u8(mask_b, orig_b, b);
            vst1q_u8(dst + x, out_a);
            vst1q_u8(dst2 + x, out_b);
        }
        for (uint32_t x = vector_width; x < width; ++x) {
            if (src[x] != key)
                dst[x] = src[x];
            if (src2[x] != key)
                dst2[x] = src2[x];
        }
    }
    if (rows)
        vita_copy_keyed_pixels(dst, src, width, key);
}
