// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <cstdint>
#include <vector>

// Random landscapes made the way the reference game makes them: the same seed and the same level theme give the
// same land, pixel for pixel, at the reference's 1920x696 size. Integer arithmetic only, so every platform agrees.
// The routine is this project's own code, written from the behaviour of the reference; the level art it needs
// (grass edges, bridges, objects) comes from the player's installation at run time.
namespace artillery {

constexpr int land_width = 1920;
constexpr int land_height = 696;

// Which pixels of a picture are solid.
struct Stamp {
    int width = 0, height = 0;
    std::vector<std::uint8_t> opaque;
};

struct LandObject {
    int weight = 0;     // share of the random draw
    int direction = 3;  // where it slides while looking for a spot: 0 left, 1 right, 2 up, 3 down
    Stamp shape;
};

struct LandTheme {
    int grass_height = 0;
    std::array<int, 128> grass_first{}, grass_last{};  // opaque rows of each column of the two edge strips
    std::array<Stamp, 3> bridge;                       // left end, middle span, right end
    std::vector<LandObject> objects;                   // in the order of the theme's index
};

struct LandSettings {
    std::uint32_t seed = 0;         // shape of the land
    std::uint32_t object_seed = 0;  // bridges and objects
    int style = 0;                  // 0..3
    int object_percent = 0, bridge_percent = 0;
    bool cavern = false;
};

// The land seed for a match seed. The reference only draws seeds of the form k * 10201 + 10200 (roughest
// outline); a match seed of that form is used as it is, any other is scrambled into one.
std::uint32_t game_land_seed(std::uint32_t match_seed);

// Everything the reference derives from one landscape seed when it draws a random map.
LandSettings land_settings(std::uint32_t seed, bool cavern = false);

struct LandPiece {
    int kind = 0;    // 0..2 bridge part, 3 object
    int object = 0;  // index in LandTheme::objects
    bool mirrored = false;
    int x = 0, y = 0;
};

struct Land {
    std::vector<std::uint8_t> filled;  // the outline, before the grass edges trim it
    std::vector<std::uint8_t> mask;    // what is solid: trimmed land, bridges and objects
    std::vector<LandPiece> pieces;     // bridges and objects, in the order they were laid
};

Land generate_land(const LandSettings& settings, const LandTheme& theme);

// The same land as simulation cells (world_width x world_height, two reference pixels per cell), standing so that
// its lower border meets the water. A cave is also solid from the top of the world down to the land.
std::vector<std::uint8_t> land_cells(const Land& land, bool cavern = false);
int land_top_row();  // world row that holds the first row of the land

}
