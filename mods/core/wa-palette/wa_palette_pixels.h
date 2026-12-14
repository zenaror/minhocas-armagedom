#pragma once

#include <stdint.h>
#include <string.h>

static inline uint32_t wa_palette_load32(const void *address)
{
    uint32_t value;
    memcpy(&value, address, sizeof value);
    return value;
}

static inline uint32_t wa_palette_pixels(const uint8_t *source, uint8_t *destination,
                                         const uint8_t *palette, uint32_t count)
{
    uint32_t color = 0;
    for (uint32_t pixel = 0; pixel < count; ++pixel) {
        color = wa_palette_load32(palette + source[pixel] * 4u);
        memcpy(destination + pixel * 4u, &color, sizeof color);
    }
    return color;
}
