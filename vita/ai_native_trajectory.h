#pragma once

#include "ai_mask_point.h"
#include "guest_division.h"
extern int vita_ai_indirect_trace;
extern int vita_ai_native_trajectory;

static inline int vita_ai_ray_overlap(uint32_t start, uint32_t size, uint32_t first, uint32_t end)
{
    return start < end && first < start + size;
}

static inline int vita_ai_ray_writes_overlap(uint32_t sp, uint32_t x_pointer, uint32_t y_pointer,
                                                uint32_t first, uint32_t end)
{
    return vita_ai_ray_overlap(sp - 32, 96, first, end) ||
        vita_ai_ray_overlap(x_pointer, 4, first, end) ||
        vita_ai_ray_overlap(y_pointer, 4, first, end);
}

static inline uint32_t vita_ai_ray_quotient(uint32_t value, uint32_t divisor, uint32_t reciprocal)
{
    const uint32_t sign = (uint32_t)((int32_t)value >> 31);
    const uint32_t magnitude = (value ^ sign) - sign;
    uint32_t quotient = (uint32_t)(((uint64_t)magnitude * reciprocal) >> 32);
    quotient += magnitude - quotient * divisor >= divisor;
    return (quotient ^ sign) - sign;
}

enum { VITA_AI_OUTSIDE_LEFT = 1, VITA_AI_OUTSIDE_RIGHT = 2,
       VITA_AI_OUTSIDE_TOP = 4, VITA_AI_OUTSIDE_BOTTOM = 8 };

static inline unsigned vita_ai_ray_outside_side(int32_t x, int32_t y,
    int32_t left, int32_t top, int32_t right, int32_t bottom)
{
    return ((x + 4 < left) * VITA_AI_OUTSIDE_LEFT) |
        ((x - 4 >= right) * VITA_AI_OUTSIDE_RIGHT) |
        ((y + 4 < top) * VITA_AI_OUTSIDE_TOP) |
        ((y - 4 >= bottom) * VITA_AI_OUTSIDE_BOTTOM);
}

static inline void vita_finish_ai_ray_outside(X86 *cpu, uint32_t sp, uint32_t mask, int32_t x,
    int32_t y, int32_t left, int32_t top, int32_t right, int32_t bottom)
{
    const int32_t px = x + 4, py = y + 4;
    const int outside_x = px < left || px >= right;
    const uint32_t compared = (uint32_t)(outside_x ? px : py);
    const uint32_t bound = (uint32_t)(outside_x ? (px < left ? left : right) : (py < top ? top : bottom));
    const uint32_t difference = compared - bound;
    wr32(sp + 0x3c, (uint32_t)px);
    wr32(sp - 4, (uint32_t)py);
    wr32(sp - 8, (uint32_t)px);
    wr32(sp - 12, vita_collision_point_returns[8]);
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((compared ^ bound) & (compared ^ difference)) >> 31;
    cpu->eflags_zf = 1;
    cpu->r[R_EAX] = 0;
    cpu->r[R_ECX] = mask;
    cpu->r[R_EDX] = (uint32_t)px;
    cpu->r[R_EBP] = (uint32_t)(x - 4);
    cpu->r[R_EDI] = (uint32_t)py;
    cpu->eip = vita_collision_point_returns[8];
}


static inline void vita_save_ai_trajectory_frame(X86 *cpu, uint32_t sp, uint32_t start_x, uint32_t start_y,
    uint32_t dx, uint32_t dy, uint32_t divisor, uint32_t visited, int hit)
{
    wr32(sp + 0x00, cpu->r[R_EDI]);
    wr32(sp + 0x04, cpu->r[R_ESI]);
    wr32(sp + 0x08, cpu->r[R_EBP]);
    wr32(sp + 0x0c, cpu->r[R_EBX]);
    const uint32_t evaluated = hit ? visited - 1 : visited;
    wr32(sp + 0x10, evaluated * dx);
    wr32(sp + 0x14, evaluated * dy);
    wr32(sp + 0x18, evaluated);
    wr32(sp + 0x1c, divisor);
    wr32(sp + 0x20, start_x);
    wr32(sp + 0x24, start_y);
    wr32(sp + 0x28, dy);
    wr32(sp + 0x38, dx);
}

static inline int vita_ai_ray_both_inside(uint32_t a, uint32_t b, uint32_t lower, uint32_t upper)
{
    return a >= lower && a < upper && b >= lower && b < upper;
}

// This entry never crosses a poll. The translated call handles probes with
// partial bounds, alternate dispatch, aliases, or a pending scheduler check.
static int vita_try_ai_native_trajectory(X86 *cpu)
{
    const uint32_t entry = cpu->r[R_ESP];
    const uint32_t owner = cpu->r[R_EAX];
    if (!vita_ai_native_trajectory ||
            __atomic_load_n(&recomp_hooked[FIDX(0054be20)], __ATOMIC_ACQUIRE) ||
            entry < 76 || !vita_ai_mask_range(entry - 76, 96) || rd32(entry) != 0x54c0f2u ||
            !vita_ai_mask_range(owner, 0x3480) || !vita_ai_mask_can_fuse() ||
            recomp_profile_enabled || recomp_frame_watch || vita_ai_indirect_trace ||
            !vita_ai_collision_neighborhood ||
            __atomic_load_n(&vita_short_division, __ATOMIC_RELAXED) != vita_division_reciprocal ||
            cpu->backedge_count >= 4096)
        return 0;
    const uint32_t sp = entry - 44, sp_end = entry + 20;
    const uint32_t x_pointer = rd32(entry + 4), y_pointer = rd32(entry + 8);
    const uint32_t mask_slot = rd32(owner + 0x347c);
    if (!vita_ai_mask_range(x_pointer, 4) || !vita_ai_mask_range(y_pointer, 4) ||
            !vita_ai_mask_range(mask_slot, 4) ||
            vita_ai_ray_overlap(x_pointer, 4, y_pointer, y_pointer + 4) ||
            vita_ai_ray_overlap(x_pointer, 4, sp - 32, sp_end) ||
            vita_ai_ray_overlap(y_pointer, 4, sp - 32, sp_end) ||
            vita_ai_ray_writes_overlap(sp, x_pointer, y_pointer, owner + 0x347c, owner + 0x3480) ||
            vita_ai_ray_writes_overlap(sp, x_pointer, y_pointer, mask_slot, mask_slot + 4) ||
            vita_ai_ray_writes_overlap(sp, x_pointer, y_pointer, 0x664128u, 0x664134u))
        return 0;
    const uint32_t mask = rd32(mask_slot), vtable = 0x664118u;
    if (!vita_ai_mask_range(mask, 0x2c) || rd32(mask) != vtable ||
            rd32(vtable + 0x10) != 0x4f9020u || rd32(vtable + 0x18) != 0x4f5d70u ||
            vita_ai_ray_writes_overlap(sp, x_pointer, y_pointer, mask, mask + 0x2c))
        return 0;

    const uint32_t start_x = rd32(x_pointer), start_y = rd32(y_pointer);
    const uint32_t end_x = rd32(entry + 12), end_y = rd32(entry + 16);
    const int64_t wide_dx = (int64_t)(int32_t)end_x - (int32_t)start_x;
    const int64_t wide_dy = (int64_t)(int32_t)end_y - (int32_t)start_y;
    if (wide_dx < INT32_MIN || wide_dx > INT32_MAX || wide_dy < INT32_MIN || wide_dy > INT32_MAX)
        return 0;
    const int32_t dx = (int32_t)wide_dx, dy = (int32_t)wide_dy;
    const uint32_t ax = dx < 0 ? 0u - (uint32_t)dx : (uint32_t)dx;
    const uint32_t ay = dy < 0 ? 0u - (uint32_t)dy : (uint32_t)dy;
    const uint64_t distance = (uint64_t)ax + ay;
    if (distance > INT32_MAX)
        return 0;
    const uint32_t pixels = (uint32_t)distance >> 16;
    const uint32_t divisor = pixels / 6 + 1;
    if (divisor >= 4096 - cpu->backedge_count || (uint64_t)ax * divisor > INT32_MAX ||
            (uint64_t)ay * divisor > INT32_MAX)
        return 0;
    const uint32_t left = rd32(mask + 0x1c), top = rd32(mask + 0x20);
    const uint32_t right = rd32(mask + 0x24), bottom = rd32(mask + 0x28);
    if (left >= right || top >= bottom || right > INT32_MAX || bottom > INT32_MAX)
        return 0;
    const int32_t x0 = (int32_t)start_x >> 16, y0 = (int32_t)start_y >> 16;
    const int32_t x1 = (int32_t)end_x >> 16, y1 = (int32_t)end_y >> 16;
    const unsigned outside = vita_ai_ray_outside_side(x0, y0, left, top, right, bottom) &
        vita_ai_ray_outside_side(x1, y1, left, top, right, bottom);
    if (outside && !vita_ai_collision_edges)
        return 0;
    uint32_t point_x = 0, point_y = 0, pitch = 0, x = 0, y = 0, fx = end_x, fy = end_y;
    unsigned hit = 0, point = 8, index = divisor;
    uint32_t previous_x = 0;
    if (!outside) {
        if (right <= 8 || bottom <= 8 || left >= right - 8 || top >= bottom - 8 ||
                !vita_ai_ray_both_inside(x0, x1, left + 4, right - 4) ||
                !vita_ai_ray_both_inside(y0, y1, top + 4, bottom - 4))
            return 0;
        pitch = rd32(mask + 0x10);
        const uint32_t bitmap = rd32(mask + 8);
        const uint64_t bitmap_end = (uint64_t)bitmap + (uint64_t)pitch * bottom;
        if ((uint64_t)right > (uint64_t)pitch * 8 || bitmap < GUEST_NULL_LIMIT ||
                bitmap_end > GUEST_SIZE ||
                vita_ai_ray_writes_overlap(sp, x_pointer, y_pointer, bitmap, (uint32_t)bitmap_end))
            return 0;
        const uint32_t reciprocal = divisor > 1 ? vita_division_reciprocals[divisor - 2] : 0;
        const uint32_t row_step = 4 * pitch;
        uint32_t nx = 0, ny = 0;
        for (index = 0;; ++index, nx += dx, ny += dy) {
            fx = start_x + (divisor == 1 ? nx : vita_ai_ray_quotient(nx, divisor, reciprocal));
            fy = start_y + (divisor == 1 ? ny : vita_ai_ray_quotient(ny, divisor, reciprocal));
            x = fx >> 16;
            y = fy >> 16;
            const uint32_t address = bitmap + (y - 4) * pitch + ((x - 4) >> 3);
            const uint32_t shift = (x - 4) & 7u;
            uint32_t hits = (rd16(address) >> shift) & 0x111u, row = 0;
            if (!hits) {
                hits = (rd16(address + row_step) >> shift) & 0x011u;
                row = 1;
            }
            if (!hits) {
                hits = (rd16(address + 2 * row_step) >> shift) & 0x111u;
                row = 2;
            }
            if (hits || index == divisor) {
                hit = !!hits;
                const unsigned bit = hit ? (unsigned)__builtin_ctz(hits) : 8;
                point = row * 3 + bit / 4;
                point_x = x - 4 + bit;
                point_y = y - 4 + row * 4;
                break;
            }
            previous_x = x;
        }
    }
    vita_save_ai_trajectory_frame(cpu, sp, start_x, start_y, dx, dy, divisor, index + 1, hit);
    wr32(x_pointer, fx);
    wr32(y_pointer, fy);
    if (outside) {
        // Only the shallow scratch is written by probes outside the rectangle.
        vita_finish_ai_ray_outside(cpu, sp, mask, x1, y1, left, top, right, bottom);
        vita_ai_collision_edge_hits += index + 1;
        if (vita_ai_collision_edge_probe)
            vita_ai_collision_edge_candidates += index + 1;
    } else {
        if (index && point < 2)
            wr32(sp + 0x3c, previous_x + 4);
        vita_finish_ai_neighborhood(cpu, sp, mask_slot, vtable, x, y, point_x, point_y,
            point, hit, pitch, bottom);
    }
    cpu->r[R_EBX] = rd32(sp + 0x0c);
    cpu->r[R_EBP] = rd32(sp + 0x08);
    cpu->r[R_ESI] = rd32(sp + 0x04);
    cpu->r[R_EDI] = rd32(sp + 0x00);
    cpu->r[R_EAX] = hit;
    if (!hit) {
        cpu->r[R_ECX] = (uint32_t)dx;
        cpu->r[R_EDX] = (uint32_t)dy;
        cpu->eflags_sf = cpu->eflags_of = cpu->eflags_zf = 0;
    }
    cpu->eflags_cf = pixels >= 3;
    cpu->eip = 0x54c0f2u;
    cpu->r[R_ESP] = sp_end;
    cpu->backedge_count += index;
    vita_ai_collision_neighborhood_hits += index + 1;
    if (vita_ai_collision_neighborhood_probe)
        vita_ai_collision_neighborhood_iterations += index + 1;
    recomp_return(cpu);
    return 1;
}
