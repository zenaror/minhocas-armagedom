// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"
#include "music.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <iosfwd>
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
};

struct ResourcePack {
    std::array<std::vector<std::int16_t>, 9> sounds;
    std::optional<Image> background;
    BackgroundMode background_mode = BackgroundMode::cover;
    std::shared_ptr<MusicStream> music;
    std::optional<Image> sprites;
};

using ResourceOpener = std::function<std::unique_ptr<std::istream>(const std::string&)>;
ResourceManifest read_resource_manifest(std::istream& input);
ResourcePack load_resources(const ResourceManifest& manifest, const ResourceOpener& open);

}
