#pragma once

#include "search_column_strip.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_terrain_phase_capture;
void vita_trace_terrain_phase(X86 *cpu, unsigned cut);
void vita_trace_terrain_tail_call(X86 *cpu, uint32_t target, uint32_t return_pc, unsigned slot);
extern int vita_search_column_poll_slice;
extern int vita_crate_landing_search;
extern uint32_t vita_search_column_poll_iterations;
#ifdef __cplusplus
}
#endif

// At the entry to 0053f8a0 the return at +0x48 belongs to 0053f630,
// which has already reserved 0x1c bytes and pushed ten arguments.
static inline int vita_use_crate_landing_search(const X86 *cpu)
{
    if (!__atomic_load_n(&vita_crate_landing_search, __ATOMIC_RELAXED))
        return 0;

    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_raster_range(sp, 0x4cu) || rd32(sp) != 0x0053f66cu ||
            rd32(sp + 0x48u) != 0x0056158eu ||
            rd32(sp + 0x10u) != 24u || rd32(sp + 0x14u) != 29u)
        return 0;

    const uint32_t state = rd32(sp + 4u);
    return vita_raster_range(state, 0x77c4u) &&
        rd32(state + 0x5e0u) == 696u && rd32(state + 0x77c0u) == 1920u;
}

// Combine the overlapping rows of columns that share a destination byte.
// The first and last columns may be partial at the guest poll boundaries.
static inline int vita_copy_search_column_poll_slice(X86 *cpu, int crate_landing)
{
    const int mode = crate_landing ? 2 :
        __atomic_load_n(&vita_search_column_poll_slice, __ATOMIC_RELAXED);
    if (!mode ||
            !__atomic_load_n(&vita_search_column_span, __ATOMIC_RELAXED) ||
            g_watch_len || g_dirty_count)
        return 0;

    // Restrict the experimental path to the layout measured in Quick Play.
    enum { width = 696, height = 1920, shift = 24, rows = height - shift + 1,
        src_pitch = 240, dst_pitch = 88 };
    const uint32_t sp = cpu->r[R_ESP], x = cpu->r[R_EDI], y = cpu->r[R_EDX];
    if (x >= width || y >= rows || cpu->r[R_EBP] != shift ||
            (uint8_t)cpu->r[R_EBX] != (1u << (x & 7u)) || !vita_raster_range(sp, 0x58u))
        return 0;

    uint32_t columns = 8u - (x & 7u);
    if (columns > width - x)
        columns = width - x;
    const uint32_t count = vita_raster_span(cpu, columns * rows - y);
    if (count <= rows - y)
        return 0;

    const uint32_t state = rd32(sp + 0x48u);
    if (!vita_raster_range(state, 0x77c4u) || vita_raster_overlaps(sp, 0x58u, state, 0x77c4u) ||
            rd32(state + 0x5e0u) != width || rd32(state + 0x77c0u) != height ||
            rd32(sp + 0x54u) != shift || rd32(sp + 0x14u) != src_pitch ||
            rd32(sp + 0x18u) != dst_pitch)
        return 0;

    const uint32_t final_column = (y + count - 1u) / rows;
    const uint32_t final_row = (y + count - 1u) % rows;
    const uint32_t source_cursor = rd32(sp + 0x30u);
    const uint32_t target_base = rd32(sp + 0x2cu);
    if (source_cursor >= GUEST_SIZE || target_base >= GUEST_SIZE)
        return 0;
    const uint32_t src = source_cursor + 1u;
    const uint32_t dst = target_base + x / 8u;
    const uint32_t src_bytes = (final_column + 1u) * src_pitch;
    const uint32_t dst_bytes = (rows - 1u) * dst_pitch + 1u;
    const uint32_t base_mask = (1u << shift) - 1u;
    const uint32_t offset = y & 7u;
    if (!vita_raster_range(src, src_bytes) || !vita_raster_range(dst, dst_bytes) ||
            vita_raster_overlaps(src, src_bytes, dst, dst_bytes) ||
            vita_raster_overlaps(src, src_bytes, sp, 0x58u) ||
            vita_raster_overlaps(dst, dst_bytes, sp, 0x58u) ||
            vita_raster_overlaps(dst, dst_bytes, state, 0x77c4u) ||
            cpu->r[R_EAX] != dst + y * dst_pitch ||
            rd32(sp + 0x1cu) != src + y / 8u - !offset ||
            (offset && cpu->r[R_ESI] != (base_mask << offset)))
        return 0;

    const uint32_t past_final = final_row + 1u;
    const uint32_t cuts[] = {0, y < past_final ? y : past_final,
        y > past_final ? y : past_final, rows};
    for (unsigned part = 0; part < 3; ++part) {
        uint32_t row = cuts[part];
        const uint32_t end = cuts[part + 1u];
        const uint32_t first = row < y;
        const uint32_t last = final_column - (row >= past_final);
        if (row == end || first > last)
            continue;

        const uint32_t first_bit = (x & 7u) + first;
        const uint32_t active_columns = last - first + 1u;
        const uint8_t active = (uint8_t)(((1u << active_columns) - 1u) << first_bit);
        for (; row < end && row % 8u; ++row) {
            uint8_t filled = 0;
            for (uint32_t col = first; col <= last; ++col) {
                if (rd32(src + col * src_pitch + row / 8u) & (base_mask << (row & 7u)))
                    filled |= (uint8_t)(1u << ((x & 7u) + col));
            }
            const uint32_t out = dst + row * dst_pitch;
            wr8(out, (uint8_t)((rd8(out) & ~active) | filled));
        }
        if (row != end) {
            vita_write_collision_strip_mode(RECOMP_GUEST_BASE + dst + row * dst_pitch, dst_pitch,
                RECOMP_GUEST_BASE + src + first * src_pitch + row / 8u, src_pitch,
                end - row, active_columns, first_bit, base_mask, mode == 2);
        }
    }

    const uint32_t final_src = src + final_column * src_pitch;
    const uint32_t final_x = x + final_column;
    wr32(sp + 0x30u, final_src - 1u);
    wr32(sp + 0x1cu, final_src + final_row / 8u);
    cpu->r[R_EAX] = dst + past_final * dst_pitch;
    cpu->r[R_ECX] = rows - 1u;
    cpu->r[R_EDX] = past_final;
    cpu->r[R_EBX] = (cpu->r[R_EBX] & 0xffffff00u) | (1u << (final_x & 7u));
    cpu->r[R_ESI] = base_mask << ((final_row & 7u) + 1u);
    cpu->r[R_EDI] = final_x;
    // The translated CMP and branch still execute the last edge.
    cpu->backedge_count += count - 1u;
    __atomic_fetch_add(&vita_search_column_iterations, count, __ATOMIC_RELAXED);
    __atomic_fetch_add(&vita_search_column_poll_iterations, count, __ATOMIC_RELAXED);
    return 1;
}
