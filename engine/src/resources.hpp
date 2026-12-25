// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"
#include "music.hpp"
#include "landgen.hpp"
#include "scheme.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace artillery {

struct Pixel {
    std::uint8_t red = 0, green = 0, blue = 0, alpha = 255;
};

struct Image {
    unsigned width = 0, height = 0;
    std::vector<Pixel> pixels;
};

// Decoders accept streams so platform adapters supply the actual files.
Image decode_bitmap(std::istream& input);
Image decode_packed_picture(std::istream& input);  // optional local game pictures (.IMG)
Image decode_picture(std::istream& input);         // by magic: packed picture or bitmap
// Optional local sprite containers (.DIR holding .SPR banks): decodes one bank into one picture per frame, each on
// the bank's full canvas (the canvas centre is the object's position). Index 0 is transparent. Throws when the
// bank is missing or its layout is not recognised. A bank is named by its file-order number or directory name;
// `next` selects the banks that follow it.
std::vector<Image> decode_sprite_bank(std::istream& input, unsigned bank);
std::vector<Image> decode_sprite_bank(std::istream& input, const std::string& bank, unsigned next = 0);
void write_bitmap(std::ostream& output, const Image& image);  // 24-bit BMP
std::vector<std::int16_t> decode_wave_effect(std::istream& input);

// Scales a picture to the world grid: opaque, non-dark pixels become solid terrain.
std::vector<std::uint8_t> terrain_mask_from_image(const Image& image);

enum class BackgroundMode { cover, tile };

struct ResourceManifest {
    std::array<std::string, 9> sounds;
    std::string background;
    BackgroundMode background_mode = BackgroundMode::cover;
    std::string sprites; // 192x48 sprite atlas (see sprites.hpp)
    std::string music;   // streamed PCM16 WAV, looped under the effects
    std::string soil;    // optional tiled terrain texture (`image.soil`)
    std::map<std::string, std::string> cue_sounds;     // `sound.cue.<name>` (step, tick, select)
    std::map<std::string, std::string> weapon_sounds;  // `sound.<event>.<weapon>` = file, key `<event>.<weapon>`
    std::map<std::string, std::string> menu_images;  // `image.menu.<name>` = bitmap shown beside a menu row (single, multi, options)
    std::string flags[6];     // `image.flag1` .. `image.flag6`: team flags (bitmaps)
    std::string gfx_dir;       // optional sprite container (`gfx.dir`)
    // Sprite banks inside it, by name or file-order number (`gfx.<name>_bank`, `gfx.hold.<weapon>`, `gfx.shot.<weapon>`).
    std::string gfx_unit_bank;                     // idle unit
    std::map<std::string, std::string> gfx_holds;  // unit aiming that weapon: frames from straight down to straight up
    std::map<std::string, std::string> gfx_shots;  // weapon projectile (weapon name, lower case, _)
    std::map<std::string, std::string> gfx_icons;  // `gfx.icon.<weapon>`: picture name in the container, for the weapon panel
    std::string gfx_walk_bank, gfx_jump_bank, gfx_fall_bank;
    std::string gfx_barrel_bank, gfx_mine_bank, gfx_mine_on_bank;  // map objects
    std::string gfx_target_bank;  // training targets
    std::array<std::string, 3> gfx_crate_bank, gfx_crate_fall_bank;  // weapon, health, utility
    std::string gfx_arrow_bank;      // first of six team-colour bobbing arrows over the active unit
    std::string gfx_crosshair_bank;  // first of six team-colour aiming sights
    std::string gfx_cloud_bank;      // first of three cloud banks, small to large
    std::string gfx_smoke_bank;      // smoke puff frames
    std::string gfx_ring_bank;       // the shock ring of an explosion
    std::string gfx_flame_bank;      // sparks thrown by an explosion
    std::string gfx_word_bank[4];    // the words an explosion shouts
    std::map<std::string, std::string> pose_banks;  // `gfx.pose.<name>`: a unit at work with a tool
    std::string gfx_fly_bank;        // a unit thrown by a blast
    std::string gfx_winner_bank;     // the winners' dance
    std::string gfx_fidget_bank[4];  // what an idle unit does now and then
    std::string gfx_blast_bank;      // explosion animation
    std::string gfx_grave_bank;      // first of six team gravestone banks
    std::string gfx_charge_bank;     // the growing blobs of the shot strength
    std::vector<std::string> level_themes;  // `level.theme`, repeatable: `Level.dir` containers; a match picks one by seed
    std::string level_water;                // `level.water`: a `Water.dir` container
    std::map<std::string, std::string> gfx_fonts;  // `gfx.font.<role>`: font name in the sprite container
};

// A bitmap font of the game (`.fnt`): proportional glyphs, each with its own drop below the top of the line.
struct Font {
    int line = 0;                              // line height
    std::array<std::uint8_t, 256> index{};     // character code -> glyph number from 1, 0 = none
    struct Glyph { Image picture; int drop = 0; };
    std::vector<Glyph> glyphs;
};

// The scenery of one level container of the game.
struct Theme {
    Image land;    // text.img: texture tiled over the terrain
    Image edges;   // grass.img: columns 0-63 top edge, 64-127 underside, 128 the colour of crater rims
    Image sky;     // gradient.img: one vertical gradient, top to horizon
    std::vector<Image> back;    // back.spr: the strip standing on the horizon
    std::vector<Image> debris;  // debris.spr: animated specks drifting in the sky
    // What random maps are made of: index.txt names the objects, each with a .img picture and a .inf line
    // (draw weight ... direction); bridge-l, bridge and bridge-r span gaps. Empty when the theme has none.
    LandTheme shapes;
    std::array<Image, 3> bridge;
    std::vector<Image> objects;  // in the order of shapes.objects
};

struct ResourcePack {
    std::vector<NamedScheme> schemes;  // the player's own scheme files, in the game's order
    std::vector<TeamRoster> teams;     // the player's team file
    std::array<std::vector<std::int16_t>, 9> sounds;
    std::map<std::string, std::vector<std::int16_t>> weapon_sounds;
    std::map<std::string, std::vector<std::int16_t>> cue_sounds;
    std::optional<Image> background;
    BackgroundMode background_mode = BackgroundMode::cover;
    std::shared_ptr<MusicStream> music;
    std::optional<Image> sprites;
    std::optional<Image> soil;
    std::optional<Image> flags[6];
    std::map<std::string, Image> menu_images;  // from `image.menu.<name>`
    std::map<std::string, std::vector<Image>> hold_frames;  // by weapon key
    std::map<std::string, std::vector<Image>> shot_frames;  // by weapon key
    std::map<std::string, Image> icons;                     // by weapon key
    std::vector<Image> walk_frames, jump_frames, fall_frames;
    std::vector<Image> barrel_frames, mine_frames, mine_on_frames;
    std::vector<Image> target_frames;
    std::array<std::vector<Image>, 3> crate_frames, crate_fall_frames;  // weapon, health, utility
    std::vector<Image> arrow_frames[6], crosshair_frames[6], grave_frames[6];
    std::vector<Image> charge_frames;
    std::vector<Image> cloud_frames[3];
    std::vector<Image> blast_frames; // from gfx.dir / gfx.blast_bank
    std::vector<Image> smoke_frames; // from gfx.dir / gfx.smoke_bank
    std::vector<Image> ring_frames, flame_frames, word_frames[4];
    std::vector<Image> fly_frames, winner_frames, fidget_frames[4];
    std::map<std::string, std::vector<Image>> pose_frames;
    std::vector<Image> unit_frames;  // from gfx.dir / gfx.unit_bank (full-colour, optional)
    std::vector<Theme> themes;
    std::map<std::string, Font> fonts;  // by role
    std::vector<Image> water_frames;  // one wave strip, animated
    Pixel water_fill{};               // the colour below the waves
};

using ResourceOpener = std::function<std::unique_ptr<std::istream>(const std::string&)>;
ResourceManifest read_resource_manifest(std::istream& input);
ResourcePack load_resources(const ResourceManifest& manifest, const ResourceOpener& open);

}
