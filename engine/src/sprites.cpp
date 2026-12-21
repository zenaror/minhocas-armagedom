// SPDX-License-Identifier: MPL-2.0
#include "sprites.hpp"

#include <array>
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
    ".oTTTTTTTDDDDHDSo.",
    ".oTTTTTTTDDDDDDSo.",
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
    ".oTTTTTTTDDDDDDSo.",
    ".oTTTTTTTDDDDDDSo.",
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
    ".oTDHDDDDTTTTTTSo.",
    ".oTDDDDDDTTTTTTSo.",
    ".oTTTTTTTTTTTTTSo.",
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
    ".oTDDDDDDTTTTTTSo.",
    ".oTDDDDDDTTTTTTSo.",
    ".oTTTTTTTTTTTTTSo.",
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
    }
    return proj_shell;
}

const Sprite& blast_sprite(int phase) {
    static const Sprite* table[4] = {&blast_0, &blast_1, &blast_2, &blast_3};
    return *table[phase < 0 ? 0 : (phase > 3 ? 3 : phase)];
}

}
