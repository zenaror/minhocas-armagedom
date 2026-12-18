#pragma once

#include "funcs.h"

extern int vita_ai_mask_points;
extern uint32_t vita_ai_mask_hits;
extern int vita_ai_score_points;
extern int vita_ai_short_score;
extern uint32_t vita_ai_short_score_hits;
extern uint32_t vita_ai_score_point_hits;
extern int vita_ai_mask_footprints;
extern uint32_t vita_ai_mask_footprint_hits;
extern int vita_ai_mask_footprint_edges;
extern uint32_t vita_ai_mask_footprint_edge_candidates;
extern uint32_t vita_ai_mask_footprint_edge_hits;
extern int vita_ai_collision_neighborhood;
extern int vita_ai_collision_neighborhood_probe;
extern int vita_ai_scratch_bulk;
extern uint32_t vita_ai_collision_neighborhood_iterations;
extern uint32_t vita_ai_collision_neighborhood_hits;
extern int vita_ai_collision_edges;
extern int vita_ai_collision_edge_probe;
extern uint32_t vita_ai_collision_edge_candidates;
extern uint32_t vita_ai_collision_edge_hits;

static inline int vita_ai_mask_range(uint32_t address, uint32_t bytes)
{
    return address >= GUEST_NULL_LIMIT && bytes <= GUEST_SIZE && address <= GUEST_SIZE - bytes;
}

static inline int vita_ai_mask_can_fuse(void)
{
    return !recomp_slow_calls && !recomp_resumable_stacks && !g_watch_len && !g_dirty_count &&
        !recomp_seh_pending_target() &&
        !__atomic_load_n(&recomp_hooked[FIDX(0057d230)], __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&recomp_hooked[FIDX(004f9020)], __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&recomp_hooked[FIDX(004f5d70)], __ATOMIC_ACQUIRE);
}

// Fused, in-bounds 0057d230 -> 004f9020 -> 004f5d70. The caller has
// already emitted the original CALL's stack writes. Preserve the inner
// scratch words as well, even though both nested frames have returned.
static inline int vita_read_ai_mask_point(X86 *cpu, uint32_t target, uint32_t continuation)
{
    if (target != 0x0057d230u || !vita_ai_mask_can_fuse())
        return 0;

    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t object = cpu->r[R_ECX];
    if (sp < 20 || !vita_ai_mask_range(sp - 20, 32) || !vita_ai_mask_range(object, 0x918) ||
            rd32(sp) != continuation)
        return 0;

    const uint32_t mask = rd32(object + 0x914);
    if (!vita_ai_mask_range(mask, 0x2c) || (mask < sp && sp - 20 < mask + 0x2c))
        return 0;
    const uint32_t vtable = rd32(mask);
    if (vtable != 0x00664118u || !vita_ai_mask_range(vtable + 0x10, 12) ||
            (vtable + 0x10 < sp && sp - 20 < vtable + 0x1c) ||
            rd32(vtable + 0x10) != 0x004f9020u || rd32(vtable + 0x18) != 0x004f5d70u)
        return 0;

    const uint32_t x = rd32(sp + 4);
    const uint32_t y = rd32(sp + 8);
    const uint32_t bottom = rd32(mask + 0x28);
    if ((int32_t)x < (int32_t)rd32(mask + 0x1c) || (int32_t)x >= (int32_t)rd32(mask + 0x24) ||
            (int32_t)y < (int32_t)rd32(mask + 0x20) || (int32_t)y >= (int32_t)bottom)
        return 0;

    const uint32_t row_offset = y * rd32(mask + 0x10) + sar32(x, 3);
    const uint32_t byte_address = rd32(mask + 8) + row_offset;
    if (!vita_ai_mask_range(byte_address, 1) || (byte_address < sp && byte_address >= sp - 20))
        return 0;

    // The translator retains SF/OF from the final rectangle comparison.
    // The bit reader's IMUL, SAR, SHR and AND use the flag-free helpers.
    const uint32_t difference = y - bottom;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((y ^ bottom) & (y ^ difference)) >> 31;
    wr32(sp - 4, cpu->r[R_ESI]);
    wr32(sp - 8, y);
    wr32(sp - 12, x);
    wr32(sp - 16, 0x004f9046u);
    wr32(sp - 20, vtable);
    cpu->r[R_ECX] = x & 7u;
    cpu->r[R_EAX] = (rd8(byte_address) >> cpu->r[R_ECX]) & 1u;
    cpu->r[R_EDX] = row_offset;
    cpu->r[R_ESP] = sp + 12;
    cpu->eip = continuation;
    return 1;
}

static inline int vita_try_ai_mask_point(X86 *cpu, uint32_t target, uint32_t continuation)
{
    const int hit = vita_read_ai_mask_point(cpu, target, continuation);
    // The guest baton serializes both producers and the report reader.
    vita_ai_mask_hits += hit;
    return hit;
}

static inline int vita_try_ai_score_point(X86 *cpu, uint32_t target, uint32_t continuation)
{
    const int hit = vita_read_ai_mask_point(cpu, target, continuation);
    vita_ai_score_point_hits += hit;
    return hit;
}

// The caller has verified the dispatch targets and excluded observers and aliases
// from the writable stack. The slow path remains responsible for signed
// coordinates whose additions wrap and for bitmap layouts outside this range.
static int vita_try_ai_mask_footprint_edges(X86 *cpu, uint32_t sp, uint32_t object,
    uint32_t mask, uint32_t inner_vtable, uint32_t x, uint32_t y, const uint32_t point_returns[15])
{
    static const int8_t dx[] = {-1, 0, 1, 2, -2, 2, -2, 2, -2, 2, -2, -1, 0, 1, 2};
    static const int8_t dy[] = {-2,-2,-2,-2, -1,-1,  0, 0,  1, 1,  2,  2, 2, 2, 2};
    const int32_t cx = (int32_t)x, cy = (int32_t)y;
    if (recomp_frame_watch || cx < INT32_MIN + 2 || cx > INT32_MAX - 2 ||
            cy < INT32_MIN + 2 || cy > INT32_MAX - 2)
        return 0;

    const int32_t left = (int32_t)rd32(mask + 0x1c), right = (int32_t)rd32(mask + 0x24);
    const int32_t top = (int32_t)rd32(mask + 0x20), bottom = (int32_t)rd32(mask + 0x28);
    const uint32_t pitch = rd32(mask + 0x10), bitmap = rd32(mask + 8);
    const int disjoint = cx + 2 < left || cx - 2 >= right || cy + 2 < top || cy - 2 >= bottom;
    unsigned point = disjoint ? 14 : 0;
    int32_t px, py, compare_a, compare_b;
    uint32_t x_read = 0, y_read = 0, offset = 0;
    unsigned hit = 0, read = 0, inside;
    for (;;) {
        px = cx + dx[point];
        py = cy + dy[point];
        const int out_x = px < left || px >= right;
        compare_a = out_x ? px : py;
        compare_b = out_x ? (px < left ? left : right) : (py < top ? top : bottom);
        inside = !out_x && py >= top && py < bottom;
        if (inside) {
            if (px < 0 || py < 0)
                return 0;
            const uint64_t row = (uint64_t)(uint32_t)py * pitch + ((uint32_t)px >> 3);
            const uint64_t address = bitmap + row;
            if (address < GUEST_NULL_LIMIT || address >= GUEST_SIZE ||
                    (address >= sp - 48 && address < sp + 12))
                return 0;
            x_read = (uint32_t)px;
            y_read = (uint32_t)py;
            offset = (uint32_t)row;
            read = 1;
            hit = (rd8((uint32_t)address) >> (x_read & 7u)) & 1u;
        }
        if (hit || point == 14)
            break;
        ++point;
    }
    if (point >= 2)
        cpu->r[R_ECX] = x + 1;
    if (point >= 3)
        wr32(sp + 8, x + 2);
    wr32(sp - 4, cpu->r[R_ECX]);
    wr32(sp - 8, cpu->r[R_EBX]);
    wr32(sp - 12, cpu->r[R_EBP]);
    wr32(sp - 16, cpu->r[R_EDI]);
    wr32(sp - 20, (uint32_t)py);
    wr32(sp - 24, (uint32_t)px);
    wr32(sp - 28, point_returns[point]);
    if (read) {
        wr32(sp - 32, object);
        wr32(sp - 36, y_read);
        wr32(sp - 40, x_read);
        wr32(sp - 44, 0x4f9046u);
        wr32(sp - 48, inner_vtable);
    }
    const uint32_t a = (uint32_t)compare_a, b = (uint32_t)compare_b, difference = a - b;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((a ^ b) & (a ^ difference)) >> 31;
    cpu->eflags_zf = !hit;
    cpu->r[R_EAX] = hit;
    cpu->r[R_EDX] = inside ? offset : (uint32_t)px;
    cpu->eip = rd32(sp);
    cpu->r[R_ESP] = sp + 12;
    ++vita_ai_mask_footprint_hits;
    ++vita_ai_mask_footprint_edge_hits;
    recomp_return(cpu);
    return 1;
}

static const uint32_t vita_ai_footprint_returns[] = {
    0x549d4d, 0x549d60, 0x549d7a, 0x549d94, 0x549dad,
    0x549dc4, 0x549dd7, 0x549dea, 0x549e00, 0x549e13,
    0x549e25, 0x549e3b, 0x549e4e, 0x549e61, 0x549e74,
};

static inline int vita_finish_ai_footprint(X86 *cpu, uint32_t sp, uint32_t continuation,
    uint32_t object, uint32_t inner_vtable, uint32_t x, uint32_t y, uint32_t bottom,
    uint32_t pitch, uint32_t first, uint32_t shift, uint32_t bytes, uint32_t first_low)
{
    static const uint8_t row_masks[] = {0x1e, 0x11, 0x11, 0x11, 0x1f};
    unsigned point = 14;
    uint32_t point_x = x + 2;
    uint32_t point_y = y + 2;
    unsigned found = 0;
    uint32_t address = first;
    for (unsigned row = 0; row < 5; ++row, address += pitch) {
        uint32_t bits = row == 0 ? first_low : rd8(address);
        if (bytes == 2)
            bits |= (uint32_t)rd8(address + 1) << 8;
        bits = (bits >> shift) & row_masks[row];
        if (!bits)
            continue;
        const unsigned bit = (unsigned)__builtin_ctz(bits);
        point = row == 0 ? bit - 1 : row == 4 ? 10 + bit : 2 + 2 * row + (bit != 0);
        point_x = x - 2 + bit;
        point_y = y - 2 + row;
        found = 1;
        break;
    }

    // The third call overwrites the saved ECX; the fourth overwrites the
    // second argument. A hit before either call leaves that word intact.
    if (point >= 2)
        cpu->r[R_ECX] = x + 1;
    if (point >= 3)
        wr32(sp + 8, x + 2);
    if (vita_ai_scratch_bulk && !(sp & 3u)) {
        // The fusion guards already exclude observers and a stack alias.
        const uint32_t scratch[] = {
            inner_vtable, 0x4f9046u, point_x, point_y,
            object, vita_ai_footprint_returns[point], point_x, point_y,
            cpu->r[R_EDI], cpu->r[R_EBP], cpu->r[R_EBX], cpu->r[R_ECX],
        };
        memcpy(__builtin_assume_aligned(RECOMP_GUEST_BASE + sp - sizeof scratch, 4),
               scratch, sizeof scratch);
    } else {
        wr32(sp - 4, cpu->r[R_ECX]);
        wr32(sp - 8, cpu->r[R_EBX]);
        wr32(sp - 12, cpu->r[R_EBP]);
        wr32(sp - 16, cpu->r[R_EDI]);
        wr32(sp - 20, point_y);
        wr32(sp - 24, point_x);
        wr32(sp - 28, vita_ai_footprint_returns[point]);
        wr32(sp - 32, object);
        wr32(sp - 36, point_y);
        wr32(sp - 40, point_x);
        wr32(sp - 44, 0x4f9046);
        wr32(sp - 48, inner_vtable);
    }
    const uint32_t difference = point_y - bottom;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((point_y ^ bottom) & (point_y ^ difference)) >> 31;
    cpu->eflags_zf = !found;
    cpu->r[R_EAX] = found;
    cpu->r[R_EDX] = point_y * pitch + (point_x >> 3);
    cpu->eip = continuation;
    cpu->r[R_ESP] = sp + 12;
    ++vita_ai_mask_footprint_hits;
    recomp_return(cpu);
    return 1;
}

// The 15 calls in 00549d30 read five rows of the same one-bit terrain mask.
// Select the first set bit in call order, then materialize the last call's
// scratch and the original function's observable return state.
static int vita_try_ai_mask_footprint(X86 *cpu)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_ai_mask_can_fuse() || sp < 48 || !vita_ai_mask_range(sp - 48, 60))
        return 0;
    const uint32_t continuation = rd32(sp);
    switch (continuation) {
    case 0x549ec2: case 0x549eec: case 0x549f4f: case 0x549f9f: case 0x54a017:
        break;
    default:
        return 0;
    }

    const uint32_t object = cpu->r[R_ESI];
    if (!vita_ai_mask_range(object, 0x918) || (object < sp + 12 && sp - 48 < object + 0x918))
        return 0;
    const uint32_t outer_vtable = rd32(object);
    const uint32_t mask = rd32(object + 0x914);
    if (outer_vtable != 0x66b208 || rd32(outer_vtable + 0x28) != 0x57d230 ||
            !vita_ai_mask_range(mask, 0x2c) || (mask < sp + 12 && sp - 48 < mask + 0x2c) ||
            (0x66b230u < sp + 12 && sp - 48 < 0x66b234u) ||
            (0x664128u < sp + 12 && sp - 48 < 0x664134u))
        return 0;
    const uint32_t inner_vtable = rd32(mask);
    if (inner_vtable != 0x664118 || rd32(inner_vtable + 0x10) != 0x4f9020 ||
            rd32(inner_vtable + 0x18) != 0x4f5d70)
        return 0;

    const uint32_t x = rd32(sp + 4);
    const uint32_t y = rd32(sp + 8);
    const uint32_t bottom = rd32(mask + 0x28);
    if (x < 2 || y < 2 || x > INT32_MAX - 2u || y > INT32_MAX - 2u ||
            (int32_t)(x - 2) < (int32_t)rd32(mask + 0x1c) ||
            (int32_t)(y - 2) < (int32_t)rd32(mask + 0x20) ||
            (int32_t)(x + 2) >= (int32_t)rd32(mask + 0x24) || (int32_t)(y + 2) >= (int32_t)bottom) {
        if (vita_ai_mask_footprint_edges)
            ++vita_ai_mask_footprint_edge_candidates;
        return vita_ai_mask_footprint_edges == 1
            ? vita_try_ai_mask_footprint_edges(cpu, sp, object, mask, inner_vtable, x, y, vita_ai_footprint_returns)
            : 0;
    }

    const uint32_t pitch = rd32(mask + 0x10);
    const uint32_t shift = (x - 2) & 7u;
    const uint32_t bytes = shift > 3 ? 2 : 1;
    const uint64_t first = (uint64_t)rd32(mask + 8) + (uint64_t)(y - 2) * pitch + ((x - 2) >> 3);
    const uint64_t end = first + (uint64_t)pitch * 4 + bytes;
    if (first < GUEST_NULL_LIMIT || end > GUEST_SIZE || (first < sp + 12 && sp - 48 < end))
        return 0;

    return vita_finish_ai_footprint(cpu, sp, continuation, object, inner_vtable, x, y, bottom,
        pitch, (uint32_t)first, shift, bytes, rd8((uint32_t)first));
}

// The score loop may reuse immutable mask geometry until a guest call or
// scheduler poll can change it. The bitmap bytes are always read again.
typedef struct VitaAiScoreShape {
    uint32_t stack, object, pitch, bitmap;
    int32_t left, top, right, bottom;
    int valid;
} VitaAiScoreShape;

static int vita_load_ai_score_shape(VitaAiScoreShape *shape, uint32_t sp, uint32_t object)
{
    // Include the caller's loop counter at sp + 44 in the writable stack.
    const uint32_t end = sp + 48;
    if (!vita_ai_mask_can_fuse() ||
            __atomic_load_n(&recomp_hooked[FIDX(00549d30)], __ATOMIC_ACQUIRE) ||
            sp < 48 || !vita_ai_mask_range(sp - 48, 96) ||
            !vita_ai_mask_range(object, 0x918) || (object < end && sp - 48 < object + 0x918) ||
            (0x66b230u < end && sp - 48 < 0x66b234u) ||
            (0x664128u < end && sp - 48 < 0x664134u))
        return 0;

    const uint32_t mask = rd32(object + 0x914);
    if (rd32(object) != 0x66b208u || rd32(0x66b230u) != 0x0057d230u ||
            !vita_ai_mask_range(mask, 0x2c) || (mask < end && sp - 48 < mask + 0x2c) ||
            rd32(mask) != 0x664118u || rd32(0x664128u) != 0x004f9020u ||
            rd32(0x664130u) != 0x004f5d70u)
        return 0;

    const int32_t left = (int32_t)rd32(mask + 0x1c), top = (int32_t)rd32(mask + 0x20);
    const int32_t right = (int32_t)rd32(mask + 0x24), bottom = (int32_t)rd32(mask + 0x28);
    const uint32_t bitmap = rd32(mask + 8), pitch = rd32(mask + 0x10);
    if (right <= 0 || bottom <= 0 || pitch < ((uint32_t)right + 7) / 8)
        return 0;

    const uint64_t bitmap_end = (uint64_t)bitmap + (uint64_t)(bottom - 1) * pitch +
        ((uint32_t)right + 7) / 8;
    if (bitmap < GUEST_NULL_LIMIT || bitmap_end > GUEST_SIZE ||
            (bitmap < end && bitmap_end > sp - 48))
        return 0;

    *shape = (VitaAiScoreShape){sp, object, pitch, bitmap, left, top, right, bottom, 1};
    return 1;
}

// Fuse the clear corner test and its following footprint call. Failed
// guards leave the guest unchanged and the translated caller takes over.
static inline int vita_try_ai_short_score(VitaAiScoreShape *shape, X86 *cpu, uint32_t target,
    uint32_t point_return, uint32_t footprint_return, unsigned y_register)
{
    const uint32_t sp = cpu->r[R_ESP], object = cpu->r[R_ECX];
    if (target != 0x0057d230u || object != cpu->r[R_ESI])
        return 0;
    if ((!shape->valid || shape->stack != sp || shape->object != object) &&
            !vita_load_ai_score_shape(shape, sp, object))
        return 0;
    if (rd32(sp) != point_return)
        return 0;

    const uint32_t left = rd32(sp + 4), top = rd32(sp + 8);
    if (left > INT32_MAX - 4u || top > INT32_MAX - 4u ||
            cpu->r[R_EBX] != left + 2 ||
            cpu->r[R_EDI] != top + (y_register ? 1u : 2u) ||
            (int32_t)left < shape->left || (int32_t)top < shape->top ||
            (int32_t)(left + 4) >= shape->right || (int32_t)(top + 4) >= shape->bottom)
        return 0;

    const uint32_t shift = left & 7u;
    const uint32_t first = shape->bitmap + top * shape->pitch + (left >> 3);
    const uint32_t first_low = rd8(first);
    if ((first_low >> shift) & 1u)
        return 0;

    const uint32_t x = left + 2, y = top + 2;
    cpu->r[R_ECX] = shift;
    if (y_register)
        cpu->r[y_register] = y;
    wr32(sp, footprint_return);
    wr32(sp + 4, x);
    wr32(sp + 8, y);
    ++vita_ai_score_point_hits;
    ++vita_ai_short_score_hits;
    return vita_finish_ai_footprint(cpu, sp, footprint_return, object, 0x664118u, x, y,
        shape->bottom, shape->pitch, first, shift, shift > 3 ? 2 : 1, first_low);
}

static const uint32_t vita_collision_point_returns[] = {
    0x54bee6, 0x54bef9, 0x54bf13, 0x54bf29, 0x54bf3c, 0x54bf4b,
    0x54bf5d, 0x54bf6c, 0x54bf7f,
};

// 004f9020 returns zero outside its rectangle before creating the inner
// stack frame. Keep the deepest scratch from the last point that did enter it.
static int vita_try_ai_collision_edges(X86 *cpu, uint32_t sp, uint32_t mask,
                                      uint32_t mask_slot, uint32_t vtable)
{
    static const int8_t offsets[] = {-4, 0, 4, -4, 0, -4, -4, 0, 4};
    const int32_t x = (int32_t)cpu->r[R_EBX], y = (int32_t)cpu->r[R_EDI];
    const int32_t left = (int32_t)rd32(mask + 0x1c);
    const int32_t top = (int32_t)rd32(mask + 0x20);
    const int32_t right = (int32_t)rd32(mask + 0x24);
    const int32_t bottom = (int32_t)rd32(mask + 0x28);
    if (left < 0 || top < 0 || right <= left || bottom <= top ||
            x < INT32_MIN + 4 || x > INT32_MAX - 4 ||
            y < INT32_MIN + 4 || y > INT32_MAX - 4)
        return 0;

    const uint32_t pitch = rd32(mask + 0x10), bitmap = rd32(mask + 8);
    uint32_t last_x = 0, last_y = 0, row_offset = 0;
    uint32_t compare_a = 0, compare_b = 0;
    unsigned had_inner_frame = 0, inside = 0, found = 0, point = 0;
    int32_t px = 0, py = 0;
    for (; point < 9; ++point) {
        px = x + offsets[point];
        py = y + ((int32_t)(point / 3) - 1) * 4;
        inside = 0;
        if (px < left || px >= right) {
            compare_a = (uint32_t)px;
            compare_b = (uint32_t)(px < left ? left : right);
            continue;
        }
        compare_a = (uint32_t)py;
        compare_b = (uint32_t)(py < top ? top : bottom);
        if (py < top || py >= bottom)
            continue;
        const uint64_t offset = (uint64_t)(uint32_t)py * pitch + ((uint32_t)px >> 3);
        const uint64_t address = bitmap + offset;
        if (address < GUEST_NULL_LIMIT || address >= GUEST_SIZE ||
                (address >= sp - 32 && address < sp + 0x40))
            return 0;
        row_offset = (uint32_t)offset;
        last_x = (uint32_t)px;
        last_y = (uint32_t)py;
        had_inner_frame = inside = 1;
        found = (rd8((uint32_t)address) >> (last_x & 7u)) & 1u;
        if (found)
            break;
    }
    if (!found)
        point = 8;

    if (point >= 2)
        wr32(sp + 0x3c, (uint32_t)(x + 4));
    wr32(sp - 4, (uint32_t)py);
    wr32(sp - 8, (uint32_t)px);
    wr32(sp - 12, vita_collision_point_returns[point]);
    if (had_inner_frame) {
        wr32(sp - 16, mask_slot);
        wr32(sp - 20, last_y);
        wr32(sp - 24, last_x);
        wr32(sp - 28, 0x4f9046u);
        wr32(sp - 32, vtable);
    }
    const uint32_t difference = compare_a - compare_b;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((compare_a ^ compare_b) & (compare_a ^ difference)) >> 31;
    cpu->eflags_zf = !found;
    cpu->r[R_EAX] = found;
    cpu->r[R_ECX] = inside ? (uint32_t)px & 7u : mask;
    cpu->r[R_EDX] = inside ? row_offset : (uint32_t)px;
    cpu->r[R_EBP] = point < 3 ? (uint32_t)(y - 4) : (uint32_t)(x - 4);
    cpu->r[R_EDI] = point < 6 ? (uint32_t)y : (uint32_t)(y + 4);
    cpu->eip = vita_collision_point_returns[point];
    ++vita_ai_collision_edge_hits;
    return found ? 2 : 1;
}

static inline void vita_finish_ai_neighborhood(X86 *cpu, uint32_t sp, uint32_t mask_slot,
                                               uint32_t vtable, uint32_t x, uint32_t y,
                                               uint32_t point_x, uint32_t point_y, unsigned point,
                                               unsigned found, uint32_t pitch, uint32_t bottom)
{
    if (point >= 2)
        wr32(sp + 0x3c, x + 4);
    if (vita_ai_scratch_bulk && !(sp & 3u)) {
        const uint32_t scratch[] = {
            vtable, 0x4f9046u, point_x, point_y,
            mask_slot, vita_collision_point_returns[point], point_x, point_y,
        };
        memcpy(__builtin_assume_aligned(RECOMP_GUEST_BASE + sp - sizeof scratch, 4),
               scratch, sizeof scratch);
    } else {
        wr32(sp - 4, point_y);
        wr32(sp - 8, point_x);
        wr32(sp - 12, vita_collision_point_returns[point]);
        wr32(sp - 16, mask_slot);
        wr32(sp - 20, point_y);
        wr32(sp - 24, point_x);
        wr32(sp - 28, 0x4f9046);
        wr32(sp - 32, vtable);
    }

    const uint32_t difference = point_y - bottom;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((point_y ^ bottom) & (point_y ^ difference)) >> 31;
    cpu->eflags_zf = !found;
    cpu->r[R_EAX] = found;
    cpu->r[R_ECX] = point_x & 7u;
    cpu->r[R_EDX] = point_y * pitch + (point_x >> 3);
    cpu->r[R_EBP] = point < 3 ? y - 4 : x - 4;
    cpu->r[R_EDI] = point < 6 ? y : y + 4;
    cpu->eip = vita_collision_point_returns[point];
}

// Replace the nine reads at 0054bed9 with at most two bytes per row.
// Return 1 for clear, 2 for collision, 0 to run the translation.
static int vita_try_ai_collision_neighborhood(X86 *cpu)
{
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t mask = cpu->r[R_ECX];
    const uint32_t mask_slot = cpu->r[R_ESI];
    if (!vita_ai_mask_can_fuse() || sp < 32 || !vita_ai_mask_range(sp - 32, 0x60) ||
            !vita_ai_mask_range(mask, 0x2c) || !vita_ai_mask_range(mask_slot, 4) ||
            (mask < sp + 0x40 && sp - 32 < mask + 0x2c) ||
            (mask_slot < sp + 0x40 && sp - 32 < mask_slot + 4) ||
            (0x664128u < sp + 0x40 && sp - 32 < 0x664134u) || rd32(mask_slot) != mask)
        return 0;
    const uint32_t vtable = rd32(mask);
    if (vtable != 0x664118u || rd32(vtable + 0x10) != 0x4f9020u ||
            rd32(vtable + 0x18) != 0x4f5d70u)
        return 0;

    const uint32_t x = cpu->r[R_EBX], y = cpu->r[R_EDI];
    const uint32_t bottom = rd32(mask + 0x28);
    if (x < 4 || y < 4 || x > INT32_MAX - 4u || y > INT32_MAX - 4u ||
            (int32_t)(x - 4) < (int32_t)rd32(mask + 0x1c) ||
            (int32_t)(y - 4) < (int32_t)rd32(mask + 0x20) ||
            (int32_t)(x + 4) >= (int32_t)rd32(mask + 0x24) || (int32_t)(y + 4) >= (int32_t)bottom) {
        if (vita_ai_collision_edge_probe)
            ++vita_ai_collision_edge_candidates;
        return vita_ai_collision_edges ? vita_try_ai_collision_edges(cpu, sp, mask, mask_slot, vtable) : 0;
    }

    const uint32_t pitch = rd32(mask + 0x10);
    const uint32_t shift = (x - 4) & 7u;
    const uint64_t first = (uint64_t)rd32(mask + 8) + (uint64_t)(y - 4) * pitch + ((x - 4) >> 3);
    const uint64_t end = first + (uint64_t)pitch * 8 + 2;
    if (first < GUEST_NULL_LIMIT || end > GUEST_SIZE || (first < sp + 0x40 && sp - 32 < end))
        return 0;

    uint32_t point_x = x + 4;
    uint32_t point_y = y + 4;
    unsigned point = 8;
    unsigned found = 0;
    uint32_t address = (uint32_t)first;
    for (unsigned row = 0; row < 3; ++row, address += pitch * 4) {
        const uint32_t bits = rd8(address) | ((uint32_t)rd8(address + 1) << 8);
        // 0054bf49 reuses the middle row's left point, not its right.
        // A repeated pure lookup cannot become the first hit.
        const uint32_t hits = (bits >> shift) & (row == 1 ? 0x011u : 0x111u);
        if (!hits)
            continue;
        const unsigned bit = (unsigned)__builtin_ctz(hits);
        point = row * 3 + bit / 4;
        point_x = x - 4 + bit;
        point_y = y - 4 + row * 4;
        found = 1;
        break;
    }

    vita_finish_ai_neighborhood(cpu, sp, mask_slot, vtable, x, y, point_x, point_y,
                                point, found, pitch, bottom);
    return found ? 2 : 1;
}
