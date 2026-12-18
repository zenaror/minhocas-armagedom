#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
extern int vita_entity_projection_enabled;
enum {
    VITA_ENTITY_BLIT = 9,
    VITA_ENTITY_PREPARE,
    VITA_ENTITY_RASTER,
    VITA_ENTITY_ROUTE_COUNT
};
uint64_t vita_entity_projection_begin(uint32_t return_slot, uint32_t caller);
uint64_t vita_entity_projection_child_begin(uint64_t parent);
void vita_entity_projection_end(unsigned route, uint64_t sample);
#ifdef VITA_PROJECTION_RASTER_PROBE
void vita_projection_raster_begin(uint32_t frame_pointer);
void vita_projection_raster_end(uint32_t frame_pointer);
#endif

#ifdef __cplusplus
}
#endif
