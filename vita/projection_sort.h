#pragma once

#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_projection_sort_fast;
#ifdef __cplusplus
}
#endif

static inline int vita_sort_can_exchange(const X86 *cpu, uint32_t left, uint32_t right)
{
    // Four byte swaps have three taken backedges. A poll inside them
    // can observe the partially swapped entries and the live registers.
    return vita_projection_sort_fast && !g_watch_len && !g_dirty_count &&
        vita_raster_span(cpu, 4) == 4 && vita_raster_range(left, 4) &&
        vita_raster_range(right, 4) && !vita_raster_overlaps(left, 4, right, 4);
}

static inline void vita_sort_exchange(X86 *cpu, uint32_t left, uint32_t right,
                                      uint32_t old_left, uint32_t old_right)
{
    wr32(left, old_right);
    wr32(right, old_left);
    cpu->r[R_EAX] += 4;
    cpu->eflags_zf = 1;
    cpu->backedge_count += 3;
}

static inline int vita_sort_swap_word(X86 *cpu)
{
    const uint32_t left = cpu->r[R_EAX], right = cpu->r[R_ECX];
    if (cpu->r[R_ESI] != 4 || !vita_sort_can_exchange(cpu, left, right))
        return 0;
    const uint32_t a = rd32(left), b = rd32(right);
    vita_sort_exchange(cpu, left, right, a, b);
    cpu->r[R_EBX] = (cpu->r[R_EBX] & 0xffffff00u) | (b >> 24);
    cpu->r[R_EDX] = (cpu->r[R_EDX] & 0xffffff00u) | (a >> 24);
    cpu->r[R_ECX] += 4;
    cpu->r[R_ESI] = 0;
    return 1;
}

static inline int vita_sort_short_swap_word(X86 *cpu)
{
    const uint32_t left = cpu->r[R_EAX], right = left + cpu->r[R_ECX];
    if (cpu->r[R_ESI] != 4 || !vita_sort_can_exchange(cpu, left, right))
        return 0;
    const uint32_t a = rd32(left), b = rd32(right);
    vita_sort_exchange(cpu, left, right, a, b);
    cpu->r[R_EBX] = (cpu->r[R_EBX] & 0xffffff00u) | (a >> 24);
    cpu->r[R_EDX] = (cpu->r[R_EDX] & 0xffffff00u) | (b >> 24);
    cpu->r[R_ESI] = 0;
    return 1;
}

static inline int vita_sort_pivot_swap_word(X86 *cpu)
{
    const uint32_t left = cpu->r[R_EAX], right = left + cpu->r[R_EBP];
    const uint32_t scratch = cpu->r[R_ESP] + 0x1bu;
    if (cpu->r[R_ECX] != 4 || !vita_sort_can_exchange(cpu, left, right) ||
            !vita_raster_range(scratch, 1) || vita_raster_overlaps(left, 4, scratch, 1) ||
            vita_raster_overlaps(right, 4, scratch, 1))
        return 0;
    const uint32_t a = rd32(left), b = rd32(right);
    vita_sort_exchange(cpu, left, right, a, b);
    wr8(scratch, (uint8_t)(b >> 24));
    cpu->r[R_EDX] = b >> 24;
    cpu->r[R_ECX] = 0;
    return 1;
}
