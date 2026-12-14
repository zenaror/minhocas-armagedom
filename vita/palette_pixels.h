#pragma once

#include "../mods/core/wa-palette/wa_palette_pixels.h"

// GCC's SLP pass packs these scalar table lookups through a temporary on
// ARMv7. Keep the independent loads and stores in core registers instead.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((noinline, unused, optimize("no-tree-slp-vectorize")))
#else
__attribute__((unused))
#endif
static uint32_t vita_palette_pixels(const uint8_t *source, uint8_t *destination,
                                    const uint8_t *palette, uint32_t count)
{
    uint32_t pixel = 0;
    uint32_t last = 0;
    for (; count - pixel >= 4; pixel += 4) {
        const uint32_t first = wa_palette_load32(palette + source[pixel] * 4u);
        const uint32_t second = wa_palette_load32(palette + source[pixel + 1] * 4u);
        const uint32_t third = wa_palette_load32(palette + source[pixel + 2] * 4u);
        last = wa_palette_load32(palette + source[pixel + 3] * 4u);
        memcpy(destination + pixel * 4u, &first, sizeof first);
        memcpy(destination + (pixel + 1) * 4u, &second, sizeof second);
        memcpy(destination + (pixel + 2) * 4u, &third, sizeof third);
        memcpy(destination + (pixel + 3) * 4u, &last, sizeof last);
    }
    if (pixel < count)
        last = wa_palette_pixels(source + pixel, destination + pixel * 4u, palette, count - pixel);
    return last;
}
