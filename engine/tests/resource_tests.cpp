// SPDX-License-Identifier: MPL-2.0
#include "resources.hpp"
#include "audio.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace artillery;
namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}
template<class Fn> void reject(Fn function, const char* reason) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(reason);
}
void le(std::string& bytes, std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) bytes.push_back(static_cast<char>((value >> (8 * i)) & 255u));
}

std::string make_bmp(unsigned bits, bool top_down) {
    const unsigned colors = bits <= 8 ? 2 : 0;
    const unsigned offset = 54 + colors * 4;
    const unsigned pitch = bits > 8 ? 8 : 4;
    std::string out = "BM";
    le(out, offset + pitch * 2, 4); le(out, 0, 4); le(out, offset, 4);
    le(out, 40, 4); le(out, 2, 4); le(out, top_down ? 0xfffffffeu : 2u, 4);
    le(out, 1, 2); le(out, bits, 2); le(out, 0, 4); le(out, pitch * 2, 4);
    le(out, 0, 4); le(out, 0, 4); le(out, colors, 4); le(out, 0, 4);
    if (colors) {
        le(out, 0x000000ffu, 4); // blue
        le(out, 0x00ff0000u, 4); // red
    }
    for (unsigned y = 0; y < 2; ++y) {
        const bool red_first = top_down ? y == 0 : y != 0;
        if (bits == 1) le(out, red_first ? 0x80 : 0x40, 4);
        else if (bits == 4) le(out, red_first ? 0x10 : 0x01, 4);
        else if (bits == 8) le(out, red_first ? 0x0001 : 0x0100, 4);
        else {
            // BGR pixels, then row padding for 24-bit.
            le(out, red_first ? 0xff0000u : 0x0000ffu, bits / 8);
            le(out, red_first ? 0x0000ffu : 0xff0000u, bits / 8);
            if (bits == 24) le(out, 0, 2);
        }
    }
    return out;
}
std::string make_wave(unsigned bits, unsigned channels, unsigned rate, const std::string& pcm) {
    std::string body = "WAVE";
    // An unrelated odd-length chunk must be skipped with its pad byte.
    body += "JUNK"; le(body, 1, 4); body += 'x'; body += '\0';
    body += "fmt "; le(body, 16, 4); le(body, 1, 2); le(body, channels, 2);
    le(body, rate, 4); le(body, rate * channels * bits / 8, 4);
    le(body, channels * bits / 8, 2); le(body, bits, 2);
    body += "data"; le(body, pcm.size(), 4); body += pcm;
    if (pcm.size() % 2) body += '\0';
    std::string out = "RIFF"; le(out, body.size(), 4); out += body;
    return out;
}
Image bmp(const std::string& bytes) {
    std::istringstream input(bytes, std::ios::binary); return decode_bitmap(input);
}
std::vector<std::int16_t> wav(const std::string& bytes) {
    std::istringstream input(bytes, std::ios::binary); return decode_wave_effect(input);
}
Image packed(const std::string& bytes) {
    std::istringstream input(bytes, std::ios::binary); return decode_picture(input);
}
ResourceManifest manifest(const std::string& bytes) {
    std::istringstream input(bytes); return read_resource_manifest(input);
}
}

int main() {
    try {
        {   // a player's picture becomes a playable custom map
            Image picture; picture.width = 4; picture.height = 4;
            picture.pixels.assign(16, Pixel{0, 0, 0, 255});
            for (unsigned i = 8; i < 16; ++i) picture.pixels[i] = Pixel{90, 160, 60, 255};  // lower half solid
            const auto mask = terrain_mask_from_image(picture);
            check(mask.size() == static_cast<std::size_t>(world_width) * world_height, "mask size");
            check(!mask[10 * world_width + 10] && mask[(world_height - 100) * world_width + 10], "mask halves");
            Config config; config.seed = 3; config.teams = 2; config.units_per_team = 2;
            Match first(config, mask), second(config, mask);
            check(first.config().arena == Arena::custom, "custom arena flag");
            for (int i = 0; i < 600; ++i) { first.step(Input{}); second.step(Input{}); }
            check(first.state_hash() == second.state_hash(), "custom map deterministic");
        }
        {   // synthetic packed picture: 4x2, palette of 2 colours, literals plus one back-reference
            std::string img = "IMG\x1a"; le(img, 0, 4); le(img, 0xc000, 2); le(img, 2, 2);
            img += std::string("\x10\x20\x30\x40\x50\x60", 6);
            le(img, 4, 2); le(img, 2, 2);                // width, height (offset 20, aligned)
            while (img.size() % 4) img += '\0';
            img += std::string("\x01\x02\x01\x02", 4);       // first row literals
            img += std::string("\x90\x03", 2);             // length field 2 -> copies 4, distance 4
            img += std::string("\x80\x00", 2);
            const auto picture = packed(img);
            check(picture.width == 4 && picture.height == 2, "packed picture size");
            check(picture.pixels[0].red == 0x10 && picture.pixels[1].red == 0x40, "packed picture palette");
            check(picture.pixels[4].red == 0x10 && picture.pixels[7].red == 0x40, "packed picture copy");
        }
        for (unsigned bits : {1u, 4u, 8u, 24u, 32u}) {
            const auto image = bmp(make_bmp(bits, false));
            check(image.width == 2 && image.height == 2, "bitmap dimensions");
            check(image.pixels[0].red == 255 && image.pixels[0].blue == 0, "top-left red");
            check(image.pixels[1].blue == 255 && image.pixels[1].red == 0, "top-right blue");
            check(image.pixels[2].blue == 255 && image.pixels[3].red == 255, "row order");
            const auto top = bmp(make_bmp(bits, true));
            check(top.pixels[0].red == 255 && top.pixels[2].blue == 255, "top down row order");
        }
        const auto valid_bitmap = make_bmp(8, false);
        reject([&] { bmp(valid_bitmap.substr(0, valid_bitmap.size() - 1)); }, "truncated bitmap accepted");
        auto bad = valid_bitmap; bad[30] = 1;
        reject([&] { bmp(bad); }, "unsupported compression accepted");

        std::string mono;
        mono.push_back(static_cast<char>(128)); mono.push_back(static_cast<char>(255));
        const auto wave = make_wave(8, 1, 24000, mono);
        const auto resampled = wav(wave);
        check(resampled == std::vector<std::int16_t>({0, 16256, 32512, 32512}), "PCM8 resampling");
        std::string stereo;
        le(stereo, 10000, 2); le(stereo, static_cast<std::uint16_t>(-6000), 2);
        le(stereo, static_cast<std::uint16_t>(-12000), 2); le(stereo, 4000, 2);
        check(wav(make_wave(16, 2, 48000, stereo)) == std::vector<std::int16_t>({2000, -4000}),
              "PCM16 stereo downmix");
        reject([&] { wav(wave.substr(0, wave.size() - 1)); }, "truncated wave accepted");
        bad = wave; bad[4] = bad[5] = bad[6] = bad[7] = static_cast<char>(255);
        reject([&] { wav(bad); }, "RIFF length overflow accepted");

        const auto settings = manifest("# local\nsound.explosion = sounds/hit.wav\nimage.background = pictures/sky.bmp\nimage.background_mode=tile\n");
        check(settings.background_mode == BackgroundMode::tile, "manifest tile mode");
        reject([&] { manifest("sound.launch=../outside.wav"); }, "path escape accepted");
        reject([&] { manifest("image.background=x\nimage.background=y"); }, "duplicate key accepted");
        reject([&] { manifest("unknown.key=y"); }, "unknown key accepted");
        const auto resources = load_resources(settings, [&](const std::string& path) {
            return std::make_unique<std::istringstream>(path == "sounds/hit.wav" ? wave : valid_bitmap,
                                                       std::ios::binary);
        });
        check(resources.background && resources.background->width == 2 &&
              resources.sounds[static_cast<std::size_t>(EventKind::explosion)] == resampled, "resource binding");
        AudioMixer mixer;
        mixer.replace_effect(EventKind::explosion, resampled);
        mixer.consume({{EventKind::explosion, 1, {480, 1}, Weapon::shell}});
        std::array<std::int16_t, 8> samples{};
        mixer.render(samples.data(), 4);
        check(samples[0] == 0 && samples[2] == 2032 && samples[4] == 4064,
              "external sample uses fixed presaturation headroom");
        check(mixer.active_voices() == 0, "external sample tail");
        std::cout << "BMP 1/4/8/24/32 bit, row order/palette, WAV PCM8/16 and manifest verified\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
