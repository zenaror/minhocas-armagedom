// SPDX-License-Identifier: MPL-2.0
#include "resources.hpp"
#include "audio.hpp"

#include <algorithm>
#include <cstring>
#include <istream>
#include <limits>
#include <stdexcept>

namespace artillery {
namespace {
constexpr std::size_t file_limit = 32u * 1024u * 1024u;
constexpr unsigned image_dimension_limit = 8192;
constexpr std::uint64_t image_pixel_limit = 2048ull * 2048;
constexpr unsigned effect_seconds = 30;

class Bytes {
public:
    explicit Bytes(std::istream& input) {
        std::array<char, 4096> block{};
        while (input) {
            input.read(block.data(), block.size());
            const auto count = static_cast<std::size_t>(input.gcount());
            if (count > file_limit - data_.size()) throw std::runtime_error("resource too large");
            data_.insert(data_.end(), block.data(), block.data() + count);
        }
        if (input.bad() || (input.fail() && !input.eof()))
            throw std::runtime_error("resource read failed");
    }
    std::size_t size() const { return data_.size(); }
    void require(std::size_t offset, std::size_t count) const {
        if (offset > data_.size() || count > data_.size() - offset)
            throw std::runtime_error("truncated resource");
    }
    std::uint8_t one(std::size_t offset) const { require(offset, 1); return data_[offset]; }
    std::uint32_t little(std::size_t offset, unsigned bytes) const {
        require(offset, bytes);
        std::uint32_t value = 0;
        for (unsigned i = 0; i < bytes; ++i)
            value |= static_cast<std::uint32_t>(data_[offset + i]) << (8 * i);
        return value;
    }
    std::int64_t signed32(std::size_t offset) const {
        const auto value = little(offset, 4);
        return value >= 0x80000000u ? static_cast<std::int64_t>(value) - 4294967296ll : value;
    }
    bool equals(std::size_t offset, std::string_view tag) const {
        require(offset, tag.size());
        return std::memcmp(data_.data() + offset, tag.data(), tag.size()) == 0;
    }

private:
    std::vector<std::uint8_t> data_;
};

int read_pcm_sample(const Bytes& bytes, std::size_t offset, unsigned bits) {
    if (bits == 8) return (static_cast<int>(bytes.one(offset)) - 128) * 256;
    const auto value = bytes.little(offset, 2);
    return value >= 32768 ? static_cast<int>(value) - 65536 : static_cast<int>(value);
}

std::string trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(" \t\r") - first + 1));
}

constexpr std::array<std::string_view, 9> sound_names{
    "sound.launch", "sound.bounce", "sound.split", "sound.explosion",
    "sound.damage", "sound.lost_unit", "sound.jump", "sound.turn_started", "sound.match_finished"
};

bool relative_resource_path(std::string_view path) {
    if (path.empty() || path.front() == '/' || path.find(':') != std::string_view::npos ||
        path.find('\\') != std::string_view::npos || path.find('\0') != std::string_view::npos) return false;
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto segment = path.substr(0, slash);
        if (segment.empty() || segment == "." || segment == "..") return false;
        if (slash == std::string_view::npos) return true;
        path.remove_prefix(slash + 1);
    }
    return false;
}
}

Image decode_bitmap(std::istream& input) {
    Bytes bytes(input);
    if (!bytes.equals(0, "BM")) throw std::runtime_error("not a bitmap");
    const auto data_offset = bytes.little(10, 4);
    const auto header = bytes.little(14, 4);
    if (header < 40) throw std::runtime_error("unsupported bitmap header");
    bytes.require(14, header);
    const auto width = bytes.signed32(18);
    const auto height = bytes.signed32(22);
    const auto abs_height = height < 0 ? -height : height;
    const auto planes = bytes.little(26, 2);
    const auto bits = bytes.little(28, 2);
    const auto compression = bytes.little(30, 4);
    if (width <= 0 || width > image_dimension_limit || !abs_height || abs_height > image_dimension_limit ||
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(abs_height) > image_pixel_limit ||
        planes != 1 || compression != 0 || (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
        throw std::runtime_error("unsupported bitmap layout");
    const std::size_t row_size = ((static_cast<std::size_t>(width) * bits + 31) / 32) * 4;
    const auto palette_offset = 14 + static_cast<std::size_t>(header);
    if (data_offset < palette_offset) throw std::runtime_error("invalid bitmap pixel offset");
    bytes.require(data_offset, row_size * static_cast<std::size_t>(abs_height));
    std::array<Pixel, 256> palette{};
    unsigned palette_count = 0;
    if (bits <= 8) {
        const auto used = bytes.little(46, 4);
        palette_count = used ? used : (1u << bits);
        if (palette_count > (1u << bits) || palette_count * 4u > data_offset - palette_offset)
            throw std::runtime_error("invalid bitmap palette");
        for (unsigned i = 0; i < palette_count; ++i) {
            const auto p = palette_offset + i * 4;
            palette[i] = {bytes.one(p + 2), bytes.one(p + 1), bytes.one(p), 255};
        }
    }

    Image image;
    image.width = static_cast<unsigned>(width);
    image.height = static_cast<unsigned>(abs_height);
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height);
    for (unsigned y = 0; y < image.height; ++y) {
        const unsigned source_y = height < 0 ? y : image.height - 1 - y;
        const auto row = data_offset + source_y * row_size;
        for (unsigned x = 0; x < image.width; ++x) {
            Pixel pixel;
            if (bits <= 8) {
                const unsigned bit = x * bits;
                const unsigned index = (bytes.one(row + bit / 8) >> (8 - bits - bit % 8)) & ((1u << bits) - 1);
                if (index >= palette_count) throw std::runtime_error("invalid bitmap palette index");
                pixel = palette[index];
            } else {
                const auto p = row + x * (bits / 8);
                // BI_RGB's unused fourth byte is not an alpha declaration.
                pixel = {bytes.one(p + 2), bytes.one(p + 1), bytes.one(p), 255};
            }
            image.pixels[static_cast<std::size_t>(y) * image.width + x] = pixel;
        }
    }
    return image;
}

std::vector<std::int16_t> decode_wave_effect(std::istream& input) {
    Bytes bytes(input);
    if (!bytes.equals(0, "RIFF") || !bytes.equals(8, "WAVE"))
        throw std::runtime_error("not a RIFF WAVE resource");
    const auto declared_end = static_cast<std::uint64_t>(bytes.little(4, 4)) + 8;
    if (declared_end < 12 || declared_end > bytes.size()) throw std::runtime_error("invalid RIFF length");
    const auto end = static_cast<std::size_t>(declared_end);

    std::size_t format = 0, sound = 0, sound_size = 0;
    for (std::size_t chunk = 12; chunk < end;) {
        if (end - chunk < 8) throw std::runtime_error("truncated WAVE chunk");
        const auto count = bytes.little(chunk + 4, 4);
        const auto start = chunk + 8;
        if (count > end - start) throw std::runtime_error("invalid WAVE chunk length");
        if (bytes.equals(chunk, "fmt ") && !format) {
            if (count < 16) throw std::runtime_error("short WAVE format");
            format = start;
        } else if (bytes.equals(chunk, "data") && !sound) {
            sound = start;
            sound_size = count;
        }
        chunk = start + count;
        if (count & 1u) {
            if (chunk == end) throw std::runtime_error("missing WAVE chunk padding");
            ++chunk;
        }
    }
    if (!format || !sound || !sound_size) throw std::runtime_error("missing WAVE format or audio");
    const auto encoding = bytes.little(format, 2);
    const auto channels = bytes.little(format + 2, 2);
    const auto rate = bytes.little(format + 4, 4);
    const auto byte_rate = bytes.little(format + 8, 4);
    const auto alignment = bytes.little(format + 12, 2);
    const auto bits = bytes.little(format + 14, 2);
    if (encoding != 1 || (channels != 1 && channels != 2) ||
        (bits != 8 && bits != 16) || rate < 4000 || rate > 96000 ||
        alignment != channels * bits / 8 || byte_rate != rate * alignment ||
        sound_size % alignment)
        throw std::runtime_error("unsupported WAVE PCM layout");
    const auto frames = sound_size / alignment;
    if (frames > static_cast<std::size_t>(rate) * effect_seconds)
        throw std::runtime_error("WAVE effect exceeds 30 seconds");
    auto sample = [&](std::size_t frame) {
        const auto offset = sound + frame * alignment;
        int value = read_pcm_sample(bytes, offset, bits);
        if (channels == 2) value = (value + read_pcm_sample(bytes, offset + bits / 8, bits)) / 2;
        return value;
    };
    const auto output_frames = static_cast<std::size_t>((static_cast<std::uint64_t>(frames) *
        audio_sample_rate + rate - 1) / rate);
    std::vector<std::int16_t> output;
    output.reserve(output_frames);
    for (std::size_t i = 0; i < output_frames; ++i) {
        const auto phase = static_cast<std::uint64_t>(i) * rate;
        const auto index = static_cast<std::size_t>(phase / audio_sample_rate);
        const auto fraction = static_cast<int>(phase % audio_sample_rate);
        const int a = sample(index), b = sample(std::min(index + 1, frames - 1));
        const auto interpolated = (static_cast<std::int64_t>(a) * (audio_sample_rate - fraction) +
                                   static_cast<std::int64_t>(b) * fraction) / audio_sample_rate;
        output.push_back(static_cast<std::int16_t>(interpolated));
    }
    return output;
}

ResourceManifest read_resource_manifest(std::istream& input) {
    ResourceManifest manifest;
    std::string line;
    unsigned line_number = 0;
    bool has_mode = false;
    while (std::getline(input, line)) {
        if (++line_number > 128 || line.size() > 4096)
            throw std::runtime_error("resource manifest too large");
        const std::string text = trim(line);
        if (text.empty() || text.front() == '#') continue;
        const auto equal = text.find('=');
        if (equal == std::string::npos) throw std::runtime_error("invalid resource entry at line " + std::to_string(line_number));
        const auto key = trim(std::string_view(text).substr(0, equal));
        const auto value = trim(std::string_view(text).substr(equal + 1));
        if (key == "image.background_mode") {
            if (has_mode || (value != "cover" && value != "tile"))
                throw std::runtime_error("invalid or duplicate background mode");
            manifest.background_mode = value == "tile" ? BackgroundMode::tile : BackgroundMode::cover;
            has_mode = true;
            continue;
        }
        if (!relative_resource_path(value)) throw std::runtime_error("invalid relative resource path");
        std::string* destination = nullptr;
        if (key == "image.background") destination = &manifest.background;
        else if (key == "music.ingame") destination = &manifest.music;
        else if (key == "image.sprites") destination = &manifest.sprites;
        else {
            const auto index = std::find(sound_names.begin(), sound_names.end(), key);
            if (index != sound_names.end()) destination = &manifest.sounds[index - sound_names.begin()];
        }
        if (!destination || !destination->empty()) throw std::runtime_error("unknown or duplicate resource key: " + key);
        *destination = value;
    }
    if (input.bad()) throw std::runtime_error("failed to read resource manifest");
    return manifest;
}

void write_bitmap(std::ostream& output, const Image& image) {
    const std::size_t row = ((static_cast<std::size_t>(image.width) * 3 + 3) / 4) * 4;
    const std::size_t size = 54 + row * image.height;
    auto put = [&](std::uint64_t v, int n) { for (int i = 0; i < n; ++i) output.put(static_cast<char>((v >> (8 * i)) & 255)); };
    output.write("BM", 2);
    put(size, 4); put(0, 4); put(54, 4); put(40, 4);
    put(image.width, 4); put(image.height, 4); put(1, 2); put(24, 2); put(0, 4);
    put(row * image.height, 4); put(2835, 4); put(2835, 4); put(0, 4); put(0, 4);
    for (unsigned y = image.height; y-- > 0;) {  // bottom-up rows
        for (unsigned x = 0; x < image.width; ++x) {
            const Pixel& p = image.pixels[static_cast<std::size_t>(y) * image.width + x];
            output.put(static_cast<char>(p.blue)); output.put(static_cast<char>(p.green)); output.put(static_cast<char>(p.red));
        }
        for (std::size_t pad = image.width * 3; pad < row; ++pad) output.put('\0');
    }
    if (!output) throw std::runtime_error("failed to write bitmap");
}

ResourcePack load_resources(const ResourceManifest& manifest, const ResourceOpener& open) {
    ResourcePack pack;
    pack.background_mode = manifest.background_mode;
    for (std::size_t i = 0; i < manifest.sounds.size(); ++i) {
        if (manifest.sounds[i].empty()) continue;
        auto file = open(manifest.sounds[i]);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.sounds[i]);
        pack.sounds[i] = decode_wave_effect(*file);
    }
    if (!manifest.background.empty()) {
        auto file = open(manifest.background);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.background);
        pack.background = decode_bitmap(*file);
    }
    if (!manifest.sprites.empty()) {
        auto file = open(manifest.sprites);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.sprites);
        pack.sprites = decode_bitmap(*file);
    }
    if (!manifest.music.empty()) {
        auto file = open(manifest.music);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.music);
        pack.music = std::make_shared<MusicStream>(std::move(file));  // header only; audio streams later
    }
    return pack;
}

}
