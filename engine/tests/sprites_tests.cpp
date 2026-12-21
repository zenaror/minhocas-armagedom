// SPDX-License-Identifier: MPL-2.0
#include "sprites.hpp"

#include <iostream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }

void well_formed(const Sprite& s) {
    check(s.width > 0 && s.height > 0, "sprite has a size");
    check(s.pixels.size() == static_cast<std::size_t>(s.width * s.height), "pixel count matches size");
    check(s.anchor_x >= 0 && s.anchor_x < s.width && s.anchor_y >= 0 && s.anchor_y < s.height, "anchor inside");
    int solid = 0;
    for (auto p : s.pixels) solid += p != SpritePixel::clear;
    check(solid * 4 > s.width * s.height, "sprite is not mostly empty");
    // The outline must be closed: no solid pixel touches the border without being outline.
    for (int x = 0; x < s.width; ++x)
        for (int y = 0; y < s.height; ++y)
            if ((x == 0 || y == 0 || x == s.width - 1 || y == s.height - 1) &&
                s.at(x, y) != SpritePixel::clear && s.at(x, y) != SpritePixel::outline)
                throw std::runtime_error("interior colour on the sprite border");
}
}

int main() {
    try {
        for (int facing : {-1, 1})
            for (int blink : {0, 1}) well_formed(unit_sprite(facing, blink));
        for (int w = 0; w < 8; ++w) well_formed(projectile_sprite(static_cast<Weapon>(w)));
        for (int p = 0; p < 4; ++p) well_formed(blast_sprite(p));
        const Sprite& r = unit_sprite(1, 0);
        const Sprite& l = unit_sprite(-1, 0);
        check(r.width == l.width && r.height == l.height, "facings share a size");
        int differing = 0;
        for (int x = 0; x < r.width; ++x)
            for (int y = 0; y < r.height; ++y) differing += r.at(x, y) != l.at(x, y);
        check(differing > 0, "facing changes the picture");
        check(unit_sprite(1, 0).pixels != unit_sprite(1, 1).pixels, "blink changes the picture");
        std::cout << "sprites passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
