#pragma once

#include "vita_display_config.h"

#if VITA_ASPECT_PROBE
#define VITA_GAME_WIDTH 720
#define VITA_GAME_HEIGHT 408
#define VITA_GAME_MODES "640x480x8,640x480x16,720x408x32"
#else
#define VITA_GAME_WIDTH 640
#define VITA_GAME_HEIGHT 480
#define VITA_GAME_MODES "640x480x8,640x480x16,640x480x32"
#endif
