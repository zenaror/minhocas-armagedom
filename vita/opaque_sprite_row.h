#pragma once

#include "raster_spans.h"
#include "opaque_copy64.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_opaque_rows;
extern int vita_opaque_batch;
void vita_record_opaque_batch(unsigned rows);
#ifdef __cplusplus
}
#endif

static inline int vita_copy_opaque_sprite_row(X86 *cpu)
{
    if (g_watch_len || g_dirty_count || cpu->eflags_df)
        return 0;

    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_raster_range(sp - 12, 28))
        return 0;
    const uint32_t dst = rd32(sp + 4), src = rd32(sp + 8), count = rd32(sp + 12);
    const uint32_t alignment = dst & 3u;
    const uint32_t prefix = (4u - alignment) & 3u;
    if (count < prefix + 32u || count >= 256u ||
        !vita_raster_range(src, count) || !vita_raster_range(dst, count) ||
        vita_raster_overlaps(src, count, dst, count) ||
        vita_raster_overlaps(src, count, sp - 12, 28) ||
        vita_raster_overlaps(dst, count, sp - 12, 28))
        return 0;

    // The equivalent forward CRT branches consult these tables before and
    // after copying. Reject aliases that could change a target mid-call.
    const uint32_t table_start = 0x005dc5b8u;
    const uint32_t tail_table = 0x005dc6a4u;
    const uint32_t tables_size = tail_table + 16u - table_start;
    const uint32_t tail = (count - prefix) & 3u;
    static const uint32_t prefix_paths[] = {0, 0x005dc5c8u, 0x005dc5f4u, 0x005dc618u};
    static const uint32_t tail_paths[] = {0x005dc6b4u, 0x005dc6bcu, 0x005dc6c8u, 0x005dc6dcu};
    if (vita_raster_overlaps(dst, count, table_start, tables_size) ||
        vita_raster_overlaps(sp - 12, 12, table_start, tables_size) ||
        (alignment && rd32(table_start + 4u * alignment) != prefix_paths[alignment]) ||
        rd32(tail_table + 4u * tail) != tail_paths[tail])
        return 0;

    // Preserve the guest stack image and the exact state at the CRT return.
    // These branches use REP MOVSD and never take the CRT's backedge.
    wr32(sp - 4, cpu->r[R_EBP]);
    wr32(sp - 8, cpu->r[R_EDI]);
    wr32(sp - 12, cpu->r[R_ESI]);
    memcpy(RECOMP_GUEST_BASE + dst, RECOMP_GUEST_BASE + src, count);
    cpu->r[R_EAX] = dst;
    cpu->r[R_ECX] = 0;
    cpu->r[R_EDX] = tail;
    cpu->eflags_cf = 0;
    cpu->eflags_zf = alignment == 0;
    cpu->eip = rd32(sp);
    cpu->r[R_ESP] = sp + 4;
    if (vita_sprite_work_enabled)
        vita_record_sprite_work(vita_sprite_opaque_row, count, 1);
    recomp_return(cpu);
    return 1;
}

static inline int vita_copy_opaque_sprite_batch(X86 *cpu)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (g_watch_len || g_dirty_count || cpu->eflags_df ||
            !vita_raster_range(sp - 28u, 92u))
        return 0;
    const uint32_t width = cpu->r[R_EBX];
    const uint32_t rows = rd32(sp + 0x10u);
    const uint32_t batch = vita_raster_span(cpu, rows);
    const uint32_t dst_pitch = rd32(sp + 0x1cu);
    const uint32_t src_pitch = rd32(sp + 0x30u);
    if (width < 35u || width >= 256u || rows > INT32_MAX || batch < 4u ||
            dst_pitch < width || src_pitch < width)
        return 0;

    const uint32_t dst = cpu->r[R_EDI], src = cpu->r[R_ESI];
    const uint64_t dst_extent = (uint64_t)(batch - 1u) * dst_pitch + width;
    const uint64_t src_extent = (uint64_t)(batch - 1u) * src_pitch + width;
    if (dst_extent > GUEST_SIZE || src_extent > GUEST_SIZE ||
            !vita_raster_range(dst, (uint32_t)dst_extent) ||
            !vita_raster_range(src, (uint32_t)src_extent))
        return 0;

    const uint32_t table_base = 0x005dc5b8u;
    const uint32_t tail_table = 0x005dc6a4u;
    const uint32_t table_bytes = tail_table + 16u - table_base;
    if (vita_raster_overlaps(src, (uint32_t)src_extent, dst, (uint32_t)dst_extent) ||
            vita_raster_overlaps(src, (uint32_t)src_extent, sp - 28u, 92u) ||
            vita_raster_overlaps(dst, (uint32_t)dst_extent, sp - 28u, 92u) ||
            vita_raster_overlaps(dst, (uint32_t)dst_extent, table_base, table_bytes) ||
            vita_raster_overlaps(sp - 28u, 92u, table_base, table_bytes))
        return 0;

    // Require all forward prefix and tail targets because row alignment can vary.
    if (rd32(table_base + 4u) != 0x005dc5c8u ||
            rd32(table_base + 8u) != 0x005dc5f4u ||
            rd32(table_base + 12u) != 0x005dc618u ||
            rd32(tail_table) != 0x005dc6b4u ||
            rd32(tail_table + 4u) != 0x005dc6bcu ||
            rd32(tail_table + 8u) != 0x005dc6c8u ||
            rd32(tail_table + 12u) != 0x005dc6dcu)
        return 0;

    const uint64_t copy_start = width == 64 && vita_opaque_copy64_probe
        ? vita_opaque_copy64_begin() : 0;
    uint32_t row_dst = dst, row_src = src;
    if (width == 64 && vita_opaque_copy64_mode) {
        for (uint32_t row = 1; row < batch; ++row) {
            vita_copy_opaque_64(RECOMP_GUEST_BASE + row_dst, RECOMP_GUEST_BASE + row_src);
            row_dst += dst_pitch;
            row_src += src_pitch;
        }
        vita_copy_opaque_64(RECOMP_GUEST_BASE + row_dst, RECOMP_GUEST_BASE + row_src);
    } else {
        for (uint32_t row = 1; row < batch; ++row) {
            memcpy(RECOMP_GUEST_BASE + row_dst, RECOMP_GUEST_BASE + row_src, width);
            row_dst += dst_pitch;
            row_src += src_pitch;
        }
        memcpy(RECOMP_GUEST_BASE + row_dst, RECOMP_GUEST_BASE + row_src, width);
    }
    if (copy_start)
        vita_opaque_copy64_end(copy_start, batch);

    // Prior rows overwrite these same slots, with no memory observers or polls.
    wr32(sp - 28u, row_src);
    wr32(sp - 24u, row_dst);
    wr32(sp - 20u, cpu->r[R_EBP]);
    wr32(sp - 16u, 0x005a294eu);
    wr32(sp - 12u, row_dst);
    wr32(sp - 8u, row_src);
    wr32(sp - 4u, width);
    wr32(sp + 0x10u, rows - batch);
    cpu->r[R_EAX] = row_dst;
    cpu->r[R_ECX] = 0;
    cpu->r[R_EDX] = (width - ((4u - (row_dst & 3u)) & 3u)) & 3u;
    cpu->r[R_EDI] = row_dst + dst_pitch;
    cpu->r[R_ESI] = row_src + src_pitch;
    cpu->eflags_cf = 0;
    cpu->eflags_zf = rows == batch;
    cpu->eip = 0x005a294eu;
    // The translated JNZ still accounts for the final edge, with a poll if due.
    cpu->backedge_count += batch - 1u;
    vita_record_opaque_batch(batch);
    if (vita_sprite_work_enabled)
        vita_record_sprite_work(vita_sprite_opaque_batch, width, batch);
    return 1;
}
