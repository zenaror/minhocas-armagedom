#pragma once

#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_search_column_span;
extern int vita_search_column_groups;
extern uint32_t vita_search_column_uniform_iterations;
extern uint32_t vita_search_column_iterations;
#ifdef __cplusplus
}
#endif

// Advance the column copy at 0053fa80 to its original CMP. Only backedges
// proven taken are counted here. The translated branch handles the last edge.
static inline int vita_copy_search_column(X86 *cpu)
{
    if (!__atomic_load_n(&vita_search_column_span, __ATOMIC_RELAXED) || g_watch_len || g_dirty_count)
        return 0;

    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t row = cpu->r[R_EDX];
    const uint32_t shift = cpu->r[R_EBP];
    const uint32_t destination = cpu->r[R_EAX];
    if (!vita_raster_range(sp, 0x4cu) || row > INT32_MAX || shift > INT32_MAX)
        return 0;

    const uint32_t state = rd32(sp + 0x48u);
    if (!vita_raster_range(state, 0x77c4u) ||
            vita_raster_overlaps(state + 0x77c0u, 4u, sp + 0x1cu, 4u))
        return 0;
    const uint32_t height = rd32(state + 0x77c0u);
    if (height > INT32_MAX || shift > height || row > height - shift)
        return 0;

    const uint32_t count = vita_raster_span(cpu, height - shift - row + 1u);
    const uint32_t stride = rd32(sp + 0x18u);
    if (count < 8 || !stride || stride > (UINT32_MAX - 1u) / (count - 1u))
        return 0;
    const uint32_t destination_bytes = stride * (count - 1u) + 1u;

    const uint32_t offset = row & 7u;
    const uint32_t source = rd32(sp + 0x1cu);
    const uint32_t first = source + !offset;
    const uint32_t source_advance = (count - 1u + offset) / 8u + !offset;
    const uint32_t source_bytes = source_advance + 4u - !offset;
    if (source > UINT32_MAX - source_advance ||
            !vita_raster_range(first, source_bytes) ||
            !vita_raster_range(destination, destination_bytes) ||
            vita_raster_overlaps(destination, destination_bytes, first, source_bytes) ||
            vita_raster_overlaps(destination, destination_bytes, sp, 0x4cu) ||
            vita_raster_overlaps(destination, destination_bytes, state + 0x77c0u, 4u) ||
            vita_raster_overlaps(first, source_bytes, sp + 0x1cu, 4u))
        return 0;

    const uint32_t initial_mask = (1u << (shift & 31u)) - 1u;
    const uint8_t column_bit = (uint8_t)cpu->r[R_EBX];
    const uint8_t keep = (uint8_t)~column_bit;
    const int grouped = __atomic_load_n(&vita_search_column_groups, __ATOMIC_RELAXED);
    const uint32_t window_union = initial_mask ? ((initial_mask << 7) | 0x7fu) : 0;
    const uint32_t window_common = initial_mask & (initial_mask << 7);
    uint32_t uniform_iterations = 0;
    uint32_t mask = offset ? cpu->r[R_ESI] : initial_mask;
    const uint8_t *input = RECOMP_GUEST_BASE + first;
    uint8_t *output = RECOMP_GUEST_BASE + destination;
    uint32_t destination_offset = 0;
    uint32_t left = count;
    uint32_t group_length = 8u - offset;
    for (;;) {
        uint32_t bits;
        memcpy(&bits, input, sizeof(bits));
        if (group_length > left)
            group_length = left;
        left -= group_length;
        // At an aligned group, each of the eight masks is the initial
        // contiguous mask shifted by its position. The intersection and
        // union determine all-set and all-clear groups respectively.
        if (grouped && group_length == 8 && ((bits & window_common) || !(bits & window_union))) {
            const uint8_t set = (bits & window_common) ? column_bit : 0;
            uint8_t *pixel = output + destination_offset;
#if defined(__GNUC__)
#pragma GCC unroll 8
#endif
            for (unsigned i = 0; i < 8; ++i) {
                uint8_t *row_pixel = pixel + i * stride;
                *row_pixel = (uint8_t)((*row_pixel & keep) | set);
            }
            destination_offset += 8u * stride;
            mask <<= 8;
            uniform_iterations += 8;
        } else {
            for (uint32_t i = 0; i < group_length; ++i) {
                const uint8_t set = (uint8_t)-(int)((bits & mask) != 0);
                uint8_t *pixel = output + destination_offset;
                *pixel = (uint8_t)((*pixel & keep) | (set & column_bit));
                mask <<= 1;
                destination_offset += stride;
            }
        }
        if (!left)
            break;
        ++input;
        mask = initial_mask;
        group_length = 8u;
    }

    wr32(sp + 0x1cu, source + source_advance);
    cpu->r[R_EAX] = destination + count * stride;
    cpu->r[R_ECX] = height - shift;
    cpu->r[R_EDX] = row + count;
    cpu->r[R_ESI] = mask;
    cpu->backedge_count += count - 1u;
    __atomic_fetch_add(&vita_search_column_iterations, count, __ATOMIC_RELAXED);
    if (uniform_iterations)
        __atomic_fetch_add(&vita_search_column_uniform_iterations, uniform_iterations, __ATOMIC_RELAXED);
    return 1;
}
