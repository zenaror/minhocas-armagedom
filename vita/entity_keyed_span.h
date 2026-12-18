#pragma once

#include "raster_spans.h"

extern int vita_entity_keyed_span;
extern uint64_t vita_entity_keyed_pixels;
extern int vita_entity_keyed_count_pixels;

static inline int copy_entity_keyed_span(X86 *cpu)
{
    if (!vita_entity_keyed_span)
        return 0;

    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t source = cpu->r[R_ESI], destination = cpu->r[R_EDI];
    const uint32_t count = vita_raster_span(cpu, cpu->r[R_EDX]);
    if (count < 8 || g_watch_len || g_dirty_count ||
            !vita_raster_range(sp, 36) || rd32(sp + 32) != 0x004f6c98u ||
            !vita_raster_range(source, count) || !vita_raster_range(destination, count) ||
            vita_raster_overlaps(source, count, destination, count))
        return 0;

    const uint8_t *input = RECOMP_GUEST_BASE + source;
    uint8_t *output = RECOMP_GUEST_BASE + destination;
    for (uint32_t i = 0; i < count; ++i)
        if (input[i])
            output[i] = input[i];

    cpu->r[R_EAX] = (cpu->r[R_EAX] & 0xffffff00u) | input[count - 1];
    cpu->r[R_ESI] += count;
    cpu->r[R_EDI] += count;
    cpu->r[R_EDX] -= count;
    cpu->eflags_zf = !cpu->r[R_EDX];
    // Execute the translated last branch, including a poll if it is taken.
    cpu->backedge_count += count - 1;
    if (vita_entity_keyed_count_pixels)
        vita_entity_keyed_pixels += count;
    return 1;
}
