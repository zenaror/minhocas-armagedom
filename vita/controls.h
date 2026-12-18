#pragma once

#include <cstdint>

void vita_setup_controls();
uint32_t vita_controls_take_pause_draw();
void vita_controls_frame_presented(int x, int y, int width, int height,
    int source_width, int source_height, uint32_t paused_match);
bool vita_controls_match_frame(bool &paused);
bool vita_frontend_visible();
bool vita_menu_cursor(int32_t *x, int32_t *y);
