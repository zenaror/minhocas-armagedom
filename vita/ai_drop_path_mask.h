#pragma once
#include "ai_mask_point.h"

extern int vita_ai_drop_path_mask;

// Replaces only the nine point calls at 0054dd80. The caller still performs
// the loop update and any backedge poll at 0054deb2.
static int vita_try_ai_drop_path_mask(X86 *cpu)
{
    static const uint32_t returns[] = {
        0x54dd95u, 0x54ddafu, 0x54ddccu, 0x54dde6u, 0x54ddfdu,
        0x54de17u, 0x54de34u, 0x54de4eu, 0x54de67u,
    };
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_ai_mask_can_fuse() || recomp_frame_watch || sp < 32 ||
            !vita_ai_mask_range(sp - 32, 48))
        return 0;
    const uint32_t slot = rd32(sp + 0xcu);
    if (!vita_ai_mask_range(slot, 4) || (slot < sp && sp - 32 < slot + 4))
        return 0;
    const uint32_t mask = rd32(slot);
    if (!vita_ai_mask_range(mask, 0x2c) || (mask < sp && sp - 32 < mask + 0x2c))
        return 0;
    const uint32_t vtable = rd32(mask);
    if (vtable != 0x664118u || (vtable < sp && sp - 32 < vtable + 0x1c) ||
            rd32(vtable + 0x10) != 0x4f9020u || rd32(vtable + 0x18) != 0x4f5d70u)
        return 0;

    const uint32_t x = cpu->r[R_EBX], y = cpu->r[R_EDI];
    const uint32_t bottom = rd32(mask + 0x28);
    if (x < 4 || y < 4 || x > INT32_MAX - 4u || y > INT32_MAX - 4u ||
            (int32_t)(x - 4) < (int32_t)rd32(mask + 0x1c) ||
            (int32_t)(y - 4) < (int32_t)rd32(mask + 0x20) ||
            (int32_t)(x + 4) >= (int32_t)rd32(mask + 0x24) ||
            (int32_t)(y + 4) >= (int32_t)bottom)
        return 0;

    const uint32_t pitch = rd32(mask + 0x10), shift = (x - 4) & 7u;
    const uint64_t first = (uint64_t)rd32(mask + 8) + (uint64_t)(y - 4) * pitch + ((x - 4) >> 3);
    const uint64_t end = first + (uint64_t)pitch * 8 + 2;
    if (first < GUEST_NULL_LIMIT || end > GUEST_SIZE || (first < sp && sp - 32 < end))
        return 0;

    uint32_t px = x + 4, py = y + 4;
    unsigned found = 0, point = 8;
    for (unsigned row = 0; row < 3; ++row) {
        const uint32_t address = (uint32_t)first + row * 4 * pitch;
        const uint32_t bits = rd8(address) | ((uint32_t)rd8(address + 1) << 8);
        // 0054de15 repeats the left point. It cannot become the first hit.
        const uint32_t hits = (bits >> shift) & (row == 1 ? 0x011u : 0x111u);
        if (hits) {
            const unsigned bit = (unsigned)__builtin_ctz(hits);
            point = row * 3 + bit / 4;
            px = x - 4 + bit;
            py = y - 4 + row * 4;
            found = 1;
            break;
        }
    }

    const uint32_t scratch[] = {
        vtable, 0x4f9046u, px, py, cpu->r[R_ESI], returns[point], px, py,
    };
    for (unsigned i = 0; i < sizeof scratch / sizeof scratch[0]; ++i)
        wr32(sp - sizeof scratch + i * 4, scratch[i]);
    const uint32_t difference = py - bottom;
    cpu->eflags_sf = difference >> 31;
    cpu->eflags_of = ((py ^ bottom) & (py ^ difference)) >> 31;
    cpu->eflags_zf = !found;
    cpu->r[R_EAX] = found;
    cpu->r[R_ECX] = px & 7u;
    cpu->r[R_EDX] = py * pitch + (px >> 3);
    cpu->eip = returns[point];
    return found ? 2 : 1;
}
