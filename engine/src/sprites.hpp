// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"

#include <cstdint>
#include <vector>

namespace artillery {

// Original pixel art drawn for this engine (no external assets). Pixels are
// palette roles, not colours, so an adapter paints them with any palette and a
// team colour: 0 transparent, 1 outline, 2 team body, 3 team shade, 4 highlight,
// 5 dark detail, 6 metal.
enum class SpritePixel : std::uint8_t { clear, outline, team, shade, highlight, dark, metal };

struct Sprite {
    int width = 0, height = 0;
    int anchor_x = 0, anchor_y = 0;  // the point that sits on the object's position
    std::vector<SpritePixel> pixels; // row-major

    SpritePixel at(int x, int y) const { return pixels[static_cast<std::size_t>(y * width + x)]; }
};

// The soldier standing on the ground. `facing` is -1 or 1; `blink` is 0/1 for
// the idle animation (eyes closed).
const Sprite& unit_sprite(int facing, int blink);
const Sprite& projectile_sprite(Weapon weapon);
// Explosion frames; `phase` 0..3 grows from a flash to a smoke ring.
const Sprite& blast_sprite(int phase);

}
