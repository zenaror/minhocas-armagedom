// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "resources.hpp"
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

// A complete set of sprites. The default set is the built-in art; an artist can
// export it as an atlas image, repaint it, and load it back through the manifest
// (`image.sprites`). Atlas layout: 8 columns x 2 rows of 24x24 cells, anchor at
// the cell centre. Cells in order: unit right (open eyes, blink), unit left
// (open, blink), one projectile per Weapon value (8), four explosion frames.
// Pixels are matched by exact RGB to the role colours in `atlas_role_color`.
struct SpriteSet {
    Sprite unit[2][2];       // [facing > 0][blink]
    Sprite projectile[8];
    Sprite blast[4];

    static const SpriteSet& builtin();
    static SpriteSet from_atlas(const Image& atlas);  // throws on a wrong size
    Image to_atlas() const;

    const Sprite& unit_sprite(int facing, int blink) const { return unit[facing > 0][blink ? 1 : 0]; }
    const Sprite& projectile_sprite(Weapon weapon) const { return projectile[static_cast<int>(weapon)]; }
    const Sprite& blast_sprite(int phase) const { return blast[phase < 0 ? 0 : (phase > 3 ? 3 : phase)]; }
};

constexpr unsigned atlas_cell = 24, atlas_columns = 8, atlas_rows = 2;
Pixel atlas_role_color(SpritePixel role);

// The soldier standing on the ground. `facing` is -1 or 1; `blink` is 0/1 for
// the idle animation (eyes closed).
const Sprite& unit_sprite(int facing, int blink);
const Sprite& projectile_sprite(Weapon weapon);
// Explosion frames; `phase` 0..3 grows from a flash to a smoke ring.
const Sprite& blast_sprite(int phase);

}
