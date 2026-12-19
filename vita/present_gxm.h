#pragma once

#include <cstdint>

struct VitaGxmTiming {
    uint64_t staging = 0;
    uint64_t draw = 0;
    uint64_t finish = 0;
};

extern bool vita_gxm_indexed_reference;
int vita_gxm_init(void *framebuffers, unsigned slot_bytes, bool allow_indexed, bool allow_queue);
enum { vita_gxm_retry_readback = 1, vita_gxm_queued = 2, vita_gxm_queue_failed = -3 };
struct VitaGxmIndexedInput {
    const uint8_t *pixels;
    unsigned pitch;
    const uint32_t *palette;
};

int vita_gxm_copy(unsigned slot, const uint8_t *source, int pitch, VitaGxmTiming &timing,
                  const VitaGxmIndexedInput *indexed = nullptr, bool enqueue = false);
int vita_gxm_collect_queued(int &vcount, uint64_t &callback_us);
void vita_gxm_shutdown();
