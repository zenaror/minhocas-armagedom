// SPDX-License-Identifier: MPL-2.0
#include "sprites.hpp"

#include <array>
#include <stdexcept>
#include <string>

namespace artillery {
namespace {

SpritePixel decode(char c) {
    switch (c) {
    case 'o': return SpritePixel::outline;
    case 'T': case 'R': return SpritePixel::team;
    case 'S': return SpritePixel::shade;
    case 'H': return SpritePixel::highlight;
    case 'D': return SpritePixel::dark;
    case 'M': return SpritePixel::metal;
    default: return SpritePixel::clear;
    }
}

template <std::size_t N>
Sprite build(const std::array<const char*, N>& rows, int anchor_x, int anchor_y) {
    Sprite sprite;
    sprite.height = static_cast<int>(N);
    sprite.width = static_cast<int>(std::string(rows[0]).size());
    sprite.anchor_x = anchor_x;
    sprite.anchor_y = anchor_y;
    for (const char* row : rows)
        for (int x = 0; x < sprite.width; ++x) sprite.pixels.push_back(decode(row[x]));
    return sprite;
}

const Sprite unit_right_0 = build<14>(std::array<const char*, 14>{{
    "......oooooo......",
    "....ooTTTTTToo....",
    "...oTTTTTTTTTTo...",
    "..oTTHHTTTTTTTSo..",
    "..oTTHTTTTTTTTSo..",
    ".oTTTTTTTHHHHHTSo.",
    ".oTTTTTTTHHHDDTSo.",
    ".oTTTTTTTTTTTTTSo.",
    ".oTTTTTTTTTTTTSSo.",
    "..oTTTTTTTTTTSSo..",
    "..oSTTTTTTTTSSSo..",
    "...oSSSSSSSSSSo...",
    "....ooSSSSSSoo....",
    "......oooooo......"
}}, 9, 7);

const Sprite unit_right_1 = build<14>(std::array<const char*, 14>{{
    "......oooooo......",
    "....ooTTTTTToo....",
    "...oTTTTTTTTTTo...",
    "..oTTHHTTTTTTTSo..",
    "..oTTHTTTTTTTTSo..",
    ".oTTTTTTTHHHHHTSo.",
    ".oTTTTTTTHHDDHTSo.",
    ".oTTTTTTTTTTTTTSo.",
    ".oTTTTTTTTTTTTSSo.",
    "..oTTTTTTTTTTSSo..",
    "..oSTTTTTTTTSSSo..",
    "...oSSSSSSSSSSo...",
    "....ooSSSSSSoo....",
    "......oooooo......"
}}, 9, 7);

const Sprite unit_left_0 = build<14>(std::array<const char*, 14>{{
    "......oooooo......",
    "....ooTTTTTToo....",
    "...oTTTTTTTTTTo...",
    "..oTTHHTTTTTTTSo..",
    "..oTTHTTTTTTTTSo..",
    ".oTTTTTTTTTTTTTSo.",
    ".oTHHHHHTTTTTTTSo.",
    ".oTDDHHHTTTTTTTSo.",
    ".oTTTTTTTTTTTTSSo.",
    "..oTTTTTTTTTTSSo..",
    "..oSTTTTTTTTSSSo..",
    "...oSSSSSSSSSSo...",
    "....ooSSSSSSoo....",
    "......oooooo......"
}}, 9, 7);

const Sprite unit_left_1 = build<14>(std::array<const char*, 14>{{
    "......oooooo......",
    "....ooTTTTTToo....",
    "...oTTTTTTTTTTo...",
    "..oTTHHTTTTTTTSo..",
    "..oTTHTTTTTTTTSo..",
    ".oTTTTTTTTTTTTTSo.",
    ".oTHHHHHTTTTTTTSo.",
    ".oTHDDHHTTTTTTTSo.",
    ".oTTTTTTTTTTTTSSo.",
    "..oTTTTTTTTTTSSo..",
    "..oSTTTTTTTTSSSo..",
    "...oSSSSSSSSSSo...",
    "....ooSSSSSSoo....",
    "......oooooo......"
}}, 9, 7);

const Sprite proj_shell = build<6>(std::array<const char*, 6>{{
    "..oo..",
    ".oMMo.",
    "oMHMMo",
    "oMMMMo",
    ".oMMo.",
    "..oo.."
}}, 3, 3);

const Sprite proj_mortar = build<8>(std::array<const char*, 8>{{
    "...oooo...",
    "..oMMMMo..",
    ".oMHMMMMo.",
    "oMMMMMMMMo",
    "oMMMMMMDMo",
    ".oMMMMMDo.",
    "..oMMMMo..",
    "...oooo..."
}}, 5, 4);

const Sprite proj_charge = build<7>(std::array<const char*, 7>{{
    "..ooooo..",
    ".oTTTTTo.",
    "oTTHTTTSo",
    "oTTTTTSSo",
    "oTTTTSSSo",
    ".oSSSSSo.",
    "..ooooo.."
}}, 4, 3);

const Sprite proj_burst = build<7>(std::array<const char*, 7>{{
    "...oo...",
    "..oTTo..",
    ".oTHTTo.",
    "oTTTTTSo",
    "oTTTTSSo",
    ".oSSSSo.",
    "..oooo.."
}}, 4, 3);

const Sprite proj_fragment = build<4>(std::array<const char*, 4>{{
    ".oo.",
    "oHMo",
    "oMMo",
    ".oo."
}}, 2, 2);

const Sprite proj_dynamite = build<8>(std::array<const char*, 8>{{
    "...ooo...",
    "..oDDDo..",
    "oooRRRooo",
    "oRRRRRRRo",
    "oRHRRRRRo",
    "oRRRRRRRo",
    "oRRRRRSRo",
    "oooooooo."
}}, 4, 4);

const Sprite proj_missile = build<5>(std::array<const char*, 5>{{
    "..oooo....",
    ".oMMMMoo..",
    "oMHMMMMMoo",
    ".oMMMMoo..",
    "..oooo...."}}, 5, 2);

// Rules 18 arsenal: one own sprite per family of weapons.
const Sprite proj_arrow = build<3>(std::array<const char*, 3>{{
    "..oo....oo",
    "oMMMMMMMHo",
    "..oo....oo"
}}, 5, 1);

const Sprite proj_bird = build<6>(std::array<const char*, 6>{{
    "o...oo...o",
    ".oo.MM.oo.",
    "..oMHMMo..",
    "..oMMMMo..",
    "...oMMo...",
    "....oo...."
}}, 5, 3);

const Sprite proj_mine = build<5>(std::array<const char*, 5>{{
    "..ooo..",
    ".oRRRo.",
    "oRHRRRo",
    "oRRRRRo",
    ".ooooo."
}}, 3, 2);

const Sprite proj_flame = build<4>(std::array<const char*, 4>{{
    "..o.",
    ".oRo",
    "oRHo",
    ".oo."
}}, 2, 2);

const Sprite proj_walker = build<5>(std::array<const char*, 5>{{
    ".oo....",
    "oTTooooo",
    "oHTTTTTo",
    "oTTTTTTo",
    ".o.o.o.o"
}}, 4, 2);

const Sprite proj_heavy = build<8>(std::array<const char*, 8>{{
    "..oooooo..",
    ".oSSSSSSo.",
    "oSSSHSSSSo",
    "oSSSSSSSSo",
    "oSSSSSSSSo",
    "oSSSSSSSSo",
    ".oSSSSSSo.",
    "..oooooo.."
}}, 5, 4);

const Sprite proj_airstrike = build<6>(std::array<const char*, 6>{{
    "..oo..",
    ".oMMo.",
    "oMHMMo",
    "oMMMMo",
    ".oMMo.",
    "..oo.."
}}, 3, 3);

const Sprite blast_0 = build<7>(std::array<const char*, 7>{{
    "..ooo..",
    ".oHHHo.",
    "oHHHHHo",
    "oHHHHHo",
    "oHHHHHo",
    ".oHHHo.",
    "..ooo.."
}}, 3, 3);

const Sprite blast_1 = build<12>(std::array<const char*, 12>{{
    ".....oooo.....",
    "...ooTTTToo...",
    "..oTTHHHHTTo..",
    ".oTHHHHHHHHTo.",
    ".oTHHHHHHHHTo.",
    "oTHHHHHHHHHHTo",
    "oTHHHHHHHHHHTo",
    ".oTHHHHHHHHTo.",
    ".oTTHHHHHHTTo.",
    "..oTTTHHTTTo..",
    "...ooTTTToo...",
    ".....oooo....."
}}, 7, 6);

const Sprite blast_2 = build<10>(std::array<const char*, 10>{{
    "...oooooo.....",
    "..oSSSSSSo....",
    ".oSS......So..",
    "oSS........So.",
    "oS..........So",
    "oS..........So",
    "oSS........So.",
    ".oSS......So..",
    "..oSSSSSSo....",
    "...oooooo....."
}}, 7, 5);

const Sprite blast_3 = build<9>(std::array<const char*, 9>{{
    "...oo.oo....",
    "..oS.SS.o...",
    ".o........o.",
    "oS........So",
    "o..........o",
    "oS........So",
    ".o........o.",
    "..oS.SS.o...",
    "...oo.oo...."
}}, 6, 4);

}

const Sprite& unit_sprite(int facing, int blink) {
    static const Sprite* table[2][2] = {{&unit_left_0, &unit_left_1}, {&unit_right_0, &unit_right_1}};
    return *table[facing > 0 ? 1 : 0][blink ? 1 : 0];
}

const Sprite& projectile_sprite(Weapon weapon) {
    switch (weapon) {
    case Weapon::shell: return proj_shell;
    case Weapon::mortar: return proj_mortar;
    case Weapon::charge: return proj_charge;
    case Weapon::burst: return proj_burst;
    case Weapon::fragment: return proj_fragment;
    case Weapon::dynamite: return proj_dynamite;
    case Weapon::airstrike: return proj_airstrike;
    case Weapon::missile: return proj_missile;
    case Weapon::longbow: return proj_arrow;
    case Weapon::pigeon: return proj_bird;
    case Weapon::mine: case Weapon::minestrike: return proj_mine;
    case Weapon::flame: case Weapon::molotov: case Weapon::napalm: return proj_flame;
    case Weapon::sheep: case Weapon::supersheep: case Weapon::oldwoman: return proj_walker;
    case Weapon::donkey: case Weapon::holy: return proj_heavy;
    case Weapon::sheeplauncher: case Weapon::mailstrike: return proj_shell;
    default: return proj_charge;
    }
    return proj_shell;
}

const Sprite& blast_sprite(int phase) {
    static const Sprite* table[4] = {&blast_0, &blast_1, &blast_2, &blast_3};
    return *table[phase < 0 ? 0 : (phase > 3 ? 3 : phase)];
}

}

namespace artillery {

Pixel atlas_role_color(SpritePixel role) {
    switch (role) {
    case SpritePixel::outline: return {16, 16, 24, 255};
    case SpritePixel::team: return {255, 0, 0, 255};
    case SpritePixel::shade: return {128, 0, 0, 255};
    case SpritePixel::highlight: return {255, 255, 255, 255};
    case SpritePixel::dark: return {0, 0, 128, 255};
    case SpritePixel::metal: return {128, 128, 128, 255};
    case SpritePixel::clear: break;
    }
    return {255, 0, 255, 255};
}

namespace {
const Sprite& cell_sprite(const SpriteSet& set, unsigned cell) {
    if (cell < 4) return set.unit[cell < 2 ? 1 : 0][cell & 1];
    if (cell < 12) return set.projectile[cell - 4];
    return set.blast[cell - 12];
}
Sprite& cell_sprite(SpriteSet& set, unsigned cell) {
    return const_cast<Sprite&>(cell_sprite(static_cast<const SpriteSet&>(set), cell));
}
}

const SpriteSet& SpriteSet::builtin() {
    static const SpriteSet set = [] {
        SpriteSet s;
        for (int f = 0; f < 2; ++f)
            for (int b = 0; b < 2; ++b) s.unit[f][b] = artillery::unit_sprite(f ? 1 : -1, b);
        for (int w = 0; w < 8; ++w) s.projectile[w] = artillery::projectile_sprite(static_cast<Weapon>(w));
        for (int p = 0; p < 4; ++p) s.blast[p] = artillery::blast_sprite(p);
        return s;
    }();
    return set;
}

Image SpriteSet::to_atlas() const {
    Image image;
    image.width = atlas_cell * atlas_columns;
    image.height = atlas_cell * atlas_rows;
    image.pixels.assign(static_cast<std::size_t>(image.width) * image.height, atlas_role_color(SpritePixel::clear));
    for (unsigned cell = 0; cell < atlas_columns * atlas_rows; ++cell) {
        const Sprite& s = cell_sprite(*this, cell);
        const int ox = static_cast<int>((cell % atlas_columns) * atlas_cell) + static_cast<int>(atlas_cell / 2) - s.anchor_x;
        const int oy = static_cast<int>((cell / atlas_columns) * atlas_cell) + static_cast<int>(atlas_cell / 2) - s.anchor_y;
        for (int y = 0; y < s.height; ++y)
            for (int x = 0; x < s.width; ++x)
                image.pixels[static_cast<std::size_t>(oy + y) * image.width + static_cast<std::size_t>(ox + x)] =
                    atlas_role_color(s.at(x, y));
    }
    return image;
}

SpriteSet SpriteSet::from_atlas(const Image& atlas) {
    if (atlas.width != atlas_cell * atlas_columns || atlas.height != atlas_cell * atlas_rows)
        throw std::runtime_error("sprite atlas must be 192x48");
    SpriteSet set;
    const SpritePixel roles[] = {SpritePixel::outline, SpritePixel::team, SpritePixel::shade, SpritePixel::highlight,
                                 SpritePixel::dark, SpritePixel::metal};
    for (unsigned cell = 0; cell < atlas_columns * atlas_rows; ++cell) {
        Sprite& s = cell_sprite(set, cell);
        s.width = s.height = static_cast<int>(atlas_cell);
        s.anchor_x = s.anchor_y = static_cast<int>(atlas_cell / 2);
        for (unsigned y = 0; y < atlas_cell; ++y)
            for (unsigned x = 0; x < atlas_cell; ++x) {
                const Pixel p = atlas.pixels[static_cast<std::size_t>((cell / atlas_columns) * atlas_cell + y) * atlas.width +
                                             (cell % atlas_columns) * atlas_cell + x];
                SpritePixel role = SpritePixel::clear;  // anything else, including magenta, is transparent
                if (p.alpha >= 128)
                    for (auto candidate : roles) {
                        const Pixel c = atlas_role_color(candidate);
                        if (p.red == c.red && p.green == c.green && p.blue == c.blue) role = candidate;
                    }
                s.pixels.push_back(role);
            }
    }
    return set;
}

}
