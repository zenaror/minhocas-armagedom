#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum VitaSpriteWorkPath {
    vita_sprite_keyed_span,
    vita_sprite_keyed_batch,
    vita_sprite_opaque_row,
    vita_sprite_opaque_batch,
    vita_sprite_work_paths,
};

extern int vita_sprite_work_enabled;
void vita_record_sprite_work(enum VitaSpriteWorkPath path, uint32_t width, uint32_t rows);

#ifdef __cplusplus
}
#endif
