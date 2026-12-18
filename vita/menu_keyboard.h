#pragma once

#include <cstdint>

// The original Windows menus still own the focused edit field.
void vita_open_menu_keyboard();
bool vita_menu_keyboard_active();
void vita_close_menu_keyboard();
void vita_update_menu_keyboard(uint32_t pressed);
void vita_draw_menu_keyboard(uint32_t *frame, int pitch, int width, int height);
