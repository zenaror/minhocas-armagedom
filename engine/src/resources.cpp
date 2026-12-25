// SPDX-License-Identifier: MPL-2.0
#include "resources.hpp"
#include "audio.hpp"

#include <sstream>
#include <optional>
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

// Optional reader for the indexed, run-length packed pictures found in a local game install.
// Written from the observed byte layout; index 0 is transparent, other indices use the file palette.
Image decode_packed_picture(std::istream& input) {
    Bytes bytes(input);
    if (!bytes.equals(0, "IMG\x1a")) throw std::runtime_error("not a packed picture");
    const auto flags = bytes.little(8, 2);
    std::size_t pos = 10;
    std::array<Pixel, 256> palette{};
    if (flags & 0x8000u) {
        const auto count = bytes.little(pos, 2);
        pos += 2;
        if (count > 255) throw std::runtime_error("invalid picture palette");
        bytes.require(pos, static_cast<std::size_t>(count) * 3);
        for (unsigned i = 0; i < count; ++i)
            palette[i + 1] = {bytes.one(pos + i * 3), bytes.one(pos + i * 3 + 1), bytes.one(pos + i * 3 + 2), 255};
        pos += static_cast<std::size_t>(count) * 3;
    }
    palette[0].alpha = 0;
    const auto width = bytes.little(pos, 2), height = bytes.little(pos + 2, 2);
    pos = (pos + 4 + 3) & ~static_cast<std::size_t>(3);
    if (!width || !height || width > image_dimension_limit || height > image_dimension_limit ||
        static_cast<std::uint64_t>(width) * height > image_pixel_limit)
        throw std::runtime_error("unsupported picture size");
    const std::size_t total = static_cast<std::size_t>(width) * height;
    std::vector<std::uint8_t> indices;
    indices.reserve(total);
    if (flags & 0x4000u) {
        while (indices.size() < total) {
            const auto first = bytes.one(pos);
            if (first < 0x80) { indices.push_back(first); ++pos; continue; }
            const std::size_t offset = ((static_cast<unsigned>(first) << 8) | bytes.one(pos + 1)) & 0x7ffu;
            const unsigned length = (first & 0x78u) >> 3;
            std::size_t distance, count;
            if (length) { distance = offset + 1; count = length + 2; pos += 2; }
            else {
                if (!offset) break;
                distance = offset; count = bytes.one(pos + 2) + 0x12u; pos += 3;
            }
            if (distance > indices.size() || count > total - indices.size())
                throw std::runtime_error("invalid picture stream");
            for (std::size_t i = 0; i < count; ++i) indices.push_back(indices[indices.size() - distance]);
        }
        if (indices.size() != total) throw std::runtime_error("truncated picture stream");
    } else {
        bytes.require(pos, total);
        for (std::size_t i = 0; i < total; ++i) indices.push_back(bytes.one(pos + i));
    }
    Image image;
    image.width = width;
    image.height = height;
    image.pixels.resize(total);
    for (std::size_t i = 0; i < total; ++i) image.pixels[i] = palette[indices[i]];
    return image;
}


namespace {
struct LzOut { bool ok = false; std::vector<std::uint8_t> data; std::size_t end = 0; };

// Same run-length/back-reference stream as the packed pictures, decoded until its end marker.
LzOut lz_stream(const Bytes& bytes, std::size_t pos, std::size_t limit) {
    LzOut out;
    while (pos < limit) {
        const auto first = bytes.one(pos);
        if (first < 0x80) { out.data.push_back(first); ++pos; continue; }
        if (pos + 1 >= limit) return out;
        const std::size_t offset = ((static_cast<unsigned>(first) << 8) | bytes.one(pos + 1)) & 0x7ffu;
        const unsigned length = (first & 0x78u) >> 3;
        std::size_t distance, count;
        if (length) { distance = offset + 1; count = length + 2; pos += 2; }
        else {
            if (!offset) { out.ok = true; out.end = pos + 2; return out; }
            if (pos + 2 >= limit) return out;
            distance = offset; count = bytes.one(pos + 2) + 0x12u; pos += 3;
        }
        if (distance > out.data.size() || out.data.size() + count > (1u << 22)) return out;
        for (std::size_t i = 0; i < count; ++i) out.data.push_back(out.data[out.data.size() - distance]);
    }
    return out;
}

// Sprite banks (`.spr`) inside a `DIR` container, as laid out in the game's own files:
//   "SPR\x1a", u32 size, u8 bit depth, u8 flags, u16 colours, then `colours` RGB entries;
//   u16 blocks, padding to a multiple of four, then per block {u32 data offset, u32 unused, u32 decoded size};
//   u16 unused, u16 rate, u16 loop flags, u16 width, u16 height, u16 frames, then per frame
//   {u32 offset (block number in the top byte), u16 x0, y0, x1, y1}; the packed block streams follow.
// Every frame is returned on the full width x height canvas, so the canvas centre is the object's position.
std::vector<Image> decode_sprites_at(const Bytes& bytes, std::size_t start, std::size_t limit) {
    const auto bad = [] { throw std::runtime_error("unrecognised sprite bank layout"); };
    const bool packed_bank = bytes.one(start + 9) & 0x40u;  // otherwise no block table: pixels follow the frames
    const unsigned colors = bytes.little(start + 10, 2);
    if (colors > 255) bad();
    std::array<Pixel, 256> palette{};
    for (unsigned i = 0; i < colors; ++i)
        palette[i + 1] = {bytes.one(start + 12 + i * 3), bytes.one(start + 13 + i * 3), bytes.one(start + 14 + i * 3), 255};
    std::size_t at = 12 + static_cast<std::size_t>(colors) * 3;  // relative to the bank
    const unsigned blocks = packed_bank ? bytes.little(start + at, 2) : 0;
    if (packed_bank) {
        if (!blocks || blocks > 64) bad();
        at = (at + 2 + 3) & ~static_cast<std::size_t>(3);
    }
    const std::size_t block_table = start + at;
    at += 12u * blocks;
    const unsigned width = bytes.little(start + at + 6, 2), height = bytes.little(start + at + 8, 2),
                   count = bytes.little(start + at + 10, 2);
    if (!width || !height || width > 1024 || height > 1024 || !count || count > 1024) bad();
    const std::size_t frame_table = start + at + 12;
    const std::size_t data_start = frame_table + 12u * count;
    if (data_start > limit) bad();
    std::vector<std::uint8_t> data;
    std::vector<std::size_t> block_start;
    for (unsigned i = 0; i < blocks; ++i) {
        const std::size_t offset = bytes.little(block_table + 12 * i, 4), size = bytes.little(block_table + 12 * i + 8, 4);
        if (offset > limit - data_start) bad();
        const auto stream = lz_stream(bytes, data_start + offset, limit);
        if (!stream.ok || stream.data.size() < size || data.size() + size > (1u << 24)) bad();
        block_start.push_back(data.size());
        data.insert(data.end(), stream.data.begin(), stream.data.begin() + static_cast<std::ptrdiff_t>(size));
    }
    if (!packed_bank) {
        if (limit - data_start > (1u << 24)) bad();
        for (std::size_t i = data_start; i < limit; ++i) data.push_back(bytes.one(i));
        block_start.push_back(0);
    }
    std::vector<Image> frames;
    std::size_t total = 0;
    for (unsigned i = 0; i < count; ++i) {
        const std::size_t record = frame_table + 12 * i;
        const std::uint32_t packed = bytes.little(record, 4);
        const unsigned x0 = bytes.little(record + 4, 2), y0 = bytes.little(record + 6, 2),
                       x1 = bytes.little(record + 8, 2), y1 = bytes.little(record + 10, 2);
        const unsigned block = packed >> 24;
        if (block >= block_start.size() || x1 < x0 || y1 < y0 || x0 > width || y0 > height) bad();
        const std::size_t first = block_start[block] + (packed & 0xffffffu);
        const std::size_t box = static_cast<std::size_t>(x1 - x0) * (y1 - y0);
        total += static_cast<std::size_t>(width) * height;
        if (first > data.size() || box > data.size() - first || total > (1u << 24)) bad();
        Image image;
        image.width = width;
        image.height = height;
        image.pixels.assign(static_cast<std::size_t>(width) * height, Pixel{0, 0, 0, 0});
        for (unsigned y = y0; y < std::min(y1, height); ++y)
            for (unsigned x = x0; x < std::min(x1, width); ++x) {
                const auto index = data[first + static_cast<std::size_t>(y - y0) * (x1 - x0) + (x - x0)];
                if (index) image.pixels[static_cast<std::size_t>(y) * width + x] = palette[index];
            }
        frames.push_back(std::move(image));
    }
    return frames;
}

std::size_t sprite_table(const Bytes& bytes) {
    if (!bytes.equals(0, "DIR\x1a")) throw std::runtime_error("not a sprite container");
    const std::size_t table = bytes.little(8, 4);
    if (table > bytes.size()) throw std::runtime_error("invalid sprite container");
    return table;
}

// Banks in file order: the index used by numeric manifest entries.
std::vector<std::size_t> sprite_starts(const Bytes& bytes, std::size_t table) {
    std::vector<std::size_t> starts;
    for (std::size_t pos = 12; pos + 4 <= table; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) starts.push_back(pos);
    return starts;
}

// Looks `name` up in the container's hashed directory: u32 hash bits, one u32 chain head per bucket, then
// records {u32 next, u32 offset, u32 size, name}; chain offsets are relative to the directory.
std::pair<std::size_t, std::size_t> directory_entry(const Bytes& bytes, std::size_t table, const std::string& name) {
    const unsigned bits = bytes.little(table, 4);
    if (bits > 16) throw std::runtime_error("invalid sprite directory");
    std::size_t visited = 0;
    for (std::size_t bucket = 0; bucket < (std::size_t{1} << bits); ++bucket)
        for (std::size_t record = bytes.little(table + 4 + 4 * bucket, 4); record;
             record = bytes.little(table + record, 4)) {
            if (++visited > 65536) throw std::runtime_error("invalid sprite directory");
            if (table + record + 12 + name.size() < bytes.size() && bytes.equals(table + record + 12, name) &&
                !bytes.one(table + record + 12 + name.size()))
                return {bytes.little(table + record + 4, 4), bytes.little(table + record + 8, 4)};
        }
    throw std::runtime_error("entry not found in sprite container: " + name);
}

// A packed picture stored under `name` in the container (the weapon icons).
Image decode_container_picture(const Bytes& bytes, const std::string& name) {
    const std::size_t table = sprite_table(bytes);
    const auto [offset, size] = directory_entry(bytes, table, name);
    if (offset >= table || size > table - offset) throw std::runtime_error("invalid picture entry: " + name);
    std::string slice;
    slice.reserve(size);
    for (std::size_t i = 0; i < size; ++i) slice.push_back(static_cast<char>(bytes.one(offset + i)));
    std::istringstream stream(slice);
    return decode_packed_picture(stream);
}

std::optional<std::string> container_text(const Bytes& bytes, const std::string& name) {
    const std::size_t table = sprite_table(bytes);
    std::pair<std::size_t, std::size_t> entry;
    try {
        entry = directory_entry(bytes, table, name);
    } catch (const std::runtime_error&) {
        return std::nullopt;
    }
    const auto [offset, size] = entry;
    if (offset >= table || size > table - offset || size > 65536) throw std::runtime_error("invalid text entry: " + name);
    std::string text;
    text.reserve(size);
    for (std::size_t i = 0; i < size; ++i) text.push_back(static_cast<char>(bytes.one(offset + i)));
    return text;
}

Stamp stamp_of(const Image& image) {
    Stamp stamp;
    stamp.width = static_cast<int>(image.width);
    stamp.height = static_cast<int>(image.height);
    stamp.opaque.reserve(image.pixels.size());
    for (const auto& pixel : image.pixels) stamp.opaque.push_back(pixel.alpha >= 128);
    return stamp;
}

// Everything random maps need from a level theme; themes without an object index only provide textures.
void load_land_shapes(const Bytes& level, Theme& theme) {
    const auto index = container_text(level, "index.txt");
    if (!index) return;
    LandTheme& shapes = theme.shapes;
    shapes.grass_height = static_cast<int>(theme.edges.height);
    for (int column = 0; column < 128; ++column) {
        shapes.grass_first[column] = shapes.grass_height;
        shapes.grass_last[column] = -1;
        for (int y = 0; y < shapes.grass_height; ++y)
            if (theme.edges.pixels[static_cast<std::size_t>(y) * theme.edges.width + column].alpha >= 128) {
                shapes.grass_first[column] = std::min(shapes.grass_first[column], y);
                shapes.grass_last[column] = y;
            }
    }
    const char* const parts[3] = {"bridge-l.img", "bridge.img", "bridge-r.img"};
    for (int part = 0; part < 3; ++part) {
        theme.bridge[part] = decode_container_picture(level, parts[part]);
        shapes.bridge[part] = stamp_of(theme.bridge[part]);
    }
    std::istringstream names(*index);
    for (std::string name; shapes.objects.size() < 32 && names >> name && name != "!";) {
        for (char& c : name)  // the index spells some names in capitals
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        const auto info = container_text(level, name + ".inf");
        if (!info) throw std::runtime_error("level object without its description: " + name);
        std::istringstream fields(*info);
        int value[6];
        for (int& v : value)
            if (!(fields >> v)) throw std::runtime_error("invalid level object description: " + name);
        LandObject object;
        object.weight = value[0];
        object.direction = value[5];
        if (object.weight < 0 || object.weight > 10000 || object.direction < 0 || object.direction > 3)
            throw std::runtime_error("invalid level object description: " + name);
        theme.objects.push_back(decode_container_picture(level, name + ".img"));
        object.shape = stamp_of(theme.objects.back());
        shapes.objects.push_back(std::move(object));
    }
}

// A font stored under `name`: palette, 256 character codes, then line height, glyph count and one
// {x, y, width, height, offset} record per glyph, followed by the glyphs' palette indexes.
Font decode_container_font(const Bytes& bytes, const std::string& name) {
    const std::size_t table = sprite_table(bytes);
    const auto [start, size] = directory_entry(bytes, table, name);
    const auto bad = [&] { throw std::runtime_error("unrecognised font: " + name); };
    if (start >= table || size > table - start || size < 12 || !bytes.equals(start, "FNT\x1a")) bad();
    const unsigned colors = bytes.little(start + 10, 2);
    if (!colors || colors > 255) bad();
    const std::size_t map = 12 + static_cast<std::size_t>(colors) * 3;
    if (map + 260 > size) bad();
    Font font;
    font.line = static_cast<int>(bytes.little(start + map + 256, 2));
    const unsigned count = bytes.little(start + map + 258, 2);
    const std::size_t records = map + 260, data = records + 12u * count;
    if (!count || count > 255 || data > size || font.line < 1 || font.line > 64) bad();
    for (unsigned code = 0; code < 256; ++code) {
        const unsigned glyph = bytes.one(start + map + code);
        font.index[code] = static_cast<std::uint8_t>(glyph <= count ? glyph : 0);
    }
    for (unsigned i = 0; i < count; ++i) {
        const std::size_t record = start + records + 12 * i;
        const unsigned drop = bytes.little(record + 2, 2), width = bytes.little(record + 4, 2),
                       height = bytes.little(record + 6, 2), offset = bytes.little(record + 8, 4);
        if (width > 64 || height > 64 || drop > 64 || offset > size - data || width * height > size - data - offset) bad();
        Font::Glyph glyph;
        glyph.drop = static_cast<int>(drop);
        glyph.picture.width = width;
        glyph.picture.height = height;
        glyph.picture.pixels.assign(static_cast<std::size_t>(width) * height, Pixel{0, 0, 0, 0});
        for (unsigned p = 0; p < width * height; ++p) {
            const unsigned colour = bytes.one(start + data + offset + p);
            if (!colour) continue;
            if (colour > colors) bad();
            const std::size_t at = start + 12 + (colour - 1) * 3;
            glyph.picture.pixels[p] = {bytes.one(at), bytes.one(at + 1), bytes.one(at + 2), 255};
        }
        font.glyphs.push_back(std::move(glyph));
    }
    return font;
}

// `bank` is a file-order number or a directory name; `next` selects the banks that follow it.
std::vector<Image> decode_sprites(const Bytes& bytes, const std::string& bank, unsigned next) {
    const std::size_t table = sprite_table(bytes);
    const auto starts = sprite_starts(bytes, table);
    std::size_t index = 0;
    if (!bank.empty() && bank.find_first_not_of("0123456789") == std::string::npos) {
        index = std::stoul(bank);
    } else {
        const auto offset = directory_entry(bytes, table, bank).first;
        index = static_cast<std::size_t>(std::lower_bound(starts.begin(), starts.end(), offset) - starts.begin());
        if (index >= starts.size() || starts[index] != offset) throw std::runtime_error("not a sprite bank: " + bank);
    }
    index += next;
    if (index >= starts.size()) throw std::runtime_error("sprite bank not found");
    return decode_sprites_at(bytes, starts[index], index + 1 < starts.size() ? starts[index + 1] : table);
}
}

std::vector<Image> decode_sprite_bank(std::istream& input, unsigned bank) {
    return decode_sprites(Bytes(input), std::to_string(bank), 0);
}

std::vector<Image> decode_sprite_bank(std::istream& input, const std::string& bank, unsigned next) {
    return decode_sprites(Bytes(input), bank, next);
}

Image decode_picture(std::istream& input) {
    char magic[2] = {};
    input.read(magic, 2);
    const bool packed = input.gcount() == 2 && magic[0] == 'I' && magic[1] == 'M';
    input.clear();
    input.seekg(0);
    return packed ? decode_packed_picture(input) : decode_bitmap(input);
}

std::vector<std::uint8_t> terrain_mask_from_image(const Image& image) {
    if (!image.width || !image.height) throw std::invalid_argument("empty map picture");
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(world_width) * world_height, 0);
    for (int y = 0; y < world_height; ++y)
        for (int x = 0; x < world_width; ++x) {
            const auto sx = static_cast<std::size_t>(x) * image.width / world_width;
            const auto sy = static_cast<std::size_t>(y) * image.height / world_height;
            const Pixel& p = image.pixels[sy * image.width + sx];
            mask[static_cast<std::size_t>(y) * world_width + x] = p.alpha > 127 && p.red + p.green + p.blue > 48;
        }
    return mask;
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
        if (++line_number > 512 || line.size() > 4096)
            throw std::runtime_error("resource manifest too large");
        const std::string text = trim(line);
        if (text.empty() || text.front() == '#') continue;
        const auto equal = text.find('=');
        if (equal == std::string::npos) throw std::runtime_error("invalid resource entry at line " + std::to_string(line_number));
        const auto key = trim(std::string_view(text).substr(0, equal));
        const auto value = trim(std::string_view(text).substr(equal + 1));
        const auto bank_value = [&] {   // a sprite bank: its number in file order or its name (`wbrth1.spr`)
            return !value.empty() && value.size() <= 32 &&
                   value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-") == std::string::npos;
        };
        if (key.rfind("gfx.shot.", 0) == 0 || key.rfind("gfx.hold.", 0) == 0) {
            auto& table = key[4] == 's' ? manifest.gfx_shots : manifest.gfx_holds;
            const auto name = key.substr(9);
            if (name.empty() || name.size() > 32 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                table.count(name) || !bank_value())
                throw std::runtime_error("invalid or duplicate shot sprite entry");
            table[name] = value;
            continue;
        }
        if (key.rfind("gfx.icon.", 0) == 0) {   // weapon panel pictures, e.g. `lo\\bazooka.img`
            const auto name = key.substr(9);
            if (name.empty() || name.size() > 32 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                manifest.gfx_icons.count(name) || value.empty() || value.size() > 32 ||
                value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.\\-") != std::string::npos)
                throw std::runtime_error("invalid or duplicate weapon icon entry");
            manifest.gfx_icons[name] = value;
            continue;
        }
        if (key == "level.theme") {
            if (value.empty() || manifest.level_themes.size() >= 32) throw std::runtime_error("invalid level theme entry");
            manifest.level_themes.push_back(value);
            continue;
        }
        if (key.rfind("gfx.font.", 0) == 0) {
            const auto role = key.substr(9);
            if (role.empty() || role.size() > 32 || role.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                manifest.gfx_fonts.count(role) || value.empty() || value.size() > 32 ||
                value.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.") != std::string::npos)
                throw std::runtime_error("invalid or duplicate font entry");
            manifest.gfx_fonts[role] = value;
            continue;
        }
        if (key.rfind("sound.cue.", 0) == 0) {   // front-end cues: step, tick, select
            const auto name = key.substr(10);
            if ((name != "step" && name != "tick" && name != "select" && name != "splash" && name != "drill" && name != "torch" &&
                 name != "jet" && name != "collect" && name != "sudden" && name != "crate") || manifest.cue_sounds.count(name) ||
                !relative_resource_path(value))
                throw std::runtime_error("invalid or duplicate sound cue entry");
            manifest.cue_sounds[name] = value;
            continue;
        }
        if (key.rfind("sound.", 0) == 0 && key.find('.', 6) != std::string::npos) {   // sound.<event>.<weapon>
            const auto rest = key.substr(6);
            const auto dot = rest.find('.');
            const auto event = rest.substr(0, dot), weapon = rest.substr(dot + 1);
            static const std::array<std::string_view, 5> events{"launch", "bounce", "split", "explosion", "damage"};
            if (std::find(events.begin(), events.end(), event) == events.end() || weapon.empty() || weapon.size() > 32 ||
                weapon.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                manifest.weapon_sounds.count(rest) || !relative_resource_path(value) || manifest.weapon_sounds.size() >= 200)
                throw std::runtime_error("invalid or duplicate weapon sound entry");
            manifest.weapon_sounds[rest] = value;
            continue;
        }
        const std::pair<std::string_view, std::string*> banks[] = {
            {"gfx.unit_bank", &manifest.gfx_unit_bank}, {"gfx.walk_bank", &manifest.gfx_walk_bank},
            {"gfx.jump_bank", &manifest.gfx_jump_bank}, {"gfx.fall_bank", &manifest.gfx_fall_bank},
            {"gfx.blast_bank", &manifest.gfx_blast_bank}, {"gfx.smoke_bank", &manifest.gfx_smoke_bank},
            {"gfx.cloud_bank", &manifest.gfx_cloud_bank}, {"gfx.arrow_bank", &manifest.gfx_arrow_bank},
            {"gfx.ring_bank", &manifest.gfx_ring_bank}, {"gfx.flame_bank", &manifest.gfx_flame_bank},
            {"gfx.fly_bank", &manifest.gfx_fly_bank}, {"gfx.winner_bank", &manifest.gfx_winner_bank},
            {"gfx.fidget1_bank", &manifest.gfx_fidget_bank[0]}, {"gfx.fidget2_bank", &manifest.gfx_fidget_bank[1]},
            {"gfx.fidget3_bank", &manifest.gfx_fidget_bank[2]}, {"gfx.fidget4_bank", &manifest.gfx_fidget_bank[3]},
            {"gfx.word1_bank", &manifest.gfx_word_bank[0]}, {"gfx.word2_bank", &manifest.gfx_word_bank[1]},
            {"gfx.word3_bank", &manifest.gfx_word_bank[2]}, {"gfx.word4_bank", &manifest.gfx_word_bank[3]},
            {"gfx.crosshair_bank", &manifest.gfx_crosshair_bank},
            {"gfx.grave_bank", &manifest.gfx_grave_bank}, {"gfx.charge_bank", &manifest.gfx_charge_bank},
            {"gfx.barrel_bank", &manifest.gfx_barrel_bank},
            {"gfx.target_bank", &manifest.gfx_target_bank},
            {"gfx.mine_bank", &manifest.gfx_mine_bank}, {"gfx.mine_on_bank", &manifest.gfx_mine_on_bank},
            {"gfx.crate_weapon_bank", &manifest.gfx_crate_bank[0]}, {"gfx.crate_health_bank", &manifest.gfx_crate_bank[1]},
            {"gfx.crate_utility_bank", &manifest.gfx_crate_bank[2]},
            {"gfx.crate_weapon_fall_bank", &manifest.gfx_crate_fall_bank[0]},
            {"gfx.crate_health_fall_bank", &manifest.gfx_crate_fall_bank[1]},
            {"gfx.crate_utility_fall_bank", &manifest.gfx_crate_fall_bank[2]}};
        const auto bank = std::find_if(std::begin(banks), std::end(banks), [&](const auto& entry) { return entry.first == key; });
        if (bank != std::end(banks)) {
            if (!bank->second->empty() || !bank_value()) throw std::runtime_error("invalid or duplicate sprite bank");
            *bank->second = value;
            continue;
        }
        if (key == "image.background_mode") {
            if (has_mode || (value != "cover" && value != "tile"))
                throw std::runtime_error("invalid or duplicate background mode");
            manifest.background_mode = value == "tile" ? BackgroundMode::tile : BackgroundMode::cover;
            has_mode = true;
            continue;
        }
        if (!relative_resource_path(value)) throw std::runtime_error("invalid relative resource path");
        if (key.compare(0, 11, "image.menu.") == 0 && key.size() > 11) {
            if (!manifest.menu_images.emplace(key.substr(11), value).second)
                throw std::runtime_error("unknown or duplicate resource key: " + key);
            continue;
        }
        if (key.compare(0, 9, "gfx.pose.") == 0 && key.size() > 9) {
            if (manifest.pose_banks.size() >= 16 || !manifest.pose_banks.emplace(key.substr(9), value).second)
                throw std::runtime_error("unknown or duplicate resource key: " + key);
            continue;
        }
        std::string* destination = nullptr;
        if (key == "image.background") destination = &manifest.background;
        else if (key == "music.ingame") destination = &manifest.music;
        else if (key == "image.sprites") destination = &manifest.sprites;
        else if (key == "image.soil") destination = &manifest.soil;
        else if (key == "level.water") destination = &manifest.level_water;
        else if (key.size() == 11 && key.compare(0, 10, "image.flag") == 0 && key[10] >= '1' && key[10] <= '6')
            destination = &manifest.flags[key[10] - '1'];
        else if (key == "gfx.dir") destination = &manifest.gfx_dir;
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

// The level container's first sprite bank is the distant-objects layer: raw (uncompressed) 8-bit rows, palette index 0
// transparent, the picture width in the frame table. It is composed over a sky gradient into one play-field backdrop
// (the container's own gradient bank is not decoded yet, so the sky colours are an approximation).
ResourcePack load_resources(const ResourceManifest& manifest, const ResourceOpener& open) {
    ResourcePack pack;
    pack.background_mode = manifest.background_mode;
    for (std::size_t i = 0; i < manifest.sounds.size(); ++i) {
        if (manifest.sounds[i].empty()) continue;
        auto file = open(manifest.sounds[i]);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.sounds[i]);
        pack.sounds[i] = decode_wave_effect(*file);
    }
    for (const auto& [name, path] : manifest.cue_sounds) {
        auto file = open(path);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + path);
        pack.cue_sounds[name] = decode_wave_effect(*file);
    }
    for (const auto& [key, path] : manifest.weapon_sounds) {
        auto file = open(path);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + path);
        pack.weapon_sounds[key] = decode_wave_effect(*file);
    }
    if (!manifest.background.empty()) {
        auto file = open(manifest.background);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.background);
        pack.background = decode_picture(*file);
    }
    for (const auto& [name, path] : manifest.menu_images) {
        auto file = open(path);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + path);
        pack.menu_images[name] = decode_picture(*file);
    }
    for (int team = 0; team < 6; ++team) {
        if (manifest.flags[team].empty()) continue;
        auto file = open(manifest.flags[team]);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.flags[team]);
        pack.flags[team] = decode_picture(*file);
    }
    for (const auto& path : manifest.level_themes) {
        auto file = open(path);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + path);
        const Bytes level(*file);
        Theme theme;
        theme.land = decode_container_picture(level, "text.img");
        theme.edges = decode_container_picture(level, "grass.img");
        theme.sky = decode_container_picture(level, "gradient.img");
        theme.back = decode_sprites(level, "back.spr", 0);
        theme.debris = decode_sprites(level, "debris.spr", 0);
        if (theme.edges.width <= 128 || !theme.edges.height || theme.edges.height > 128 || !theme.land.width || !theme.land.height)
            throw std::runtime_error("unsupported level theme: " + path);
        load_land_shapes(level, theme);
        pack.themes.push_back(std::move(theme));
    }
    if (!manifest.level_water.empty()) {
        auto file = open(manifest.level_water);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.level_water);
        const Bytes water(*file);
        pack.water_frames = decode_sprites(water, "layer\\layer.spr", 0);
        const Image fill = decode_container_picture(water, "fill.img");
        if (fill.pixels.empty()) throw std::runtime_error("empty water fill");
        pack.water_fill = fill.pixels.front();
    }
    if (!manifest.sprites.empty()) {
        auto file = open(manifest.sprites);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.sprites);
        pack.sprites = decode_bitmap(*file);
    }
    if (!manifest.gfx_dir.empty()) {
        auto file = open(manifest.gfx_dir);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
        const Bytes gfx(*file);
        const auto load = [&](const std::string& bank, std::vector<Image>& frames, unsigned next = 0) {
            if (!bank.empty()) frames = decode_sprites(gfx, bank, next);
        };
        load(manifest.gfx_unit_bank, pack.unit_frames);
        load(manifest.gfx_walk_bank, pack.walk_frames);
        load(manifest.gfx_jump_bank, pack.jump_frames);
        load(manifest.gfx_fall_bank, pack.fall_frames);
        load(manifest.gfx_barrel_bank, pack.barrel_frames);
        load(manifest.gfx_target_bank, pack.target_frames);
        load(manifest.gfx_mine_bank, pack.mine_frames);
        load(manifest.gfx_mine_on_bank, pack.mine_on_frames);
        for (std::size_t kind = 0; kind < 3; ++kind) {
            load(manifest.gfx_crate_bank[kind], pack.crate_frames[kind]);
            load(manifest.gfx_crate_fall_bank[kind], pack.crate_fall_frames[kind]);
        }
        load(manifest.gfx_blast_bank, pack.blast_frames);
        load(manifest.gfx_smoke_bank, pack.smoke_frames);
        load(manifest.gfx_ring_bank, pack.ring_frames);
        load(manifest.gfx_flame_bank, pack.flame_frames);
        load(manifest.gfx_fly_bank, pack.fly_frames);
        for (const auto& [name, bank] : manifest.pose_banks) load(bank, pack.pose_frames[name]);
        load(manifest.gfx_winner_bank, pack.winner_frames);
        for (std::size_t i = 0; i < 4; ++i) load(manifest.gfx_fidget_bank[i], pack.fidget_frames[i]);
        for (std::size_t i = 0; i < 4; ++i) load(manifest.gfx_word_bank[i], pack.word_frames[i]);
        load(manifest.gfx_charge_bank, pack.charge_frames);
        for (unsigned size = 0; size < 3; ++size) load(manifest.gfx_cloud_bank, pack.cloud_frames[size], size);
        for (unsigned team = 0; team < 6; ++team) {   // team-colour sets are consecutive banks: red, blue, green, yellow, ...
            load(manifest.gfx_arrow_bank, pack.arrow_frames[team], team);
            load(manifest.gfx_crosshair_bank, pack.crosshair_frames[team], team);
            load(manifest.gfx_grave_bank, pack.grave_frames[team], team);
        }
        for (const auto& [weapon, bank] : manifest.gfx_shots) load(bank, pack.shot_frames[weapon]);
        for (const auto& [weapon, bank] : manifest.gfx_holds) load(bank, pack.hold_frames[weapon]);
        for (const auto& [weapon, name] : manifest.gfx_icons) pack.icons[weapon] = decode_container_picture(gfx, name);
        for (const auto& [role, name] : manifest.gfx_fonts) pack.fonts[role] = decode_container_font(gfx, name);
    }
    if (!manifest.soil.empty()) {
        auto file = open(manifest.soil);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.soil);
        pack.soil = decode_picture(*file);
    }
    if (!manifest.music.empty()) {
        auto file = open(manifest.music);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.music);
        pack.music = std::make_shared<MusicStream>(std::move(file));  // header only; audio streams later
    }
    return pack;
}

}
