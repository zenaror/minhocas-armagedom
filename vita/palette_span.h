#pragma once

#include "palette_pixels.h"
#include "raster_spans.h"

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_palette_spans;
extern int vita_palette_stm;
void vita_record_palette_read(uint32_t src, uint32_t count);
#ifdef __cplusplus
}
#endif

#if defined(__arm__)
// A9 block store requires a word-aligned output. Callers also align the
// palette and retain the original scalar tail and return value.
__attribute__((noinline)) static uint32_t vita_palette_stm_pixels(const uint8_t *src, uint8_t *dst, const uint8_t *lut,
                            uint32_t count)
{
    uint32_t groups = count / 4;
    uint32_t last = 0;
    if (groups) {
        __asm__ volatile(
            "1:\n"
            "ldrb r4, [%[src]]\n"
            "ldrb r5, [%[src], #1]\n"
            "ldrb r6, [%[src], #2]\n"
            "ldrb r7, [%[src], #3]\n"
            "add %[src], %[src], #4\n"
            "ldr r4, [%[lut], r4, lsl #2]\n"
            "ldr r5, [%[lut], r5, lsl #2]\n"
            "ldr r6, [%[lut], r6, lsl #2]\n"
            "ldr r7, [%[lut], r7, lsl #2]\n"
            "stmia %[dst]!, {r4-r7}\n"
            "subs %[groups], %[groups], #1\n"
            "bne 1b\n"
            "mov %[last], r7\n"
            : [src] "+&r"(src), [dst] "+&r"(dst), [groups] "+&r"(groups), [last] "=&r"(last)
            : [lut] "r"(lut) : "r4","r5","r6","r7","cc","memory");
    }
    const unsigned tail = count & 3;
    return tail ? wa_palette_pixels(src, dst, lut, tail) : last;
}
#endif

static inline int vita_expand_palette_span(X86 *cpu)
{
    if (!vita_palette_spans || g_watch_len || g_dirty_count)
        return 0;
    const uint32_t count = vita_raster_span(cpu, cpu->r[R_EDX]);
    if (count < 2)
        return 0;

    const uint32_t src = cpu->r[R_ECX];
    const uint32_t dst = cpu->r[R_EAX];
    const uint32_t lut = cpu->r[R_EBX];
    const uint32_t bytes = count * 4u;
    if (!vita_raster_range(src, count) || !vita_raster_range(dst, bytes) ||
        !vita_raster_range(lut, 1024) || vita_raster_overlaps(src, count, dst, bytes) ||
        vita_raster_overlaps(lut, 1024, dst, bytes))
        return 0;

    const uint8_t *source = RECOMP_GUEST_BASE + src;
    uint8_t *destination = RECOMP_GUEST_BASE + dst;
    const uint8_t *palette = RECOMP_GUEST_BASE + lut;
    if (vita_sprite_layout)
        vita_record_palette_read(src, count);
#if defined(__arm__)
    if (vita_palette_stm && count >= 16 && !((dst | lut) & 3u))
        cpu->r[R_EBP] = vita_palette_stm_pixels(source, destination, palette, count);
    else
#endif
        cpu->r[R_EBP] = count < 16 ? wa_palette_pixels(source, destination, palette, count)
                                  : vita_palette_pixels(source, destination, palette, count);
    cpu->r[R_EAX] += bytes;
    cpu->r[R_ECX] += count;
    cpu->r[R_EDX] -= count;
    cpu->eflags_zf = cpu->r[R_EDX] == 0;
    // The translated branch still counts the last edge and polls when due.
    cpu->backedge_count += count - 1;
    return 1;
}
