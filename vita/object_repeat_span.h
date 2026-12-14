#pragma once

#include "ai_mask_point.h"

extern int vita_object_repeat_span;
extern uint32_t vita_object_repeat_groups;
extern uint32_t vita_object_repeat_steps;

static inline int vita_repeat_disjoint(uint32_t address, uint32_t bytes,
                                      uint32_t scratch_first, uint32_t scratch_end)
{
    return vita_ai_mask_range(address, bytes) &&
        (address >= scratch_end || scratch_first >= address + bytes);
}

static inline int vita_repeat_position(int32_t origin, int64_t product, uint32_t *position)
{
    const int64_t delta = product >> 16;
    const int64_t sum = origin + delta;
    if (delta < INT32_MIN || delta > INT32_MAX || sum < INT32_MIN || sum > INT32_MAX)
        return 0;
    *position = (uint32_t)sum;
    return 1;
}

static inline int vita_repeat_same_tile(int32_t x, int32_t y, int32_t vx, int32_t vy,
                                       uint32_t t, uint32_t tile_x, uint32_t tile_y,
                                       uint32_t x_mask,
                                       uint32_t *out_x, uint32_t *out_y)
{
    return vita_repeat_position(x, (int64_t)vx * t, out_x) &&
           vita_repeat_position(y, (int64_t)vy * t, out_y) &&
           (*out_x & x_mask) == tile_x && (*out_y >> 16) == tile_y;
}

// Called at 00550042 after a guarded, clear mask read. Only advance through
// points of the same integer tile or, in mode 2, within one empty mask byte
// on the same row. The original tail still writes the final
// fixed-point coordinates, tests the endpoint and executes the next backedge.
static unsigned vita_skip_clear_object_points(X86 *cpu, uint32_t point_object)
{
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t object = cpu->r[R_ESI];
    const uint32_t t = cpu->r[R_EBX];
    const uint32_t first = sp - 32, end = sp + 0x18;
    if (t >= 0x10000 || cpu->backedge_count >= 4095 ||
            sp < 32 || !vita_ai_mask_range(first, 0x3c) ||
            !vita_repeat_disjoint(object, 0x50, first, end) ||
            !vita_repeat_disjoint(point_object, 0x918, first, end))
        return 0;

    const uint32_t world = rd32(object + 0x2c);
    const uint32_t vtable = rd32(point_object);
    const uint32_t mask = rd32(point_object + 0x914);
    if (!vita_repeat_disjoint(world, 0x28, first, end) ||
            !vita_repeat_disjoint(vtable, 0x2c, first, end) ||
            !vita_repeat_disjoint(mask, 0x2c, first, end))
        return 0;
    const uint32_t game = rd32(world + 0x24);
    const uint32_t mask_vtable = rd32(mask);
    const uint32_t address = rd32(mask + 8) + cpu->r[R_EDX];
    if (!vita_ai_mask_range(game, 0xd77c) ||
            !vita_repeat_disjoint(game + 0xd778, 4, first, end) ||
            !vita_repeat_disjoint(mask_vtable, 0x1c, first, end) ||
            !vita_repeat_disjoint(address, 1, first, end))
        return 0;

    const int32_t version = (int32_t)rd32(game + 0xd778);
    const uint32_t step = version < 0x1e7 ? 0x28f : rd32(sp + 0xc);
    const uint32_t limit = version < 0x1e7 ? 0x10000 : 0xffdc;
    if (!step || t >= limit || step > limit - t)
        return 0;
    uint32_t cap = (limit - t) / step;
    const uint32_t poll_budget = 4095 - cpu->backedge_count;
    if (cap > poll_budget)
        cap = poll_budget;

    const int32_t x = (int32_t)rd32(object + 0x40);
    const int32_t y = (int32_t)rd32(object + 0x44);
    const int32_t vx = (int32_t)rd32(object + 0x48);
    const int32_t vy = (int32_t)rd32(object + 0x4c);
    uint32_t first_x, first_y;
    if (!vita_repeat_position(x, (int64_t)vx * t, &first_x) ||
            !vita_repeat_position(y, (int64_t)vy * t, &first_y) ||
            first_x != cpu->r[R_EBP] || first_y != cpu->r[R_EDI])
        return 0;

    uint32_t x_mask = 0xffff0000u;
    if (vita_object_repeat_span == 2 && !rd8(address)) {
        // All coordinates in this byte must pass the inner rectangle check.
        const int32_t byte_left = (int32_t)(first_x & 0xfff80000u) >> 16;
        if (byte_left >= (int32_t)rd32(mask + 0x1c) &&
                byte_left + 7 < (int32_t)rd32(mask + 0x24))
            x_mask = 0xfff80000u;
    }
    const uint32_t tile_x = first_x & x_mask, tile_y = first_y >> 16;
    uint32_t last_x, last_y;
    uint32_t run = cap;
    if (!vita_repeat_same_tile(x, y, vx, vy, t + cap * step, tile_x, tile_y, x_mask, &last_x, &last_y)) {
        uint32_t low = 0, high = cap - 1;
        while (low < high) {
            const uint32_t mid = low + (high - low + 1) / 2;
            if (vita_repeat_same_tile(x, y, vx, vy, t + mid * step, tile_x, tile_y, x_mask, &last_x, &last_y))
                low = mid;
            else
                high = mid - 1;
        }
        run = low;
        if (!run ||
                !vita_repeat_same_tile(x, y, vx, vy, t + run * step, tile_x, tile_y, x_mask, &last_x, &last_y))
            return 0;
    }

    // Y, byte address, result, SF and OF stay the same. If the final X
    // differs, reconstruct the outer and inner arguments and the bit index.
    const uint32_t last_arg_x = sar32(last_x, 16);
    if ((first_x >> 16) != (last_x >> 16)) {
        wr32(sp - 8, last_arg_x);
        wr32(sp - 24, last_arg_x);
        cpu->r[R_ECX] = last_arg_x & 7u;
    }
    // CF and PF still
    // reflect the last fixed-point product; the following TEST replaces ZF.
    const uint32_t last_t = t + run * step;
    const uint64_t y_product = (uint64_t)((int64_t)vy * last_t);
    cpu->r[R_EBP] = last_x;
    cpu->r[R_EDI] = last_y;
    cpu->r[R_EBX] = last_t;
    cpu->eflags_cf = (y_product >> 15) & 1u;
    cpu->eflags_pf = parity8((uint32_t)(y_product >> 16));
    cpu->backedge_count += run;
    return run;
}
