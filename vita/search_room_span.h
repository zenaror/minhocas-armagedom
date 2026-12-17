#pragma once

#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_search_room_span;
extern uint32_t vita_search_room_iterations;
extern uint32_t vita_search_room_boundary_groups;
#ifdef __cplusplus
}
#endif

// For eight aligned width-29 windows with no shared obstacle, a set bit
// on the left blocks a prefix and a set bit on the right blocks a suffix.
// The right boundary extends into the fifth byte.
static inline uint32_t vita_search_room_open_29(uint32_t word, uint8_t tail, uint8_t *output)
{
    const uint32_t left = word & 0x7fu;
    const uint32_t right = ((word >> 29u) | ((uint32_t)tail << 3u)) & 0x7fu;
    const uint32_t first = left ? 32u - __builtin_clz(left) : 0u;
    const uint32_t end = 1u + __builtin_ctz(right | 0x80u);
    const uint32_t count = end > first ? end - first : 0;
    *output = (uint8_t)(((1u << count) - 1u) << first);
    return count;
}

// Advance 0053fb20 to the final CMP. Carry the byte in guest order when
// a partial group or an unqualified width takes the per-bit path.
static inline int vita_build_search_room_bits(X86 *cpu, int crate_landing)
{
    const int mode = crate_landing ? 3 :
        __atomic_load_n(&vita_search_room_span, __ATOMIC_RELAXED);
    if (!mode || g_watch_len || g_dirty_count)
        return 0;

    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t row = cpu->r[R_EDX];
    const uint32_t cursor = cpu->r[R_EDI];
    if (!vita_raster_range(sp, 0x5cu) || row > INT32_MAX)
        return 0;
    const uint32_t limit = rd32(sp + 0x20u);
    if (limit >= INT32_MAX || row > limit)
        return 0;
    const uint32_t count = vita_raster_span(cpu, limit - row + 1u);
    if (count < 8)
        return 0;

    const uint32_t offset = row & 7u;
    const uint32_t first = cursor + !offset;
    const uint32_t advance = (offset + count - 1u) / 8u;
    const uint32_t bytes = advance + 5u; // last word plus the following byte
    if (cursor > UINT32_MAX - !offset || !vita_raster_range(first, bytes) ||
            vita_raster_overlaps(first, bytes, sp, 0x5cu))
        return 0;

    const uint32_t width = rd32(sp + 0x58u) & 31u;
    const uint32_t initial_mask = (1u << width) - 1u;
    const int use_boundaries = mode == 3 && width == 29;
    uint32_t boundary_groups = 0;
    uint32_t found = rd32(sp + 0x14u);
    uint32_t mask = offset ? cpu->r[R_ESI] : initial_mask;
    uint8_t carry = offset ? rd8(sp + 0x12u) : 0;
    uint8_t bit = offset ? (uint8_t)cpu->r[R_EBX] : 1;
    uint8_t last_carry = 0;
    uint8_t *buffer = RECOMP_GUEST_BASE + first;
    uint32_t left = count;
    uint32_t group_length = 8u - offset;
    for (;;) {
        uint32_t word;
        memcpy(&word, buffer, sizeof word);
        const uint32_t upper = word & 0xffffff00u;
        const uint8_t tail = buffer[4];
        uint8_t current = (uint8_t)word;
        if (group_length > left)
            group_length = left;
        left -= group_length;
        // For a full group the bit and mask start at position zero. The
        // eight windows share bits 7 through the end of the initial mask.
        // If any of those bits is set, all eight positions are blocked.
        // If the mask or source is empty, all eight are open. Writes to
        // earlier positions do not affect any subsequent window.
        const uint32_t shared_obstacle = word & (mask & 0xffffff80u);
        const int uniform = shared_obstacle || !mask || !(word | tail);
        if (group_length == 8 && (uniform || use_boundaries)) {
            if (uniform) {
                current = shared_obstacle ? 0 : UINT8_MAX;
                found += shared_obstacle ? 0 : 8;
            } else {
                found += vita_search_room_open_29(word, tail, &current);
                ++boundary_groups;
            }
            last_carry = (uint8_t)(mask >> 25);
            carry = (uint8_t)(mask >> 24);
            mask <<= 8;
            bit = 0;
        } else {
            for (uint32_t i = 0; i < group_length; ++i) {
                const unsigned open = (((upper | current) & mask) | (tail & carry)) == 0;
                current = (uint8_t)((current & (uint8_t)~bit) | ((uint8_t)-(int)open & bit));
                found += open;
                last_carry = carry;
                carry = (uint8_t)((carry << 1u) | (mask >> 31u));
                mask <<= 1;
                bit <<= 1;
            }
        }
        *buffer = current;
        if (!left)
            break;
        ++buffer;
        mask = initial_mask;
        carry = 0;
        bit = 1;
        group_length = 8;
    }

    wr32(sp + 0x14u, found);
    cpu->r[R_EAX] = (cpu->r[R_EAX] & 0xffffff00u) | (uint8_t)(last_carry << 1u);
    cpu->r[R_EBX] = (cpu->r[R_EBX] & 0xffffff00u) | bit;
    cpu->r[R_ECX] = carry;
    cpu->r[R_EDX] = row + count;
    cpu->r[R_ESI] = mask;
    cpu->r[R_EDI] = first + advance;
    cpu->backedge_count += count - 1u;
    __atomic_fetch_add(&vita_search_room_iterations, count, __ATOMIC_RELAXED);
    if (boundary_groups)
        __atomic_fetch_add(&vita_search_room_boundary_groups, boundary_groups, __ATOMIC_RELAXED);
    return 1;
}
