#include "funcs.h"
#include "native_fire_motion_consumer.h"
#include "native_fire_motion.h"
#include "ai_mask_point.h"

static bool valid_range(uint32_t start, uint32_t size)
{
    return start >= GUEST_NULL_LIMIT && size <= GUEST_SIZE && start <= GUEST_SIZE - size;
}

static bool separated(uint32_t a, uint32_t n, uint32_t b, uint32_t m)
{
    return a + n <= b || b + m <= a;
}

typedef struct {
    uint32_t base, size;
} Range;

bool vita_native_fire_motion_consumer(X86 *cpu)
{
    ++vita_native_fire_motion_attempts;
    const uint32_t sp = cpu->r[R_ESP], object = cpu->r[R_EBX];
    if (cpu->r[R_ESI] != object || cpu->backedge_count >= 4096u || !valid_range(object, 0xb8u) ||
        sp < 64u || !valid_range(sp - 64u, 84u) || recomp_frame_watch || recomp_profile_enabled ||
        !vita_ai_mask_can_fuse() || __atomic_load_n(&recomp_hooked[FIDX(0054fe20)], __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&recomp_hooked[FIDX(005b3501)], __ATOMIC_ACQUIRE))
        return false;
    if (!(rd32(object + 0x48u) | rd32(object + 0x4cu)))
        return false;

    const uint32_t world = rd32(object + 0x2cu);
    if (!valid_range(world, 0x7e4cu))
        return false;
    const uint32_t receiver = rd32(world + 0x20u);
    const uint32_t game = rd32(world + 0x24u);
    const uint32_t collection = rd32(world + 0x528u);
    if (!valid_range(receiver, 0x918u) || !valid_range(game, 0xd77cu) ||
        !valid_range(collection, 0x234u))
        return false;
    const uint32_t receiver_table = rd32(receiver), mask = rd32(receiver + 0x914u);
    if (!valid_range(receiver_table, 0x2cu) || !valid_range(mask, 0x2cu) ||
        rd32(receiver_table + 0x28u) != 0x0057d230u)
        return false;
    const uint32_t bitmap_table = rd32(mask);
    if (bitmap_table != 0x00664118u || rd32(bitmap_table + 0x10u) != 0x004f9020u ||
        rd32(bitmap_table + 0x18u) != 0x004f5d70u)
        return false;
    const uint32_t bitmap = rd32(mask + 8u), pitch = rd32(mask + 0x10u);
    const int32_t left = (int32_t)rd32(mask + 0x1cu), top = (int32_t)rd32(mask + 0x20u);
    const int32_t right = (int32_t)rd32(mask + 0x24u), bottom = (int32_t)rd32(mask + 0x28u);
    if (left < 0 || top < 0 || right <= left || bottom <= top || ((uint32_t)(right - 1) >> 3) >= pitch)
        return false;
    const uint64_t bitmap_bytes = (uint64_t)(uint32_t)(bottom - 1) * pitch +
        ((uint32_t)(right - 1) >> 3) + 1u;
    if (bitmap_bytes > GUEST_SIZE || !valid_range(bitmap, (uint32_t)bitmap_bytes))
        return false;

    // Written domain and guest stack must not overlap a read-only dependency.
    const Range writable[] = {{sp - 64u, 84u}, {object, 0xb8u}, {world, 0x7e4cu}};
    const Range readonly[] = {
        {receiver, 0x918u}, {game, 0xd77cu}, {collection, 0x234u}, {receiver_table, 0x2cu},
        {mask, 0x2cu}, {bitmap_table, 0x1cu}, {bitmap, (uint32_t)bitmap_bytes}
    };
    for (unsigned i = 0; i < sizeof writable / sizeof writable[0]; ++i) {
        for (unsigned j = 0; j < i; ++j)
            if (!separated(writable[i].base, writable[i].size, writable[j].base, writable[j].size))
                return false;
        for (unsigned j = 0; j < sizeof readonly / sizeof readonly[0]; ++j)
            if (!separated(writable[i].base, writable[i].size, readonly[j].base, readonly[j].size))
                return false;
    }
    FireMotion particle = {
        rd32(object + 0x40u), rd32(object + 0x44u), rd32(object + 0x48u),
        rd32(object + 0x4cu), rd32(object + 0x68u)
    };
    FireWorld state = {
        rd32(world + 0x5ccu), rd32(world + 0x45ecu), rd32(world + 0x5dcu),
        rd32(world + 0x7e48u), rd32(collection + 0x230u), rd32(collection + 0x22cu),
        (int32_t)rd32(game + 0xd778u)
    };
    const FireMask surface = {g_mem + bitmap, pitch, left, top, right, bottom};
    FireMotionBoundary boundary = {0};
    boundary.backedges = cpu->backedge_count;
    // Work privately so an out-of-bounds point or a pending guest poll can
    // return to the original route before any guest state is changed.
    if (!fire_motion_boundary(&particle, &state, &surface, &boundary))
        return false;

    const uint32_t frame = sp - 32u;
    wr32(sp - 4u, 0x0055024fu);
    wr32(sp - 24u, cpu->r[R_EBX]);
    wr32(sp - 28u, cpu->r[R_EBP]);
    wr32(sp - 32u, cpu->r[R_EDI]);
    wr32(frame + 0x18u, receiver);
    if (boundary.stepped) {
        if (boundary.computed_step)
            wr32(frame + 0xcu, boundary.step);
        wr32(frame + 0x10u, boundary.last_clear_y);
        wr32(frame + 0x14u, boundary.last_clear_x);
    }
    // The last in-bounds point overwrites every nested argument/scratch slot.
    const uint32_t x = (uint32_t)boundary.point_x, y = (uint32_t)boundary.point_y;
    wr32(frame - 4u, y);
    wr32(frame - 8u, x);
    wr32(frame - 12u, boundary.point_return);
    wr32(frame - 16u, object);
    wr32(frame - 20u, y);
    wr32(frame - 24u, x);
    wr32(frame - 28u, 0x004f9046u);
    wr32(frame - 32u, bitmap_table);
    wr32(object + 0x40u, particle.x);
    wr32(object + 0x44u, particle.y);
    wr32(object + 0x48u, particle.vx);
    wr32(object + 0x4cu, particle.vy);
    wr32(object + 0x68u, particle.collided);
    wr32(world + 0x45ecu, state.rng);
    wr32(world + 0x5dcu, state.activity_a);
    wr32(world + 0x7e48u, state.activity_b);
    ++vita_native_fire_motion_admitted;
    vita_native_fire_motion_groups += boundary.groups;
    vita_native_fire_motion_steps += boundary.skipped;
    cpu->backedge_count = boundary.backedges;
    cpu->eip = 0x0055024fu;

    // Consume the movement result before returning to translated code. This
    // calculation overwrites the transient GPRs and arithmetic flags.
    wr32(sp + 0x10u, boundary.moved ? 1u : 0u);
    cpu->r[R_ECX] = 0x10000u - rd32(object + 0x34u);
    cpu->r[R_EAX] = 0x2aaaaaabu;
    imul32(cpu, cpu->r[R_ECX]);
    cpu->r[R_EDX] = sar32(cpu->r[R_EDX], 2u);
    cpu->r[R_EAX] = cpu->r[R_EDX] >> 31;
    cpu->r[R_ECX] = cpu->r[R_EDX] + cpu->r[R_EAX] + 0x51eu;
    const uint32_t heat = rd32(object + 0x50u) + cpu->r[R_ECX];
    wr32(object + 0x50u, heat);
    cpu->r[R_EAX] = sar32_f(cpu, heat, 16);
    return true;
}
