#pragma once

#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_search_pick_bytes;
extern uint32_t vita_search_pick_skipped;
extern int vita_search_exclusion_bytes;
extern uint32_t vita_search_exclusion_skipped;
#ifdef __cplusplus
}
#endif

static inline uint32_t vita_search_pick_bit_count(uint32_t bits)
{
    bits -= (bits >> 1u) & 0x55555555u;
    bits = (bits & 0x33333333u) + ((bits >> 2u) & 0x33333333u);
    bits = (bits + (bits >> 4u)) & 0x0f0f0f0fu;
    return (bits * 0x01010101u) >> 24u;
}

// 0053fe54 walks set bits until EDX would become negative. Skip only whole
// bytes before that position and leave the original CMP and backedge in place.
static inline int vita_skip_search_pick_bytes(X86 *cpu)
{
    if (!vita_search_pick_bytes || g_watch_len || g_dirty_count)
        return 0;
    const uint32_t x = cpu->r[R_EAX], limit = cpu->r[R_EBP], cursor = cpu->r[R_ESI];
    uint32_t rank = cpu->r[R_EDX];
    if ((x & 7u) || x > limit || limit >= INT32_MAX || rank > INT32_MAX || cursor == UINT32_MAX)
        return 0;

    const uint32_t bytes = vita_raster_span(cpu, limit - x + 1u) / 8u;
    const uint32_t first = cursor + 1u;
    if (!bytes || !vita_raster_range(first, bytes))
        return 0;

    const uint8_t *row = RECOMP_GUEST_BASE + first;
    uint32_t skipped = 0;
    while (bytes - skipped >= sizeof(uint32_t)) {
        uint32_t word;
        memcpy(&word, row + skipped, sizeof word);
        const uint32_t set = vita_search_pick_bit_count(word);
        if (set > rank)
            break;
        rank -= set;
        skipped += sizeof word;
    }
    while (skipped < bytes) {
        const uint32_t set = vita_search_pick_bit_count(row[skipped]);
        if (set > rank)
            break;
        rank -= set;
        ++skipped;
    }
    if (!skipped)
        return 0;

    const uint32_t iterations = skipped * 8u;
    cpu->r[R_EAX] = x + iterations;
    cpu->r[R_EDX] = rank;
    cpu->r[R_ESI] = cursor + skipped;
    cpu->r[R_EBX] &= 0xffffff00u;
    cpu->backedge_count += iterations - 1u;
    __atomic_fetch_add(&vita_search_pick_skipped, iterations, __ATOMIC_RELAXED);
    return 1;
}

// 0053fd11 and 0053fd44 walk the mask backward. Stay within complete bytes
// before the edge or next poll. The clearing loop must retain its saved EDX.
static inline unsigned vita_skip_search_exclusion_bytes(X86 *cpu, int clearing, int mode)
{
    const int clear_occupied = clearing && mode == 2;
    const uint32_t x = cpu->r[R_EDI], left = cpu->r[R_EDX], cursor = cpu->r[R_ESI];
    const uint32_t sp = cpu->r[R_ESP];
    if ((uint8_t)cpu->r[R_EBX] != 0x80 || x < 8 || x > INT32_MAX ||
            left < 8 || left > INT32_MAX || cpu->backedge_count >= 4088 ||
            g_watch_len || g_dirty_count || !vita_raster_range(sp, 0x70))
        return 0;
    const uint32_t right = rd32(sp + 0x20);
    if (right > INT32_MAX || x >= right)
        return 0;

    uint32_t cap = x;
    if (cap > left)
        cap = left;
    // Keep one iteration in the original loop to deliver its backedge.
    const uint32_t capacity = (vita_raster_span(cpu, cap + 1u) - 1u) / 8u;
    if (!capacity || cursor < capacity - 1)
        return 0;

    const uint32_t first = cursor - (capacity - 1);
    const uint32_t saved = sp + 0x6c;
    if (!vita_raster_range(first, capacity) ||
            (clearing && vita_raster_overlaps(first, capacity, saved, sizeof(uint32_t))))
        return 0;
    if (clear_occupied && (vita_raster_overlaps(first, capacity, sp, 0x70) || rd32(saved) != left))
        return 0;

    uint32_t bytes = 0;
    uint32_t cleared = 0;
    uint8_t last = 0;
    if (clear_occupied) {
        // EDX stays nonnegative throughout these bytes, so an empty bit cannot exit early.
        // Each occupied bit is cleared before the next load in the guest loop.
        for (; bytes < capacity; ++bytes) {
            last = rd8(cursor - bytes);
            cleared += vita_search_pick_bit_count(last);
            if (last)
                wr8(cursor - bytes, 0);
        }
    } else {
        while (bytes < capacity && rd8(cursor - bytes) == 0)
            ++bytes;
    }
    if (!bytes)
        return 0;

    const uint32_t processed = bytes * 8u;
    cpu->r[R_EAX] = (cpu->r[R_EAX] & 0xffffff00u) | (last & 1u);
    if (clearing)
        cpu->r[R_ECX] -= cleared;
    else
        cpu->r[R_ECX] &= 0xffffff00u;
    cpu->r[R_EDX] = left - processed;
    cpu->r[R_EDI] = x - processed;
    cpu->r[R_ESI] = cursor - bytes;
    (void)shr8_f(cpu, 1, 1);
    if (clearing)
        wr32(saved, cpu->r[R_EDX]);
    cpu->backedge_count += processed;
    __atomic_fetch_add(&vita_search_exclusion_skipped, processed, __ATOMIC_RELAXED);
    return processed;
}
