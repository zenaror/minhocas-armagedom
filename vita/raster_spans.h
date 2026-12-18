#pragma once

#include "x86.h"
#include "sprite_work.h"
#if defined(__ARM_NEON)
#include "sprite_neon.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_sprite_spans;
extern int vita_sprite_layout;
extern int vita_sprite_neon;
void vita_record_sprite_span(uint32_t src, uint32_t dst, uint32_t count, uint32_t key);
#ifdef __cplusplus
}
#endif

static inline int vita_raster_range(uint32_t address, uint32_t size)
{
    return address >= GUEST_NULL_LIMIT && address < GUEST_SIZE && size <= GUEST_SIZE - address;
}

static inline int vita_raster_overlaps(uint32_t a, uint32_t size_a, uint32_t b, uint32_t size_b)
{
    return a < b + size_b && b < a + size_a;
}

static inline uint32_t vita_raster_span(const X86 *cpu, uint32_t remaining)
{
    const uint32_t until_poll = cpu->backedge_count < 4096u ? 4096u - cpu->backedge_count : 0;
    return remaining < until_poll ? remaining : until_poll;
}

static inline int vita_copy_sprite_span(X86 *cpu)
{
    if (!vita_sprite_spans || g_watch_len || g_dirty_count ||
        cpu->r[R_EBP] > UINT32_MAX - 0x1cu || cpu->r[R_ESP] > UINT32_MAX - 0x18u)
        return 0;
    const uint32_t width_addr = cpu->r[R_EBP] + 0x1cu;
    const uint32_t key_addr = cpu->r[R_ESP] + 0x18u;
    if (!vita_raster_range(width_addr, 4) || !vita_raster_range(key_addr, 4))
        return 0;
    const uint32_t width = rd32(width_addr);
    const uint32_t position = cpu->r[R_EAX];
    if (width > INT32_MAX || position >= width || cpu->r[R_EDI] > UINT32_MAX - position)
        return 0;
    const uint32_t count = vita_raster_span(cpu, width - position);
    if (count < 2)
        return 0;

    const uint32_t src = cpu->r[R_EDX];
    const uint32_t dst = cpu->r[R_EDI] + position;
    if (!vita_raster_range(src, count) || !vita_raster_range(dst, count) ||
        vita_raster_overlaps(src, count, dst, count) ||
        vita_raster_overlaps(width_addr, 4, dst, count) ||
        vita_raster_overlaps(key_addr, 4, dst, count))
        return 0;

    const uint32_t key = rd32(key_addr);
    const uint8_t *source = RECOMP_GUEST_BASE + src;
    uint8_t *destination = RECOMP_GUEST_BASE + dst;
    if (vita_sprite_layout)
        vita_record_sprite_span(src, dst, count, key);
    if (vita_sprite_work_enabled)
        vita_record_sprite_work(vita_sprite_keyed_span, count, 1);
    // The original compares each zero-extended index with the entire key.
    if (key > UINT8_MAX) {
        memcpy(destination, source, count);
#if defined(__ARM_NEON)
    } else if (vita_sprite_neon && count >= 32) {
        vita_copy_keyed_pixels(destination, source, count, (uint8_t)key);
#endif
    } else {
        uint32_t i = 0;
        if (count >= 16) {
            for (; count - i >= 4; i += 4) {
                if (source[i] != key)
                    destination[i] = source[i];
                if (source[i + 1] != key)
                    destination[i + 1] = source[i + 1];
                if (source[i + 2] != key)
                    destination[i + 2] = source[i + 2];
                if (source[i + 3] != key)
                    destination[i + 3] = source[i + 3];
            }
        }
        for (; i < count; ++i) {
            if (source[i] != key)
                destination[i] = source[i];
        }
    }
    const uint32_t last = source[count - 1];
    cpu->r[R_ECX] = (cpu->r[R_ECX] & 0xffffff00u) | last;
    cpu->r[R_EBX] = width;
    cpu->r[R_EAX] += count;
    cpu->r[R_EDX] += count;
    cpu->eflags_zf = last == key;
    // The original CMP/JL still produces OF/SF and accounts for the final edge.
    cpu->backedge_count += count - 1;
    return 1;
}
