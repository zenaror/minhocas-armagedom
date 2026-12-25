// SPDX-License-Identifier: MPL-2.0
#include "landgen.hpp"

#include "world.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace artillery {
namespace {

using std::int32_t;
using std::int64_t;
using std::uint32_t;
using std::uint64_t;

uint32_t next_state(uint32_t state) { return state * 0x19660du + 0x3c6ef35fu; }

int32_t fixed_mul(int32_t a, int32_t b) { return static_cast<int32_t>((static_cast<int64_t>(a) * b) >> 16); }

uint32_t isqrt(uint32_t value) {
    uint32_t root = 0;
    for (uint32_t bit = 1u << 30; bit; bit >>= 2) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    return root;
}

int top_bit(uint32_t value) {
    int bit = 0;
    while (value >>= 1) ++bit;
    return bit;
}

// Square root of a 64-bit value as the reference computes it: 14 bits of mantissa below the leading one, no
// interpolation. The length of a segment decides where it splits, so the rounding has to match.
uint32_t fixed_length(int32_t dx, int32_t dy) {
    const uint64_t value = static_cast<uint64_t>(static_cast<int64_t>(dx) * dx) +
                           static_cast<uint64_t>(static_cast<int64_t>(dy) * dy);
    const auto high = static_cast<uint32_t>(value >> 32), low = static_cast<uint32_t>(value);
    const auto root = [](uint32_t index, bool doubled) { return isqrt(doubled ? 2 * (0x4000 + index) : 0x4000 + index); };
    if (!high) {
        if (!low) return 0;
        const int shift = top_bit(low) - 14;
        if (shift < 0) {
            const uint32_t index = (low << -shift) & 0x3fff;
            const int half = 1 - shift;
            return root(index, !(half & 1)) >> (half >> 1);
        }
        const uint32_t index = (low >> shift) & 0x3fff;
        return root(index, shift & 1) << (shift >> 1);
    }
    const int shift = top_bit(high) - 14;
    if (shift < 0) {
        const uint32_t index = ((high << -shift) | (low >> (32 + shift))) & 0x3fff;
        const int half = 1 - shift;
        return (root(index, !(half & 1)) << 16) >> (half >> 1);
    }
    const uint32_t index = (high >> shift) & 0x3fff;
    return (root(index, shift & 1) << 16) << (shift >> 1);
}

struct Grid {
    int width, height;
    std::vector<std::uint8_t> cells;
    Grid(int w, int h) : width(w), height(h), cells(static_cast<std::size_t>(w) * h, 0) {}
    int get(int x, int y) const {
        return x >= 0 && x < width && y >= 0 && y < height ? cells[static_cast<std::size_t>(y) * width + x] : 0;
    }
    void set(int x, int y, int value) {
        if (x >= 0 && x < width && y >= 0 && y < height)
            cells[static_cast<std::size_t>(y) * width + x] = static_cast<std::uint8_t>(value);
    }
};

struct Point { int32_t x, y; };

// A line in 16.16 coordinates, stepped along its longer axis, end pixel left out. Draws `value`, or with a
// negative value counts the set pixels it would touch.
int line(Grid& grid, Point from, Point to, int value) {
    const int32_t x0 = from.x >> 8, y0 = from.y >> 8, x1 = to.x >> 8, y1 = to.y >> 8;
    const bool steep = std::abs(x1 - x0) < std::abs(y1 - y0);
    const int32_t a0 = steep ? y0 : x0, b0 = steep ? x0 : y0, a1 = steep ? y1 : x1, b1 = steep ? x1 : y1;
    const int i0 = (a0 + 0x7f) >> 8, i1 = (a1 + 0x7f) >> 8;
    if (i0 == i1) return 0;
    const int32_t slope = (b1 * 256 - b0 * 256) / (a1 - a0);
    const int count = std::abs(i1 - i0), direction = i1 > i0 ? 1 : -1;
    const int32_t start = b0 * 256 + ((i0 * 256 - a0) + 0x80) * slope;
    const int32_t step = (((i1 * 256 - a1) + 0x80) * slope - start + b1 * 256) / count;
    int32_t at = start + 0x8000;
    int minor = at >> 16, total = 0;
    for (int i = 0, major = i0; i < count; ++i, major += direction) {
        if (value >= 0) {
            steep ? grid.set(at >> 16, major, value) : grid.set(major, at >> 16, value);
            at += step;
            continue;
        }
        total += steep ? grid.get(minor, major) : grid.get(major, minor);
        at += step;
        if ((at >> 16) != minor) {
            minor = at >> 16;
            total += steep ? grid.get(minor, major) : grid.get(major, minor);
        }
    }
    return total;
}

// The outline: control points joined by segments that split at a displaced midpoint until they are short.
class Outline {
public:
    Outline(const LandSettings& settings) : grid_(land_width, land_height), cavern_(settings.cavern) {
        const auto seed = static_cast<int32_t>(settings.seed);
        const int32_t quotient = seed / 101, remainder = seed - 101 * quotient;
        low_ = static_cast<int32_t>((static_cast<int64_t>(remainder) * 65536) / 50) + 0x8000;
        high_ = static_cast<int32_t>((static_cast<int64_t>(quotient % 101) * 65536) / 50) + 0x8000;
        const uint32_t first = next_state(settings.seed), second = next_state(first);
        scale_x_ = static_cast<int32_t>(first & 0xffff) + 0x10000;
        scale_y_ = static_cast<int32_t>((second >> 1) & 0x7fff) + 0x10000;
        state_ = second;
        build(settings.style);
    }

    const std::vector<Point>& points() const { return points_; }

private:
    void build(int style) {
        using List = std::vector<std::pair<int, int>>;
        static const List island[4] = {
            {{120, 695}, {240, 261}, {1680, 261}, {1800, 695}},
            {{120, 695}, {240, 261}, {600, 261}, {720, 696}, {1200, 696}, {1320, 261}, {1680, 261}, {1800, 695}},
            {{120, 695}, {240, 522}, {1680, 522}, {1800, 695}},
            {{120, 695}, {240, 174}, {960, 739}, {1680, 174}, {1800, 695}}};
        static const List cave[4] = {
            {{120, 43}, {1800, 43}, {1800, 565}, {120, 565}},
            {{-120, 43}, {2040, 43}, {2040, 261}, {-120, 261}, {-120, 478}, {2040, 478}, {2040, 652}, {-120, 652}},
            {{120, 43}, {1800, 43}, {1440, 696}, {360, 696}},
            {{-120, 43}, {2040, 43}, {2040, 652}, {-120, 652}}};
        std::vector<Point> control;
        for (const auto& [x, y] : (cavern_ ? cave : island)[style & 3]) control.push_back({x * 65536, y * 65536});
        const std::size_t count = control.size();
        if (!cavern_) {
            points_.assign(3, control.front());
            for (std::size_t i = 1; i < count; ++i) line(grid_, control[i - 1], control[i], 1);
            for (std::size_t i = 1; i < count; ++i) {
                state_ = next_state(state_);
                split(control[i - 1], control[i], state_);
            }
            points_.insert(points_.end(), 4, control.back());
        } else {
            for (std::size_t i = 0; i < count; ++i) line(grid_, control[(i + count - 1) % count], control[i], 1);
            for (std::size_t i = 0; i < count; ++i) {
                state_ = next_state(state_);
                split(control[(i + count - 1) % count], control[i], state_);
            }
            if (points_.size() < 4) throw std::runtime_error("degenerate landscape");
            for (int i = 0; i < 4; ++i) points_.push_back(points_[static_cast<std::size_t>(i)]);
        }
    }

    void split(Point from, Point to, uint32_t seed) {
        const auto inside = [](Point p) {
            return (p.x >> 16) >= 16 && (p.y >> 16) >= 16 && (p.x >> 16) < land_width - 16 && (p.y >> 16) < land_height - 16;
        };
        for (;;) {
            const int32_t dx = to.x - from.x, dy = to.y - from.y;
            const auto length = static_cast<int32_t>(fixed_length(dx, dy));
            const int32_t ux = length ? static_cast<int32_t>((static_cast<int64_t>(dx) * 65536) / length) : dx;
            const int32_t uy = length ? static_cast<int32_t>((static_cast<int64_t>(dy) * 65536) / length) : dy;
            if ((length >> 16) < 0x40) {
                points_.push_back(from);
                return;
            }
            line(grid_, from, to, 0);
            const Point middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
            Point chosen = middle;
            if (inside(middle)) {
                const int32_t share = std::clamp(length / land_width, 0, 0x10000);
                const int32_t roughness = fixed_mul(high_ - low_, share) + low_;
                const int32_t reach = fixed_mul(roughness, length);
                const int32_t offset = fixed_mul(static_cast<int32_t>(seed & 0xffff) - 0x8000, reach);
                const Point moved{middle.x - fixed_mul(fixed_mul(uy, offset), scale_x_),
                                  fixed_mul(fixed_mul(ux, offset), scale_y_) + middle.y};
                if (inside(moved) && !line(grid_, from, moved, -1) && !line(grid_, moved, to, -1)) chosen = moved;
            }
            line(grid_, from, chosen, 1);
            line(grid_, chosen, to, 1);
            split(from, chosen, next_state(seed));
            seed = seed * 0x11c4edu + 0xb3a4875fu;
            from = chosen;
        }
    }

    Grid grid_;
    std::vector<Point> points_;
    bool cavern_;
    int32_t low_ = 0, high_ = 0, scale_x_ = 0, scale_y_ = 0;
    uint32_t state_ = 0;
};

// A closed uniform cubic B-spline through the outline, filled column by column with the even-odd rule.
Grid fill(const std::vector<Point>& points, bool cavern) {
    Grid grid(land_width, land_height);
    const auto toggle = [&grid](Point a, Point b) {
        int32_t sx = a.x >> 8, sy = a.y >> 8, ex = b.x >> 8, ey = b.y >> 8;
        if (sx > ex) { std::swap(sx, ex); std::swap(sy, ey); }
        const int i0 = (sx + 0x7f) >> 8, i1 = (ex + 0x7f) >> 8;
        if (i0 == i1) return;
        const int32_t slope = ((ey - sy) * 256) / (ex - sx);
        const int32_t start = sy * 256 + ((i0 * 256 - sx) + 0x80) * slope + 0x8000;
        const int32_t step = (((i1 * 256 - ex) + 0x80) * slope - start + ey * 256) / (i1 - i0);
        int32_t at = start;
        for (int x = i0; x < i1; ++x, at += step) {
            const int y = std::max(0, at >> 16);
            grid.set(x, y, grid.get(x, y) ^ 1);
        }
    };
    const auto sample = [&points](std::size_t k, int32_t t) {
        const auto t2 = static_cast<int32_t>((static_cast<int64_t>(t) * t) >> 16);
        const auto t3 = static_cast<int32_t>((static_cast<int64_t>(t2) * t) >> 16);
        const int32_t weight[4] = {(t2 - t) * 3 - t3 + 0x10000, (t3 - 2 * t2) * 3 + 0x40000,
                                   (t2 - t3 + t) * 3 + 0x10000, t3};
        int64_t x = 0, y = 0;
        for (int i = 0; i < 4; ++i) {
            x += (static_cast<int64_t>(points[k - 3 + i].x) * weight[i]) >> 16;
            y += (static_cast<int64_t>(points[k - 3 + i].y) * weight[i]) >> 16;
        }
        return Point{static_cast<int32_t>(x) / 6, static_cast<int32_t>(y) / 6};
    };
    Point first{0, 0}, previous{0, 0};
    bool started = false;
    for (std::size_t k = 3; k + 1 < points.size(); ++k)
        for (int32_t t = 0; t < 0x10000; t += 0x3333) {
            const Point point = sample(k, t);
            if (!started) { first = previous = point; started = true; continue; }
            toggle(previous, point);
            previous = point;
        }
    if (cavern && started) toggle(previous, first);
    for (int x = 0; x < land_width; ++x) {
        int inside = cavern ? 1 : 0;
        for (int y = 0; y < land_height; ++y) {
            inside ^= grid.get(x, y);
            grid.set(x, y, inside);
        }
    }
    return grid;
}

// The grass strips are not rectangles: where their outline is transparent, the land under them goes too.
void trim(const Grid& filled, const LandTheme& theme, Grid& out) {
    const int cap = theme.grass_height;
    const int highest = *std::min_element(theme.grass_first.begin(), theme.grass_first.begin() + 64);
    const int lowest = *std::max_element(theme.grass_last.begin() + 64, theme.grass_last.end());
    out.cells = filled.cells;
    for (int x = 0; x < filled.width; ++x) {
        const int column = x & 63;
        for (int y = filled.height - 1; y >= 0; --y) {
            if (!filled.get(x, y)) continue;
            const int bottom = y;
            while (y > 0 && filled.get(x, y - 1)) --y;
            const int top = y, length = bottom - top + 1;
            if (top > 0)
                for (int i = 0; i < std::min(cap, (length + 1) / 2); ++i)
                    if (i < theme.grass_first[column] - highest) out.set(x, top + i, 0);
            if (bottom < filled.height - 1)
                for (int k = 0; k < std::min(cap, length / 2) && lowest - k >= 0; ++k)
                    if (lowest - k > theme.grass_last[64 + column]) out.set(x, bottom - k, 0);
        }
    }
}

// The land in 8x8 blocks: 0 open, 1 partly solid, 2 solid, 3 taken by something already placed.
struct Blocks : Grid {
    explicit Blocks(const Grid& mask) : Grid(mask.width / 8, mask.height / 8) {
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                int solid = 0;
                for (int j = 0; j < 8; ++j)
                    for (int i = 0; i < 8; ++i) solid += mask.get(x * 8 + i, y * 8 + j) != 0;
                set(x, y, solid == 0 ? 0 : solid == 64 ? 2 : 1);
            }
    }
};

void stamp(Grid& mask, const Stamp& shape, bool mirrored, int left, int top) {
    for (int y = 0; y < shape.height; ++y)
        for (int x = 0; x < shape.width; ++x)
            if (shape.opaque[static_cast<std::size_t>(y) * shape.width + (mirrored ? shape.width - 1 - x : x)])
                mask.set(left + x, top + y, 1);
}

// A bridge starts on a solid wall, spans at least four open lengths and ends on another wall, with a clear
// wedge below it.
void lay_bridges(Grid& mask, Blocks& blocks, const LandTheme& theme, int count, uint32_t state,
                 std::vector<LandPiece>& pieces) {
    const auto anchored = [&blocks](int x, int row) {
        return blocks.get(x, row + 3) == 2 && blocks.get(x, row + 4) == 2 && blocks.get(x, row + 5) == 2;
    };
    const auto spans = [&](int column, int row) {
        if (!anchored(column, row)) return 0;
        for (int length = 1; column < blocks.width; ++length) {
            for (int i = 0; i < 8; ++i)
                for (int j = -3; j < 4; ++j)
                    if (blocks.get(column + length * 8 + i, row + j)) return 0;
            if (anchored(column + 15 + length * 8, row)) return length > 3 ? length : 0;
            if (column + length * 8 >= blocks.width) break;
        }
        return 0;
    };
    const auto clear_below = [&blocks](int column, int row, int length) {
        const int total = length * 8;
        for (int i = 0; i < total; ++i)
            for (int j = 0; j < (i < total / 2 ? i : total - i); ++j)
                if (blocks.get(column + 8 + i, row + j)) return false;
        return true;
    };
    const auto search = [&](int column, int row, int direction) {
        for (; column >= 0 && column < blocks.width; column += direction) {
            const int length = spans(column, row);
            if (!length || !clear_below(column, row, length)) continue;
            const int x = column * 8, y = row * 8;
            const auto lay = [&](int part, int at) {
                stamp(mask, theme.bridge[static_cast<std::size_t>(part)], false, at, y);
                pieces.push_back({part, 0, false, at, y});
            };
            lay(0, x);
            for (int k = 1; k <= length; ++k) lay(1, x + 64 * k);
            lay(2, (column + (length + 1) * 8) * 8);
            for (int j = 0; j < 6; ++j)
                for (int i = 0; i < length * 8 + 16; ++i) blocks.set(column + i, row + j, 3);
            return true;
        }
        return false;
    };
    for (int n = 0; n < count; ++n)
        for (int attempt = 0; attempt < 16; ++attempt) {
            state = next_state(state);
            const int column = static_cast<int>((state & 0xffff) % ((mask.width - 0xc0) / 8));
            state = next_state(state);
            const int row = static_cast<int>((state & 0xffff) % ((mask.height - 0x40) / 8));
            if (search(column, row, -1) || search(column, row, 1)) break;
        }
}

// One orientation of an object: its blocks, and what the land must look like under each of them.
struct Variant {
    int object, direction, width, height;
    bool mirrored;
    std::vector<char> need;  // '0' open, '2' solid, '1' either
};

Variant make_variant(const LandObject& object, int index, bool mirrored) {
    const Stamp& shape = object.shape;
    Variant v{index, object.direction, (shape.width + 7) / 8, (shape.height + 7) / 8, mirrored, {}};
    if (mirrored && v.direction < 2) v.direction ^= 1;
    std::vector<int> blocks(static_cast<std::size_t>(v.width) * v.height);
    for (int cy = 0; cy < v.height; ++cy)
        for (int cx = 0; cx < v.width; ++cx) {
            int solid = 0;
            for (int j = 0; j < 8; ++j)
                for (int i = 0; i < 8; ++i) {
                    const int x = cx * 8 + i, y = cy * 8 + j;
                    if (x >= shape.width || y >= shape.height) continue;
                    solid += shape.opaque[static_cast<std::size_t>(y) * shape.width + (mirrored ? shape.width - 1 - x : x)] != 0;
                }
            blocks[static_cast<std::size_t>(cy) * v.width + cx] = solid == 64 ? 2 : solid == 0 ? 0 : 1;
        }
    for (int block : blocks) v.need.push_back(block == 0 ? '1' : '0');
    // The side the object leans on: the first sixteenth of its size must sit in solid ground where the picture
    // is solid, the next eighth does not matter.
    const bool vertical = v.direction == 2 || v.direction == 3;
    const int span = vertical ? v.width : v.height, depth = vertical ? v.height : v.width;
    int k = depth - 1;
    const auto at = [&](int i) {
        const int x = v.direction == 0 ? v.width - k - 1 : v.direction == 1 ? k : i;
        const int y = v.direction == 2 ? v.height - k - 1 : v.direction == 3 ? k : i;
        return static_cast<std::size_t>(y) * v.width + x;
    };
    for (int n = 0; n < std::max(1, (span + depth) / 16) && k >= 1; ++n, --k)
        for (int i = 0; i < span; ++i) v.need[at(i)] = blocks[at(i)] == 0 ? '1' : '2';
    for (int n = 0; n < std::max(1, (span + depth) / 8) && k >= 1; ++n, --k)
        for (int i = 0; i < span; ++i) v.need[at(i)] = '1';
    return v;
}

void lay_objects(Grid& mask, Blocks& blocks, const LandTheme& theme, int count, uint32_t state,
                 std::vector<LandPiece>& pieces) {
    std::vector<Variant> variants;
    std::vector<int> weights;
    for (std::size_t i = 0; i < theme.objects.size() && i < 32; ++i)
        for (bool mirrored : {false, true}) {
            variants.push_back(make_variant(theme.objects[i], static_cast<int>(i), mirrored));
            weights.push_back(theme.objects[i].weight);
        }
    int64_t total = 0;
    for (int weight : weights) total += weight;
    if (variants.empty() || total <= 0) return;
    const auto fits = [&blocks](const Variant& v, int column, int row) {
        for (int j = 0; j < v.height; ++j)
            for (int i = 0; i < v.width; ++i) {
                const int block = blocks.get(column + i, row + j);
                const char need = v.need[static_cast<std::size_t>(j) * v.width + i];
                if (block == 3 || (need == '0' && block != 0) || (need == '2' && block != 2)) return false;
            }
        return true;
    };
    const auto place = [&](const Variant& v, int column, int row, int direction) {
        while (column >= 0) {
            if (row < 0 || column + v.width > blocks.width || row + v.height > blocks.height) return false;
            if (fits(v, column, row)) {
                stamp(mask, theme.objects[static_cast<std::size_t>(v.object)].shape, v.mirrored, column * 8, row * 8);
                pieces.push_back({3, v.object, v.mirrored, column * 8, row * 8});
                for (int j = 0; j < v.height; ++j)
                    for (int i = 0; i < v.width; ++i) blocks.set(column + i, row + j, 3);
                return true;
            }
            if (direction == 0) --column;
            else if (direction == 1) ++column;
            else if (direction == 2) --row;
            else ++row;
        }
        return false;
    };
    for (int n = 0; n < count; ++n) {
        state = next_state(state);
        const int64_t draw = state & 0xffff;
        int64_t sum = 0;
        std::size_t pick = 0;
        for (; pick < variants.size(); ++pick) {
            const int64_t low = sum * 65536 / total, high = (sum + weights[pick]) * 65536 / total;
            if (draw >= low && draw < high) break;
            sum += weights[pick];
        }
        if (pick == variants.size()) continue;
        const Variant& v = variants[pick];
        if (v.width >= blocks.width || v.height >= blocks.height) continue;
        for (int attempt = 0; attempt < 16; ++attempt) {
            state = next_state(state);
            const int column = static_cast<int>((state & 0xffff) % static_cast<uint32_t>(mask.width / 8 - v.width));
            state = next_state(state);
            const int row = static_cast<int>((state & 0xffff) % static_cast<uint32_t>(mask.height / 8 - v.height));
            if (place(v, column, row, v.direction) || place(v, column, row, v.direction ^ 1)) break;
        }
    }
}

void check_stamp(const Stamp& shape) {
    if (shape.width < 0 || shape.height < 0 || shape.opaque.size() != static_cast<std::size_t>(shape.width) * shape.height)
        throw std::invalid_argument("malformed level picture");
}

}  // namespace

// The reference draws each further setting by reseeding the C library generator with the previous one.
namespace {
uint32_t draw(uint32_t state) {
    const uint32_t first = state * 214013u + 2531011u, second = first * 214013u + 2531011u;
    return ((first >> 16) & 0x7fff) * 65536u + ((second >> 16) & 0x7fff);
}
}

std::uint32_t game_land_seed(std::uint32_t match_seed) {
    if (match_seed % 10201u == 10200u) return match_seed;
    return draw(draw(match_seed)) % (0x7fffffffu / 10201u) * 10201u + 10200u;
}

LandSettings land_settings(std::uint32_t seed, bool cavern) {
    uint32_t chain[4];
    chain[0] = draw(seed);
    for (int i = 1; i < 4; ++i) chain[i] = draw(chain[i - 1]);
    LandSettings s;
    s.seed = seed;
    s.object_seed = chain[0];
    s.style = static_cast<int>(chain[1] & 3);
    s.object_percent = static_cast<int>(chain[2] % 101);
    s.bridge_percent = static_cast<int>(chain[3] % 101);
    s.cavern = cavern;
    return s;
}

Land generate_land(const LandSettings& settings, const LandTheme& theme) {
    for (const auto& part : theme.bridge) check_stamp(part);
    for (const auto& object : theme.objects) {
        check_stamp(object.shape);
        if (object.weight < 0 || object.direction < 0 || object.direction > 3)
            throw std::invalid_argument("malformed level object");
    }
    Outline outline(settings);
    const Grid filled = fill(outline.points(), settings.cavern);
    Grid mask(land_width, land_height);
    trim(filled, theme, mask);
    Land land;
    Blocks blocks(mask);
    lay_bridges(mask, blocks, theme, settings.bridge_percent * 32 / 100, settings.object_seed, land.pieces);
    lay_objects(mask, blocks, theme, settings.object_percent * 32 / 100, settings.object_seed, land.pieces);
    land.filled = filled.cells;
    land.mask = std::move(mask.cells);
    return land;
}

int land_top_row() { return world_height - 12 - land_height / 2; }

std::vector<std::uint8_t> land_cells(const Land& land, bool cavern) {
    static_assert(land_width == 2 * world_width, "two reference pixels per cell");
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(world_width) * world_height, 0);
    const int top = land_top_row();
    for (int y = 0; y < land_height; ++y)
        for (int x = 0; x < land_width; ++x)
            if (land.mask[static_cast<std::size_t>(y) * land_width + x])
                cells[static_cast<std::size_t>(top + y / 2) * world_width + x / 2] = 1;
    if (cavern)
        std::fill_n(cells.begin(), static_cast<std::size_t>(land_top_row()) * world_width, std::uint8_t{1});
    return cells;
}

}  // namespace artillery
