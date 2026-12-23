// SPDX-License-Identifier: MPL-2.0
#include "resources.hpp"
#include "audio.hpp"

#include <sstream>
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

struct Layer { unsigned x0, y0, width, height; std::size_t at; };

bool assign_layers(const std::vector<std::vector<std::uint8_t>>& frames,
                   const std::vector<std::array<unsigned, 4>>& entries, std::size_t skip,
                   std::vector<std::vector<Layer>>& result) {
    std::size_t k = skip;
    result.clear();
    for (const auto& frame : frames) {
        std::vector<Layer> layers;
        std::size_t at = 0;
        while (at < frame.size()) {
            if (k >= entries.size()) return false;
            const auto& e = entries[k];
            if (e[2] <= e[0] || e[3] <= e[1]) return false;
            const std::size_t w = e[2] - e[0], h = e[3] - e[1];
            if (at + w * h > frame.size()) return false;
            layers.push_back({e[0], e[1], static_cast<unsigned>(w), static_cast<unsigned>(h), at});
            at += w * h;
            ++k;
        }
        result.push_back(std::move(layers));
    }
    return k + 1 >= entries.size();
}
}

std::vector<Image> decode_sprite_bank(std::istream& input, unsigned bank) {
    Bytes bytes(input);
    if (!bytes.equals(0, "DIR\x1a")) throw std::runtime_error("not a sprite container");
    const std::size_t table = bytes.little(8, 4);
    if (table > bytes.size()) throw std::runtime_error("invalid sprite container");
    std::size_t start = 0, found = 0;
    bool have = false;
    for (std::size_t pos = 12; pos + 4 <= table; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) {
            if (found++ == bank) { start = pos; have = true; break; }
        }
    if (!have) throw std::runtime_error("sprite bank not found");
    std::size_t limit = table;
    for (std::size_t pos = start + 4; pos + 4 <= table; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) { limit = pos; break; }
    const unsigned colors = bytes.little(start + 10, 2);
    const std::size_t base = start + 12 + static_cast<std::size_t>(colors) * 3;
    const unsigned frame_count = bytes.little(base, 2);
    if (!frame_count || frame_count > 400) throw std::runtime_error("invalid sprite bank");
    std::array<Pixel, 256> palette{};
    for (unsigned i = 0; i < colors && i < 255; ++i)
        palette[i + 1] = {bytes.one(start + 12 + i * 3), bytes.one(start + 13 + i * 3), bytes.one(start + 14 + i * 3), 255};
    for (std::size_t record = base + 1; record < base + 5; ++record)
        for (std::size_t field = 0; field < 9; ++field) {
            std::vector<std::size_t> offsets;
            bool good = true;
            for (unsigned i = 0; i < frame_count && good; ++i) {
                if (record + 12 * i + field + 4 > limit) { good = false; break; }
                offsets.push_back(bytes.little(record + 12 * i + field, 4));
                if (i && offsets[i] <= offsets[i - 1]) good = false;
            }
            if (!good || offsets[0] != 0) continue;
            const std::size_t low = record + 12u * frame_count;
            for (std::size_t first = low; first < std::min(limit, low + 16000); ++first) {
                const auto probe = lz_stream(bytes, first, limit);
                if (!probe.ok) continue;
                if (frame_count > 1 ? first + offsets[1] != probe.end : limit - probe.end > 8) continue;
                std::vector<std::vector<std::uint8_t>> frames;
                bool decoded = true;
                for (unsigned i = 0; i < frame_count && decoded; ++i) {
                    auto one = lz_stream(bytes, first + offsets[i], limit);
                    decoded = one.ok;
                    if (decoded) frames.push_back(std::move(one.data));
                }
                if (!decoded) continue;
                for (std::size_t lead = 0; lead < 40; ++lead) {
                    if (first <= low + lead || (first - low - lead) % 12) continue;
                    const std::size_t count = (first - low - lead) / 12;
                    std::vector<std::array<unsigned, 4>> entries;
                    for (std::size_t j = 0; j < count; ++j) {
                        const std::size_t at = low + lead + 12 * j + 4;
                        entries.push_back({bytes.little(at, 2), bytes.little(at + 2, 2), bytes.little(at + 4, 2), bytes.little(at + 6, 2)});
                    }
                    for (std::size_t skip = 0; skip < 4; ++skip) {
                        std::vector<std::vector<Layer>> layers;
                        if (!assign_layers(frames, entries, skip, layers)) continue;
                        std::vector<Image> pictures;
                        for (std::size_t f = 0; f < frames.size(); ++f) {
                            unsigned width = 0, height = 0;
                            for (const auto& l : layers[f]) { width = std::max(width, l.x0 + l.width); height = std::max(height, l.y0 + l.height); }
                            if (!width || !height || width > 1024 || height > 1024) throw std::runtime_error("unsupported sprite size");
                            Image image;
                            image.width = width;
                            image.height = height;
                            image.pixels.assign(static_cast<std::size_t>(width) * height, Pixel{0, 0, 0, 0});
                            for (const auto& l : layers[f])
                                for (unsigned y = 0; y < l.height; ++y)
                                    for (unsigned x = 0; x < l.width; ++x) {
                                        const auto index = frames[f][l.at + static_cast<std::size_t>(y) * l.width + x];
                                        if (index) image.pixels[static_cast<std::size_t>(l.y0 + y) * width + l.x0 + x] = palette[index];
                                    }
                            pictures.push_back(std::move(image));
                        }
                        return pictures;
                    }
                }
            }
        }
    throw std::runtime_error("unrecognised sprite bank layout");
}

// Smoke banks (`smklt*`, `smkdrk*`): their frame table is a list of boxes (x0, y0, x1, y1, running end offset
// in the decoded stream), and from the middle of the animation the stream start sits a few pixels before the
// recorded offset. Every frame is aligned so that the round puff comes out left-right symmetric.
std::vector<Image> decode_smoke_bank(std::istream& input, unsigned bank) {
    Bytes bytes(input);
    if (!bytes.equals(0, "DIR\x1a")) throw std::runtime_error("not a sprite container");
    const std::size_t table_end = bytes.little(8, 4);
    if (table_end > bytes.size()) throw std::runtime_error("invalid sprite container");
    std::size_t start = 0, found = 0;
    bool have = false;
    for (std::size_t pos = 12; pos + 4 <= table_end; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) {
            if (found++ == bank) { start = pos; have = true; break; }
        }
    if (!have) throw std::runtime_error("sprite bank not found");
    std::size_t limit = table_end;
    for (std::size_t pos = start + 4; pos + 4 <= table_end; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) { limit = pos; break; }
    const unsigned colors = bytes.little(start + 10, 2);
    const std::size_t base = start + 12 + static_cast<std::size_t>(colors) * 3;
    std::array<Pixel, 256> palette{};
    for (unsigned i = 0; i < colors && i < 255; ++i)
        palette[i + 1] = {bytes.one(start + 12 + i * 3), bytes.one(start + 13 + i * 3), bytes.one(start + 14 + i * 3), 255};
    for (std::size_t table = base + 8; table < base + 80; ++table) {
        std::vector<std::array<unsigned, 5>> boxes;
        std::size_t previous_end = 0;
        for (std::size_t at = table; at + 12 <= limit; at += 12) {
            const unsigned x0 = bytes.little(at, 2), y0 = bytes.little(at + 2, 2), x1 = bytes.little(at + 4, 2),
                           y1 = bytes.little(at + 6, 2), end = bytes.little(at + 8, 4);
            if (x1 <= x0 || y1 <= y0 || x1 > 256 || y1 > 256) break;
            if (end - previous_end != (x1 - x0) * (y1 - y0) || end <= previous_end) break;
            boxes.push_back({x0, y0, x1, y1, end});
            previous_end = end;
        }
        if (boxes.size() < 4) continue;
        const std::size_t after = table + 12 * boxes.size();
        for (std::size_t gap = 0; gap <= 16; ++gap) {
            const auto probe = lz_stream(bytes, after + gap, limit);
            if (!probe.ok || probe.data.size() < previous_end || probe.data.size() > previous_end + 40 || limit - probe.end > 16)
                continue;
            std::vector<Image> frames;
            std::size_t before = 0;
            for (const auto& box : boxes) {
                const unsigned width = box[2] - box[0], height = box[3] - box[1];
                std::size_t best_start = before, best_score = ~std::size_t{0};
                for (std::size_t back = 0; back <= std::min<std::size_t>(width, 8) && back <= before; ++back) {
                    const std::size_t at = before - back;
                    std::size_t score = 0;
                    for (unsigned y = 0; y < height; ++y)
                        for (unsigned x = 0; x < width / 2; ++x) {
                            const auto left = at + y * width + x, right = at + y * width + width - 1 - x;
                            const bool a = left < probe.data.size() && probe.data[left], b = right < probe.data.size() && probe.data[right];
                            score += a != b;
                        }
                    if (score < best_score) { best_score = score; best_start = at; }
                }
                Image image;
                image.width = width;
                image.height = height;
                image.pixels.assign(static_cast<std::size_t>(width) * height, Pixel{0, 0, 0, 0});
                for (std::size_t i = 0; i < image.pixels.size() && best_start + i < probe.data.size(); ++i)
                    if (probe.data[best_start + i]) image.pixels[i] = palette[probe.data[best_start + i]];
                frames.push_back(std::move(image));
                before = box[4];
            }
            return frames;
        }
    }
    throw std::runtime_error("unrecognised smoke bank layout");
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
        if (++line_number > 128 || line.size() > 4096)
            throw std::runtime_error("resource manifest too large");
        const std::string text = trim(line);
        if (text.empty() || text.front() == '#') continue;
        const auto equal = text.find('=');
        if (equal == std::string::npos) throw std::runtime_error("invalid resource entry at line " + std::to_string(line_number));
        const auto key = trim(std::string_view(text).substr(0, equal));
        const auto value = trim(std::string_view(text).substr(equal + 1));
        if (key.rfind("gfx.shot.", 0) == 0 || key.rfind("gfx.hold.", 0) == 0) {
            auto& table = key[4] == 's' ? manifest.gfx_shots : manifest.gfx_holds;
            const auto name = key.substr(9);
            if (name.empty() || name.size() > 32 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
                table.count(name) || value.empty() || value.size() > 4 ||
                value.find_first_not_of("0123456789") != std::string::npos)
                throw std::runtime_error("invalid or duplicate shot sprite entry");
            table[name] = std::stoi(value);
            continue;
        }
        if (key.rfind("sound.cue.", 0) == 0) {   // front-end cues: step, tick, select
            const auto name = key.substr(10);
            if ((name != "step" && name != "tick" && name != "select") || manifest.cue_sounds.count(name) ||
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
        if (key == "gfx.unit_bank" || key == "gfx.blast_bank" || key == "gfx.walk_bank" || key == "gfx.air_bank" ||
            key == "gfx.smoke_bank" || key == "gfx.cloud_bank" || key == "gfx.arrow_bank" || key == "gfx.barrel_bank" || key == "gfx.mine_bank" || key == "gfx.mine_on_bank") {
            int& bank = key == "gfx.unit_bank" ? manifest.gfx_unit_bank : key == "gfx.blast_bank" ? manifest.gfx_blast_bank :
                        key == "gfx.cloud_bank" ? manifest.gfx_cloud_bank : key == "gfx.arrow_bank" ? manifest.gfx_arrow_bank : key == "gfx.barrel_bank" ? manifest.gfx_barrel_bank : key == "gfx.mine_bank" ? manifest.gfx_mine_bank :
                        key == "gfx.mine_on_bank" ? manifest.gfx_mine_on_bank :
                        key == "gfx.smoke_bank" ? manifest.gfx_smoke_bank :
                        key == "gfx.walk_bank" ? manifest.gfx_walk_bank : manifest.gfx_air_bank;
            if (bank >= 0 || value.empty() || value.size() > 4 ||
                value.find_first_not_of("0123456789") != std::string::npos)
                throw std::runtime_error("invalid or duplicate sprite bank");
            bank = std::stoi(value);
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
        std::string* destination = nullptr;
        if (key == "image.background") destination = &manifest.background;
        else if (key == "music.ingame") destination = &manifest.music;
        else if (key == "image.sprites") destination = &manifest.sprites;
        else if (key == "image.soil") destination = &manifest.soil;
        else if (key == "image.level_back") destination = &manifest.level_back;
        else if (key == "image.level_grass") destination = &manifest.level_grass;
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
Image decode_level_backdrop(std::istream& input) {
    Bytes bytes(input);
    if (!bytes.equals(0, "DIR\x1a")) throw std::runtime_error("not a level container");
    const std::size_t table = bytes.little(8, 4);
    if (table > bytes.size()) throw std::runtime_error("invalid level container");
    std::size_t start = 0;
    bool have = false;
    for (std::size_t pos = 12; pos + 4 <= table; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) { start = pos; have = true; break; }
    if (!have) throw std::runtime_error("level backdrop not found");
    std::size_t limit = table;
    for (std::size_t pos = start + 4; pos + 4 <= table; ++pos)
        if (bytes.equals(pos, "SPR\x1a")) { limit = pos; break; }
    const unsigned colors = bytes.little(start + 10, 2);
    const std::size_t base = start + 12 + static_cast<std::size_t>(colors) * 3;
    const unsigned width = bytes.little(base + 6, 2);
    constexpr std::size_t lead = 24;
    if (!width || width > 1024 || base + lead >= limit) throw std::runtime_error("unsupported level backdrop");
    const unsigned height = static_cast<unsigned>((limit - base - lead) / width);
    if (!height || height > 1024) throw std::runtime_error("unsupported level backdrop");
    constexpr unsigned out_w = 960, out_h = 540;
    Image image;
    image.width = out_w;
    image.height = out_h;
    image.pixels.resize(static_cast<std::size_t>(out_w) * out_h);
    for (unsigned y = 0; y < out_h; ++y) {  // sky: deep blue at the top, pale towards the horizon
        const double t = static_cast<double>(y) / out_h;
        const Pixel sky{static_cast<std::uint8_t>(24 + 96 * t), static_cast<std::uint8_t>(52 + 112 * t),
                        static_cast<std::uint8_t>(118 + 90 * t), 255};
        for (unsigned x = 0; x < out_w; ++x) image.pixels[static_cast<std::size_t>(y) * out_w + x] = sky;
    }
    const double scale = static_cast<double>(out_w) / width;
    const unsigned scaled_h = static_cast<unsigned>(height * scale);
    const unsigned top = out_h > scaled_h + 40 ? out_h - scaled_h - 40 : 0;
    for (unsigned y = 0; y < scaled_h && top + y < out_h; ++y)
        for (unsigned x = 0; x < out_w; ++x) {
            const unsigned sx = std::min(width - 1, static_cast<unsigned>(x / scale));
            const unsigned sy = std::min(height - 1, static_cast<unsigned>(y / scale));
            const unsigned index = bytes.one(base + lead + static_cast<std::size_t>(sy) * width + sx);
            if (!index || index > colors) continue;
            const std::size_t at = start + 12 + (index - 1) * 3;
            image.pixels[static_cast<std::size_t>(top + y) * out_w + x] = {bytes.one(at), bytes.one(at + 1), bytes.one(at + 2), 255};
        }
    return image;
}

// Picture stored under `name` in a level container (24-byte table records: offset, size, 16-byte name).
Image decode_level_picture(std::istream& input, const std::string& name) {
    Bytes bytes(input);
    if (!bytes.equals(0, "DIR\x1a")) throw std::runtime_error("not a level container");
    const std::size_t table = bytes.little(8, 4);
    if (table > bytes.size()) throw std::runtime_error("invalid level container");
    for (std::size_t at = table + 8; at + name.size() < bytes.size(); ++at) {  // records: offset, size, then the name
        if (!bytes.equals(at, name) || bytes.one(at + name.size())) continue;
        const std::size_t offset = bytes.little(at - 8, 4), size = bytes.little(at - 4, 4);
        if (offset >= table || size > table - offset) continue;
        std::string slice;
        for (std::size_t i = 0; i < size; ++i) slice.push_back(static_cast<char>(bytes.one(offset + i)));
        std::istringstream stream(slice);
        return decode_picture(stream);
    }
    throw std::runtime_error("level picture not found: " + name);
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
    if (!manifest.level_back.empty() && manifest.background.empty()) {
        auto file = open(manifest.level_back);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.level_back);
        pack.background = decode_level_backdrop(*file);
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
    if (!manifest.level_grass.empty()) {
        auto file = open(manifest.level_grass);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.level_grass);
        const Image edge = decode_level_picture(*file, "grass.img");
        if (edge.width >= 64 && edge.height >= 12) {  // the left piece: eight opaque rows below the wavy top
            Image strip;
            strip.width = 64;
            strip.height = 8;
            for (unsigned y = 4; y < 12; ++y)
                for (unsigned x = 0; x < 64; ++x) strip.pixels.push_back(edge.pixels[static_cast<std::size_t>(y) * edge.width + x]);
            pack.grass = std::move(strip);
        }
        if (edge.width >= 128 && edge.height >= 12) {  // the right piece: the underside, eight opaque rows above its wavy bottom
            Image strip;
            strip.width = 64;
            strip.height = 8;
            for (unsigned y = 4; y < 12; ++y)
                for (unsigned x = 64; x < 128; ++x) strip.pixels.push_back(edge.pixels[static_cast<std::size_t>(y) * edge.width + x]);
            pack.grass_under = std::move(strip);
        }
    }
    if (!manifest.sprites.empty()) {
        auto file = open(manifest.sprites);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.sprites);
        pack.sprites = decode_bitmap(*file);
    }
    if (!manifest.gfx_dir.empty() && manifest.gfx_unit_bank >= 0) {
        auto file = open(manifest.gfx_dir);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
        pack.unit_frames = decode_sprite_bank(*file, static_cast<unsigned>(manifest.gfx_unit_bank));
        try {   // the container lists each pose followed by its look-up and look-down variants
            auto again = open(manifest.gfx_dir);
            if (again && *again) pack.unit_up_frames = decode_sprite_bank(*again, static_cast<unsigned>(manifest.gfx_unit_bank) + 1);
        } catch (const std::exception&) {}
    }
    for (auto [bank, frames] : {std::pair<int, std::vector<Image>*>{manifest.gfx_walk_bank, &pack.walk_frames},
                                std::pair<int, std::vector<Image>*>{manifest.gfx_air_bank, &pack.air_frames},
                                std::pair<int, std::vector<Image>*>{manifest.gfx_barrel_bank, &pack.barrel_frames},
                                std::pair<int, std::vector<Image>*>{manifest.gfx_mine_bank, &pack.mine_frames},
                                std::pair<int, std::vector<Image>*>{manifest.gfx_mine_on_bank, &pack.mine_on_frames}}) {
        if (manifest.gfx_dir.empty() || bank < 0) continue;
        auto file = open(manifest.gfx_dir);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
        *frames = decode_sprite_bank(*file, static_cast<unsigned>(bank));
    }
    if (!manifest.gfx_dir.empty() && manifest.gfx_cloud_bank >= 0)
        for (int size = 0; size < 3; ++size) {
            auto file = open(manifest.gfx_dir);
            if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
            try { pack.cloud_frames[size] = decode_sprite_bank(*file, static_cast<unsigned>(manifest.gfx_cloud_bank + size)); }
            catch (const std::exception&) {}
        }
    if (!manifest.gfx_dir.empty() && manifest.gfx_arrow_bank >= 0)
        for (int team = 0; team < 6; ++team) {
            auto file = open(manifest.gfx_dir);
            if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
            try { pack.arrow_frames[team] = decode_sprite_bank(*file, static_cast<unsigned>(manifest.gfx_arrow_bank + team)); }
            catch (const std::exception&) {}
        }
    if (!manifest.gfx_dir.empty())
        for (const auto& shot : manifest.gfx_shots) {
            auto file = open(manifest.gfx_dir);
            if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
            pack.shot_frames[shot.first] = decode_sprite_bank(*file, static_cast<unsigned>(shot.second));
        }
    if (!manifest.gfx_dir.empty())
        for (const auto& hold : manifest.gfx_holds) {
            auto file = open(manifest.gfx_dir);
            if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
            pack.hold_frames[hold.first] = decode_sprite_bank(*file, static_cast<unsigned>(hold.second));
        }
    if (!manifest.gfx_dir.empty() && manifest.gfx_blast_bank >= 0) {
        auto file = open(manifest.gfx_dir);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
        pack.blast_frames = decode_sprite_bank(*file, static_cast<unsigned>(manifest.gfx_blast_bank));
    }
    if (!manifest.gfx_dir.empty() && manifest.gfx_smoke_bank >= 0) {
        auto file = open(manifest.gfx_dir);
        if (!file || !*file) throw std::runtime_error("cannot open resource: " + manifest.gfx_dir);
        pack.smoke_frames = decode_smoke_bank(*file, static_cast<unsigned>(manifest.gfx_smoke_bank));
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
