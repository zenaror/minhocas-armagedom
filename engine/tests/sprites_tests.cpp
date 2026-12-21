// SPDX-License-Identifier: MPL-2.0
#include "sprites.hpp"

#include <sstream>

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
        // Atlas round trip: export, write as BMP, read back, import; every sprite keeps its pixels.
        const SpriteSet& built = SpriteSet::builtin();
        std::ostringstream bmp(std::ios::binary);
        write_bitmap(bmp, built.to_atlas());
        std::istringstream in(bmp.str(), std::ios::binary);
        const Image decoded = decode_bitmap(in);
        check(decoded.width == 192 && decoded.height == 48, "atlas size");
        const SpriteSet loaded = SpriteSet::from_atlas(decoded);
        for (int w = 0; w < 8; ++w) {
            const Sprite& a = built.projectile[w];
            const Sprite& b = loaded.projectile[w];
            for (int y = 0; y < a.height; ++y)
                for (int x = 0; x < a.width; ++x)
                    check(a.at(x, y) == b.at(x - a.anchor_x + b.anchor_x, y - a.anchor_y + b.anchor_y), "projectile survives the atlas");
        }
        for (int f = 0; f < 2; ++f)
            for (int bl = 0; bl < 2; ++bl) {
                const Sprite& a = built.unit[f][bl];
                const Sprite& b = loaded.unit[f][bl];
                for (int y = 0; y < a.height; ++y)
                    for (int x = 0; x < a.width; ++x)
                        check(a.at(x, y) == b.at(x - a.anchor_x + b.anchor_x, y - a.anchor_y + b.anchor_y), "unit survives the atlas");
            }
        for (int p = 0; p < 4; ++p) {
            const Sprite& a = built.blast[p];
            const Sprite& b = loaded.blast[p];
            for (int y = 0; y < a.height; ++y)
                for (int x = 0; x < a.width; ++x)
                    check(a.at(x, y) == b.at(x - a.anchor_x + b.anchor_x, y - a.anchor_y + b.anchor_y), "blast survives the atlas");
        }
        bool threw = false;
        try { SpriteSet::from_atlas(Image{10, 10, std::vector<Pixel>(100)}); } catch (const std::exception&) { threw = true; }
        check(threw, "wrong atlas size rejected");
        std::cout << "sprites passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
