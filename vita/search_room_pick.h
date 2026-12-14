#pragma once

#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_search_pick_bytes;
extern uint32_t vita_search_pick_skipped;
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
