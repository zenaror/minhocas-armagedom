#pragma once

#include "ai_mask_point.h"

extern int vita_ai_drop_mask;
extern uint32_t vita_ai_drop_mask_groups;
extern uint32_t vita_ai_drop_mask_hits;

// Execute the in-bounds point group from 0054cf38 to its final TEST.
static int vita_try_ai_drop_mask(X86 *cpu)
{
    static const uint32_t returns[] = {
        0x54cf4a, 0x54cf61, 0x54cf7b, 0x54cf92, 0x54cfa2, 0x54cfb5,
        0x54cfcb, 0x54cfde, 0x54cff4,
    };
    const uint32_t sp = cpu->r[R_ESP], mask_slot = cpu->r[R_EBP];
    if (!vita_ai_mask_can_fuse() || recomp_frame_watch || sp < 32 ||
            !vita_ai_mask_range(sp - 32, 32) || !vita_ai_mask_range(mask_slot, 4) ||
            (mask_slot < sp && sp - 32 < mask_slot + 4))
        return 0;
    const uint32_t mask = rd32(mask_slot);
    if (!vita_ai_mask_range(mask, 0x2c) || (mask < sp && sp - 32 < mask + 0x2c))
        return 0;
    const uint32_t vtable = rd32(mask);
    if (vtable != 0x664118 || (vtable < sp && sp - 32 < vtable + 0x1c) ||
            rd32(vtable + 0x10) != 0x4f9020 || rd32(vtable + 0x18) != 0x4f5d70)
        return 0;

    const uint32_t x = cpu->r[R_EDI], y = cpu->r[R_EBX];
    const uint32_t bottom = rd32(mask + 0x28);
    if (x < 3 || y < 3 || x > INT32_MAX - 3u || y > INT32_MAX - 3u ||
            (int32_t)(x - 3) < (int32_t)rd32(mask + 0x1c) ||
            (int32_t)(x + 3) >= (int32_t)rd32(mask + 0x24) ||
            (int32_t)(y - 3) < (int32_t)rd32(mask + 0x20) || (int32_t)(y + 3) >= (int32_t)bottom)
        return 0;

    const uint32_t pitch = rd32(mask + 0x10), shift = (x - 3) & 7;
    const unsigned bytes = shift >= 2 ? 2 : 1;
    const uint64_t first = (uint64_t)rd32(mask + 8) + (uint64_t)(y - 3) * pitch + ((x - 3) >> 3);
    const uint64_t end = first + (uint64_t)pitch * 6 + bytes;
    if (first < GUEST_NULL_LIMIT || end > GUEST_SIZE || (first < sp && sp - 32 < end))
        return 0;

    unsigned found = 0, point = 8;
    uint32_t point_x = x + 3, point_y = y + 3;
    for (unsigned row = 0; row < 3; ++row) {
        const uint32_t address = (uint32_t)first + row * 3 * pitch;
        uint32_t bits = rd8(address);
        if (row == 1 ? shift > 4 : bytes == 2)
            bits |= (uint32_t)rd8(address + 1) << 8;
        bits = (bits >> shift) & (row == 1 ? 0x09u : 0x49u);
        if (!bits)
            continue;
        const unsigned offset = (unsigned)__builtin_ctz(bits);
        point = row * 3 + offset / 3;
        point_x = x - 3 + offset;
        point_y = y - 3 + row * 3;
        found = 1;
        break;
    }

    wr32(sp - 4, point_y);
    wr32(sp - 8, point_x);
    wr32(sp - 12, returns[point]);
    wr32(sp - 16, cpu->r[R_ESI]);
    wr32(sp - 20, point_y);
    wr32(sp - 24, point_x);
    wr32(sp - 28, 0x4f9046u);
    wr32(sp - 32, vtable);
    const uint32_t difference = point_y - bottom;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((point_y ^ bottom) & (point_y ^ difference)) >> 31;
    cpu->eflags_zf = !found;
    cpu->r[R_EAX] = found;
    cpu->r[R_ECX] = point_x & 7;
    cpu->r[R_EDX] = point_y * pitch + (point_x >> 3);
    cpu->eip = returns[point];
    return found ? 2 : 1;
}
