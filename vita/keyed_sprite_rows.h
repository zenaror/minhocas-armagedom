#pragma once

#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_keyed_row_batch;
extern uint32_t vita_keyed_rows_written;
extern int vita_keyed_pair_probe, vita_keyed_pair_mode;
extern uint32_t vita_keyed_pair_eligible, vita_keyed_pair_admitted;
extern int vita_keyed_geometry_probe;
void vita_record_keyed_geometry(uint32_t width, uint32_t rows, uint32_t key,
    uint32_t source, uint32_t target, uint32_t source_pitch, uint32_t target_pitch);
#ifdef __cplusplus
}
#endif

// Finish whole rows between 005a2902 and its outer JNZ. The original
// branch accounts for the final edge, including a poll when it is due.
static inline int vita_copy_keyed_sprite_rows(X86 *cpu)
{
    if (!vita_keyed_row_batch || !vita_sprite_spans || vita_sprite_layout || g_watch_len || g_dirty_count)
        return 0;
    const uint32_t sp = cpu->r[R_ESP], descriptor = cpu->r[R_EBP];
    const uint32_t source = cpu->r[R_ESI], target = cpu->r[R_EDI];
    const uint32_t screen_pitch = 0x7a0ef0u;
    if (!vita_raster_range(sp, 0x34u) || !vita_raster_range(descriptor, 0x20u))
        return 0;
    const uint32_t width = rd32(descriptor + 0x1cu), rows = rd32(sp + 0x10u);
    if (width < 32 || width > 512 || cpu->r[R_EBX] != width || rows > INT32_MAX)
        return 0;
    const uint32_t batch = vita_raster_span(cpu, 4096u) / width;
    const uint32_t count = batch < rows ? batch : rows;
    const uint32_t source_pitch = rd32(sp + 0x30u), target_pitch = rd32(screen_pitch);
    if (count < 2 || source_pitch < width || target_pitch < width ||
            source_pitch > (UINT32_MAX - width) / count ||
            target_pitch > (UINT32_MAX - width) / count)
        return 0;
    const uint32_t src_bytes = source_pitch * (count - 1u) + width;
    const uint32_t dst_bytes = target_pitch * (count - 1u) + width;
    if (!vita_raster_range(source, src_bytes) || !vita_raster_range(target, dst_bytes) ||
            vita_raster_overlaps(source, src_bytes, target, dst_bytes) ||
            vita_raster_overlaps(target, dst_bytes, sp, 0x34u) ||
            vita_raster_overlaps(source, src_bytes, sp + 0x10u, 4u) ||
            vita_raster_overlaps(target, dst_bytes, descriptor + 0x1cu, 4u) ||
            vita_raster_overlaps(target, dst_bytes, screen_pitch, 4u))
        return 0;

    const uint32_t key = rd32(sp + 0x18u);
    if (vita_keyed_geometry_probe)
        vita_record_keyed_geometry(width, count, key, source, target, source_pitch, target_pitch);
    const uint8_t *in = RECOMP_GUEST_BASE + source;
    uint8_t *out = RECOMP_GUEST_BASE + target;
#if defined(__ARM_NEON)
    const int paired = vita_keyed_pair_probe && vita_sprite_neon && key <= UINT8_MAX &&
        width >= 64 && width <= 223 && (source & 15u) && (target & 15u);
    if (paired)
        __atomic_fetch_add(&vita_keyed_pair_eligible, count & ~1u, __ATOMIC_RELAXED);
    if (paired && __atomic_load_n(&vita_keyed_pair_mode, __ATOMIC_RELAXED)) {
        vita_copy_keyed_row_pairs(out, in, width, count, target_pitch, source_pitch, (uint8_t)key);
        __atomic_fetch_add(&vita_keyed_pair_admitted, count & ~1u, __ATOMIC_RELAXED);
    } else
#endif
    {
        for (uint32_t row = 0; row < count; ++row) {
            const uint8_t *src = in + row * source_pitch;
            uint8_t *dst = out + row * target_pitch;
            if (key > UINT8_MAX)
                memcpy(dst, src, width);
#if defined(__ARM_NEON)
            else if (vita_sprite_neon)
                vita_copy_keyed_pixels(dst, src, width, (uint8_t)key);
#endif
            else
                for (uint32_t x = 0; x < width; ++x)
                    if (src[x] != key)
                        dst[x] = src[x];
        }
    }
    const uint32_t last_end = source + source_pitch * (count - 1u) + width;
    cpu->r[R_EAX] = width;
    cpu->r[R_ECX] = (cpu->r[R_ECX] & 0xffffff00u) | rd8(last_end - 1u);
    cpu->r[R_EDX] = last_end;
    cpu->r[R_ESI] = source + source_pitch * count;
    cpu->r[R_EDI] = target + target_pitch * count;
    cpu->eflags_of = 0;
    cpu->eflags_sf = 0;
    cpu->eflags_zf = rows == count;
    wr32(sp + 0x10u, rows - count);
    cpu->backedge_count += count * width - 1u;
    __atomic_fetch_add(&vita_keyed_rows_written, count, __ATOMIC_RELAXED);
    if (vita_sprite_work_enabled)
        vita_record_sprite_work(vita_sprite_keyed_batch, width, count);
    return 1;
}
