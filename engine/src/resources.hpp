// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"
#include "music.hpp"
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
// Optional local sprite containers (.DIR holding .SPR banks): decodes bank `bank` (0-based, in file
// order) into one composited picture per frame. Index 0 is transparent. Throws when the bank is
// missing or its layout is not recognised.
std::vector<Image> decode_sprite_bank(std::istream& input, unsigned bank);
// Smoke banks list their frames as boxes with running end offsets; frames come out as the box picture only.
std::vector<Image> decode_smoke_bank(std::istream& input, unsigned bank);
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
    std::string level_grass;  // `image.level_grass`: level container whose edge picture gives the terrain's top strip
    std::string gfx_dir;       // optional sprite container (`gfx.dir`)
    int gfx_unit_bank = -1;    // bank whose frames are the idle unit (`gfx.unit_bank`)
    std::map<std::string, int> gfx_holds;  // `gfx.hold.<weapon>` = bank of the unit holding that weapon
    std::map<std::string, int> gfx_shots;  // `gfx.shot.<weapon name, lower case, _>` = bank
    int gfx_walk_bank = -1;    // walking cycle (`gfx.walk_bank`)
    int gfx_air_bank = -1;     // jumping or falling (`gfx.air_bank`)
    std::string level_back;    // `image.level_back`: a level container whose first sprite bank is the play-field backdrop
    int gfx_barrel_bank = -1, gfx_mine_bank = -1, gfx_mine_on_bank = -1;  // map objects (`gfx.barrel_bank`, `gfx.mine_bank`, `gfx.mine_on_bank`)
    int gfx_arrow_bank = -1;   // first of six team-colour bobbing arrows over the active unit (`gfx.arrow_bank`)
    int gfx_cloud_bank = -1;   // first of three cloud banks, small to large (`gfx.cloud_bank`)
    int gfx_smoke_bank = -1;   // bank of smoke puff frames (`gfx.smoke_bank`)
    int gfx_blast_bank = -1;   // bank whose frames are an explosion animation (`gfx.blast_bank`)
};

struct ResourcePack {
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
    std::optional<Image> grass_under;  // 64 x 8 strip tiled along the undersides of terrain
    std::optional<Image> grass;  // 64 x 8 strip tiled along the top of exposed terrain
    std::map<std::string, std::vector<Image>> hold_frames;  // by weapon key
    std::map<std::string, std::vector<Image>> shot_frames;  // by weapon key
    std::vector<Image> unit_up_frames;  // the 'u' bank that follows the idle bank (looking up)
    std::vector<Image> walk_frames, air_frames;
    std::vector<Image> barrel_frames, mine_frames, mine_on_frames;
    std::vector<Image> arrow_frames[6];
    std::vector<Image> cloud_frames[3];
    std::vector<Image> blast_frames; // from gfx.dir / gfx.blast_bank
    std::vector<Image> smoke_frames; // from gfx.dir / gfx.smoke_bank
    std::vector<Image> unit_frames;  // from gfx.dir / gfx.unit_bank (full-colour, optional)
};

using ResourceOpener = std::function<std::unique_ptr<std::istream>(const std::string&)>;
ResourceManifest read_resource_manifest(std::istream& input);
ResourcePack load_resources(const ResourceManifest& manifest, const ResourceOpener& open);

}
