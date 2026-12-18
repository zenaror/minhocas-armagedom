#pragma once

#include <stdint.h>
#include <string.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_opaque_copy64_mode;
extern int vita_opaque_copy64_probe;
uint64_t vita_opaque_copy64_begin(void);
void vita_opaque_copy64_end(uint64_t start, uint32_t rows);
#ifdef __cplusplus
}
#endif

// Exactly 64 bytes, with byte alignment. Row admission already requires
// normal guest RAM and disjoint source and destination spans.
static inline void vita_copy_opaque_64(uint8_t *dst, const uint8_t *src)
{
#if defined(__ARM_NEON)
    const uint8x16x2_t first = vld1q_u8_x2(src);
    const uint8x16x2_t last = vld1q_u8_x2(src + 32);
    vst1q_u8_x2(dst, first);
    vst1q_u8_x2(dst + 32, last);
#else
    memcpy(dst, src, 64);
#endif
}
