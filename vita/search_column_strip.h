#pragma once

#include "search_column_span.h"
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_search_column_strip;
extern uint32_t vita_search_column_strip_iterations;
extern uint32_t vita_search_column_strip_count;
extern int vita_search_column_strip_diagnostic;
enum VitaStripGuard {
    vita_strip_span_off, vita_strip_observed, vita_strip_stack, vita_strip_cursor,
    vita_strip_state, vita_strip_geometry, vita_strip_byte_limit, vita_strip_poll_limit,
    vita_strip_range, vita_strip_source_alias, vita_strip_metadata_alias,
    vita_strip_accepted, vita_strip_guard_count
};
void vita_record_column_strip_guard(const X86 *cpu, enum VitaStripGuard reason);

static inline int vita_column_strip_reject(const X86 *cpu, enum VitaStripGuard reason)
{
    if (vita_search_column_strip_diagnostic)
        vita_record_column_strip_guard(cpu, reason);
    return 0;
}
#ifdef __cplusplus
}
#endif

// For eight width-24 windows, bits 7 through 23 block the whole group.
// Otherwise the highest bit on the left blocks a prefix and the lowest
// bit on the right blocks a suffix. Bit 31 is outside all eight windows.
static inline uint32_t vita_collision_windows_24(uint32_t bits)
{
    if (bits & 0x00ffff80u)
        return UINT8_MAX;
    const uint32_t left = bits & 0x7fu;
    const uint32_t right = (bits >> 24u) & 0x7fu;
    if (!(left | right))
        return 0;
    const unsigned end = left ? 32u - __builtin_clz(left) : 0u;
    const unsigned start = 1u + __builtin_ctz(right | 0x80u);
    return ((1u << end) - 1u) | ((UINT8_MAX << start) & UINT8_MAX);
}

static inline void vita_write_collision_strip_mode(uint8_t *dst, uint32_t dst_pitch,
    const uint8_t *src, uint32_t src_pitch, uint32_t rows, uint32_t columns,
    uint32_t first_bit, uint32_t base_mask, int window_boundaries)
{
    const uint32_t common = base_mask & (base_mask << 7);
    const uint32_t possible = base_mask ? ((base_mask << 7) | 0x7fu) : 0;
    const uint8_t keep = (uint8_t)~(((1u << columns) - 1u) << first_bit);
#if defined(__ARM_NEON)
    static const uint8_t lane_bits[8] = {1, 2, 4, 8, 16, 32, 64, 128};
    const uint8x8_t lane = vld1_u8(lane_bits);
#endif
    for (uint32_t row = 0; row < rows; row += 8) {
        const uint32_t length = rows - row < 8 ? rows - row : 8;
        uint8_t output[8] = {0};
#if defined(__ARM_NEON)
        uint8x8_t packed = vdup_n_u8(0);
#endif
        for (uint32_t column = 0; column < columns; ++column) {
            uint32_t bits;
            memcpy(&bits, src + column * src_pitch + row / 8, sizeof(bits));
            const uint8_t destination_bit = (uint8_t)(1u << (first_bit + column));
            uint32_t occupied = 0;
            if (window_boundaries && length == 8 && base_mask == 0xffffffu) {
                occupied = vita_collision_windows_24(bits);
            } else if (length == 8 && (bits & common)) {
                occupied = UINT8_MAX;
            } else if (bits & possible) {
                for (uint32_t i = 0; i < length; ++i) {
                    if (bits & (base_mask << i))
                        occupied |= 1u << i;
                }
            }
#if defined(__ARM_NEON)
            const uint8x8_t mask = vtst_u8(lane, vdup_n_u8((uint8_t)occupied));
            packed = vorr_u8(packed, vand_u8(mask, vdup_n_u8(destination_bit)));
#else
            for (uint32_t i = 0; i < length; ++i)
                output[i] |= occupied & (1u << i) ? destination_bit : 0;
#endif
        }
#if defined(__ARM_NEON)
        vst1_u8(output, packed);
#endif
        for (uint32_t i = 0; i < length; ++i) {
            uint8_t *pixel = dst + (row + i) * dst_pitch;
            *pixel = (uint8_t)((*pixel & keep) | output[i]);
        }
    }
}

static inline void vita_write_collision_strip(uint8_t *dst, uint32_t dst_pitch,
    const uint8_t *src, uint32_t src_pitch, uint32_t rows, uint32_t columns,
    uint32_t first_bit, uint32_t base_mask)
{
    vita_write_collision_strip_mode(dst, dst_pitch, src, src_pitch, rows, columns,
        first_bit, base_mask, 0);
}

// Advance consecutive columns in a single destination byte to 0053fabd.
// Leave the original outer edge in place and finish before any guest poll.
static inline int vita_copy_search_column_strip(X86 *cpu)
{
    if (!__atomic_load_n(&vita_search_column_strip, __ATOMIC_RELAXED))
        return 0;
    if (!__atomic_load_n(&vita_search_column_span, __ATOMIC_RELAXED))
        return vita_column_strip_reject(cpu, vita_strip_span_off);
    if (g_watch_len || g_dirty_count)
        return vita_column_strip_reject(cpu, vita_strip_observed);

    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t column = cpu->r[R_EDI];
    if (!vita_raster_range(sp, 0x58u))
        return vita_column_strip_reject(cpu, vita_strip_stack);
    if (cpu->r[R_EBP] != rd32(sp + 0x30u))
        return vita_column_strip_reject(cpu, vita_strip_cursor);
    const uint32_t state = rd32(sp + 0x48u);
    if (!vita_raster_range(state, 0x77c4u) || vita_raster_overlaps(state, 0x77c4u, sp, 0x58u))
        return vita_column_strip_reject(cpu, vita_strip_state);

    const uint32_t height = rd32(state + 0x77c0u);
    const uint32_t width = rd32(state + 0x5e0u);
    const uint32_t shift = rd32(sp + 0x54u);
    if (height >= INT32_MAX || shift > height || width > INT32_MAX || column >= width)
        return vita_column_strip_reject(cpu, vita_strip_geometry);

    const uint32_t rows = height - shift + 1u;
    const uint32_t first_bit = column & 7u;
    uint32_t count = width - column;
    if (count > 8u - first_bit)
        count = 8u - first_bit;
    if (count < 4u)
        return vita_column_strip_reject(cpu, vita_strip_byte_limit);
    if (count > 5u)
        count = 5u;
    const uint32_t before_poll = vita_raster_span(cpu, 4096u) / rows;
    if (count > before_poll)
        count = before_poll;
    if (count < 4u)
        return vita_column_strip_reject(cpu, vita_strip_poll_limit);

    const uint32_t dst_pitch = rd32(sp + 0x18u);
    const uint32_t src_pitch = rd32(sp + 0x14u);
    const uint32_t used_source = (rows - 1u) / 8u + 4u;
    const uint64_t src = (uint64_t)cpu->r[R_EBP] + 1u;
    const uint64_t dst = (uint64_t)rd32(sp + 0x2cu) + column / 8u;
    const uint64_t src_bytes = (uint64_t)(count - 1u) * src_pitch + used_source;
    const uint64_t dst_bytes = (uint64_t)(rows - 1u) * dst_pitch + 1u;
    // Adjacent columns can share the final read-only word. The union
    // of their reads must be valid and disjoint from every destination.
    if (!src_pitch || !dst_pitch || src >= GUEST_SIZE || dst >= GUEST_SIZE ||
            src_bytes > GUEST_SIZE || dst_bytes > GUEST_SIZE ||
            !vita_raster_range((uint32_t)src, (uint32_t)src_bytes) ||
            !vita_raster_range((uint32_t)dst, (uint32_t)dst_bytes))
        return vita_column_strip_reject(cpu, vita_strip_range);
    if (vita_raster_overlaps((uint32_t)src, (uint32_t)src_bytes, (uint32_t)dst, (uint32_t)dst_bytes))
        return vita_column_strip_reject(cpu, vita_strip_source_alias);
    if (vita_raster_overlaps((uint32_t)src, (uint32_t)src_bytes, sp, 0x58u) ||
            vita_raster_overlaps((uint32_t)dst, (uint32_t)dst_bytes, sp, 0x58u) ||
            vita_raster_overlaps((uint32_t)dst, (uint32_t)dst_bytes, state, 0x77c4u))
        return vita_column_strip_reject(cpu, vita_strip_metadata_alias);

    if (vita_search_column_strip_diagnostic)
        vita_record_column_strip_guard(cpu, vita_strip_accepted);

    const uint32_t base_mask = (1u << (shift & 31u)) - 1u;
    vita_write_collision_strip(RECOMP_GUEST_BASE + (uint32_t)dst, dst_pitch,
        RECOMP_GUEST_BASE + (uint32_t)src, src_pitch, rows, count, first_bit, base_mask);

    const uint32_t last_src = (uint32_t)src + (count - 1u) * src_pitch;
    const uint32_t last_column = column + count - 1u;
    wr32(sp + 0x30u, last_src - 1u);
    wr32(sp + 0x1cu, last_src + (rows - 1u) / 8u);
    cpu->r[R_EAX] = (uint32_t)dst + rows * dst_pitch;
    cpu->r[R_ECX] = rows - 1u;
    cpu->r[R_EDX] = rows;
    cpu->r[R_EBX] = (cpu->r[R_EBX] & 0xffffff00u) | (1u << (last_column & 7u));
    cpu->r[R_EBP] = shift;
    cpu->r[R_ESI] = base_mask << (((rows - 1u) & 7u) + 1u);
    cpu->r[R_EDI] = last_column;
    const uint32_t iterations = rows * count;
    cpu->backedge_count += iterations - 1u;
    __atomic_fetch_add(&vita_search_column_iterations, iterations, __ATOMIC_RELAXED);
    __atomic_fetch_add(&vita_search_column_strip_iterations, iterations, __ATOMIC_RELAXED);
    __atomic_fetch_add(&vita_search_column_strip_count, 1u, __ATOMIC_RELAXED);
    return 1;
}
