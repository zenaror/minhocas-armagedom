// SPDX-License-Identifier: MPL-2.0
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace artillery {
namespace {
constexpr double target_radius = 8.0;  // a training target
constexpr double pi = 3.14159265358979323846;
constexpr double gravity = 190.0;
// Rules 9 recalibrates the motion constants from the reference capture (see
// CALIBRATION.md): gravity 600 px/s2 on a 1920-wide map is 300 px/s2 on this
// 960-wide one, the sampled wind reaches about 320 px/s2 there, jump and
// knockback keep their heights under the stronger gravity, and damage follows
// the measured per-shot median.
double gravity_for(std::uint16_t rules) { return rules >= 9 ? 300.0 : gravity; }
double wind_scale_for(std::uint16_t rules) { return rules >= 9 ? 25.0 : 1.0; }
double jump_for(std::uint16_t rules) { return rules >= 41 ? -93.0 : (rules >= 9 ? -140.0 : -111.0); }  // rules 41: reference hop rises 29 units (1920 scale) = 14.5 here
// Rules 57, measured in the reference on a mission map (reference pixels, two of them per unit here): the high jump
// rises about 35 and the backflip about 75 while drifting about 20 backwards; both crouch some 0.35 s before leaving.
constexpr double high_jump_speed = -102.0, backflip_speed = -149.0, backflip_drift = 11.0;
constexpr int crouch_ticks = 22;
// Rules 41: the reference forward jump covers 2.25 units per 50 Hz tick (112 per second, 56 on this 960-wide world).
constexpr double hop_speed = 56.0;
double knockback_for(std::uint16_t rules) { return rules >= 9 ? 88.0 : 70.0; }
// Rules 10: blast radius at 60 percent. In the reference, units 58 px from a bazooka
// impact were affected and one 191 px away was not (1920-wide map, so 29 px and 96 px
// here); the old radii were about twice as large relative to the world.
// Rules 12: five craters at the muzzle of a reference bazooka (3882-4057 px removed, 128x60
// bounding box, nearly all solid removed within about 50 px, so a radius near 50 px on the
// 1920-wide map) put the radius at 25 px here: half of the original, not 0.6.
// Rules 13: craters from different terrain geometries (walking the shooter left and right) removed
// 1957-3983 px with bounding boxes up to 128 px wide and 114 px tall. A single circular blast cannot
// remove a wider extent than its diameter, so the radius is at least 64 px on the 1920-wide map: 32 px
// here, which is the 0.6 of rules 10-11 again (the 0.5 of rules 12 sat below that bound).
double radius_for(std::uint16_t rules, double base) {
    // Rules 14: least-squares disc fits of three whole-mask craters (w11, w12, w14) give a radius of
    // 46-58 px on the reference map (centre ~50, 25-27 px here): factor 0.5 again. The wider extents
    // that motivated rules 13 (128 px, 115 px) came from non-circular craters, not from the blast.
    if (rules >= 14) return base * 0.5;
    if (rules >= 13) return base * 0.6;
    return rules >= 12 ? base * 0.5 : (rules >= 10 ? base * 0.6 : base);
}
// Rules 11: charge ceiling and launch speed from the reference. Holding fire reached its
// automatic maximum after about 85 ticks at 50 Hz (1.7 s; 0.59 of full charge per second)
// and left the barrel at 24 px/tick = 600 px/s on this world's scale, against 500 before.
double charge_step_for(std::uint16_t rules) { return rules >= 11 ? 1.0 / (1.7 * 60.0) : 0.012; }
double speed_scale_for(std::uint16_t rules) { return rules >= 11 ? 1.15 : 1.0; }
int damage_for(std::uint16_t rules, int base) { return rules >= 9 ? base * 45 / 100 : base; }
constexpr double unit_radius = 9.0;
constexpr double barrel_radius = 6.0;
constexpr int turn_duration = 20 * 60;
constexpr int settle_duration = 120;

std::uint32_t random_word(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

double distance(Vec2 a, Vec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

struct WeaponSpec {
    double speed;
    double radius;
    int damage;
};

WeaponSpec weapon_spec(Weapon weapon) {
    if (static_cast<int>(weapon) > static_cast<int>(Weapon::cluster)) {
        const auto& def = weapon_def(weapon);
        return {def.speed, def.radius, def.damage};
    }
    switch (weapon) {
    case Weapon::shell: return {440.0, 53.0, 120};
    case Weapon::mortar: return {325.0, 72.0, 120};
    case Weapon::charge: return {260.0, 64.0, 110};
    case Weapon::burst: return {345.0, 35.0, 75};
    case Weapon::fragment: return {0.0, 32.0, 65};
    case Weapon::dynamite: return {0.0, 88.0, 140};
    case Weapon::airstrike: return {0.0, 32.0, 65};  // five fragments falling on the target
    case Weapon::cluster: return {250.0, 40.0, 65};  // rules 18: bounces, then splits into fragments
    case Weapon::missile: return {380.0, 45.0, 100};  // guided: steers toward the pointer while it flies
    default: break;
    }
    throw std::invalid_argument("invalid weapon");
}

// Rules 15: a thrown reference grenade (Quick CPU, weapon chosen with F2) left a 3900 px crater that a disc
// fits at 46.5-50.8 px on the reference map, the same as the bazooka; the charge was at 64 px, so its base
// radius drops to 50.
// Rules 16: a reference mortar shot (Quick CPU, F1) removed 1516 px in one patch 68 px wide and 36 px high,
// the same at three charges: a disc of at least 34 px centred near the surface, far below the 72 px the
// engine used. The base radius drops to 36.
// Rules 17: a reference air strike (Quick CPU, scheme entry 13 enabled, id 27 forged in the replay) removed
// 5277 px in one patch 191 px wide and 85 px high, five bombs about 27 px apart, so each bomb crater is at
// least 42 px; the cluster bomb fragments gave at least 30 px. The fragment base radius rises from 32 to 40.
#include "radius_overrides.inc"  // generated from data/arsenal.json
double shot_radius(Weapon weapon, std::uint16_t rules) {
    double base = weapon_spec(weapon).radius;
    for (const RadiusOverride& entry : radius_overrides)
        if (rules >= entry.from_rules && weapon == entry.weapon) base = entry.base;
    return radius_for(rules, base);
}

bool is_fused(Weapon weapon) { return weapon == Weapon::charge || weapon == Weapon::dynamite || weapon_def(weapon).kind == Behaviour::fused; }
int fuse_ticks(Weapon weapon, std::uint16_t rules) {
    const int own = weapon_def(weapon).fuse;
    if (weapon == Weapon::cluster && rules >= 36) return 180;  // reference default 3 s
    if (weapon == Weapon::molebomb && rules >= 43) return 841;  // reference mole bomb: crater r30 701 reference ticks (14 s) after release
    if ((weapon == Weapon::sheep && rules >= 42) || (weapon == Weapon::supersheep && rules >= 50)) return 1196;  // rules 50: the super sheep walks like the sheep until the second press  // reference sheep: crater r75 997 reference ticks (19.9 s) after release
    if (weapon == Weapon::mine && rules >= 40) return 425;  // reference planted mine: 354 reference ticks (7.08 s) from release to blast, in three identical runs
    if (weapon == Weapon::banana && rules >= 38) return 180;  // reference banana: 152 reference ticks after release, same 3 s
    return own ? own : (weapon == Weapon::dynamite ? (rules >= 34 ? 300 : 210) : (weapon == Weapon::charge && rules >= 35 ? 180 : 150));  // rules 34: dynamite 5 s; rules 35: grenade 3 s (reference ticks run at 50 per second)
}

Shot launch(const Unit& u, double power, Weapon weapon, std::uint16_t rules) {
    if (weapon == Weapon::dynamite) {  // rules 4: tossed a short way in front of the unit
        const double k = rules >= 9 ? 1.25 : 1.0;  // keeps the toss distance under rules 9 gravity
        return {{u.position.x + u.facing * 6.0, u.position.y - 4.0}, {u.facing * 32.0 * k, -44.0 * k}, weapon, 0};
    }
    const double angle = u.angle * pi / 180.0;
    const Vec2 direction{u.facing * std::cos(angle), -std::sin(angle)};
    const double speed = (weapon_spec(weapon).speed * power + 60.0) * speed_scale_for(rules);
    return {{u.position.x + direction.x * 14.0, u.position.y + direction.y * 14.0},
            {direction.x * speed, direction.y * speed}, weapon, 0};
}

void advance(Shot& s, double wind, std::uint16_t rules) {
    s.velocity.x += wind * wind_scale_for(rules) * tick_seconds;
    s.velocity.y += gravity_for(rules) * tick_seconds;
    s.position.x += s.velocity.x * tick_seconds;
    s.position.y += s.velocity.y * tick_seconds;
    ++s.age;
}

bool outside(Vec2 p) {
    return p.x < 0 || p.x >= world_width || p.y >= world_height;
}

void hash_word(std::uint64_t& hash, std::uint64_t word) {
    for (int byte = 0; byte < 8; ++byte) {
        hash ^= (word >> (byte * 8)) & 255u;
        hash *= 1099511628211ull;
    }
}

void hash_double(std::uint64_t& hash, double value) {
    std::uint64_t bits;
    static_assert(sizeof value == sizeof bits, "64-bit doubles required");
    std::memcpy(&bits, &value, sizeof(bits));
    hash_word(hash, bits);
}
}

WeaponInfo weapon_info(Weapon weapon) {
    const auto spec = weapon_spec(weapon);
    const char* note = "Direct hit or terrain impact";
    if (weapon == Weapon::mortar) note = "Heavy shell, wide crater";
    else if (weapon == Weapon::charge) note = "Bounces, explodes after 3 s (1 to 5 s with the number keys)";
    else if (weapon == Weapon::burst) note = "Splits into 5 fragments at the apex";
    else if (weapon == Weapon::fragment) note = "Secondary shot";
    else if (weapon == Weapon::dynamite) note = "Tossed at your feet, 5 s fuse, huge blast";
    else if (weapon == Weapon::cluster) note = "Bounces, blasts and drops 5 bomblets after 3 s";
    else if (weapon == Weapon::missile) note = "Steer it with the target cursor while it flies";
    else if (weapon == Weapon::airstrike) note = "Pick a point: five bombs fall in a row";
    if (static_cast<int>(weapon) > static_cast<int>(Weapon::cluster)) note = weapon_def(weapon).note;
    return {weapon_name(weapon), spec.speed, spec.radius, spec.damage, note};
}

int selectable_weapons(std::uint16_t rules_version) {
    if (rules_version == 1) return 2;
    if (rules_version < 4) return 4;
    if (rules_version < 6) return 5;
    if (rules_version < 8) return 6;
    if (rules_version < 18) return 7;
    return static_cast<int>(Weapon::flame) - 1 + (rules_version >= 21 ? 5 : 0) + (rules_version >= 56 ? 9 : 0);
}
Weapon selectable_weapon(std::uint16_t, int slot) {
    return slot == 4 ? Weapon::dynamite : slot == 5 ? Weapon::airstrike : slot == 6 ? Weapon::missile : slot >= static_cast<int>(Weapon::flame) - 1 ? static_cast<Weapon>(slot + 2)  // rules 21: past the internal flame
         : slot >= 7 ? static_cast<Weapon>(slot + 1) : static_cast<Weapon>(slot);
}
int weapon_slot(Weapon weapon) {
    return weapon == Weapon::dynamite ? 4 : weapon == Weapon::airstrike ? 5 : weapon == Weapon::missile ? 6 : static_cast<int>(weapon) > static_cast<int>(Weapon::flame) ? static_cast<int>(weapon) - 2
           : static_cast<int>(weapon) >= static_cast<int>(Weapon::cluster) ? static_cast<int>(weapon) - 1 : static_cast<int>(weapon);
}

const char* weapon_name(Weapon weapon) {
    switch (weapon) {
    case Weapon::shell: return "Shell";
    case Weapon::mortar: return "Mortar";
    case Weapon::charge: return "Timed charge";
    case Weapon::burst: return "Burst capsule";
    case Weapon::fragment: return "Fragment";
    case Weapon::dynamite: return "Dynamite";
    case Weapon::airstrike: return "Air strike";
    case Weapon::missile: return "Guided missile";
    case Weapon::cluster: return "Cluster bomb";
    default: break;
    }
    if (static_cast<int>(weapon) > static_cast<int>(Weapon::cluster)) return weapon_def(weapon).name;
    return "Unknown";
}

const char* arena_name(Arena arena) {
    switch (arena) {
    case Arena::rolling: return "Rolling";
    case Arena::basin: return "Basin";
    case Arena::ridges: return "Ridges";
    case Arena::islands: return "Islands";
    case Arena::caverns: return "Caverns";
    case Arena::custom: return "Custom";
    case Arena::cavern: return "Cavern";
    }
    return "Unknown";
}

const char* mode_name(MatchMode mode) {
    switch (mode) {
    case MatchMode::skirmish: return "Skirmish";
    case MatchMode::practice: return "Practice";
    case MatchMode::challenge: return "Challenge";
    }
    return "Unknown";
}

Terrain::Terrain(std::vector<std::uint8_t> mask) : cells_(std::move(mask)) {
    if (cells_.size() != static_cast<std::size_t>(world_width) * world_height)
        throw std::invalid_argument("custom map has the wrong size");
    for (auto& cell : cells_) cell = cell ? 1 : 0;
    for (int x = 0; x < world_width; ++x)  // keep a floor strip so nothing falls forever
        for (int y = world_height - 12; y < world_height; ++y) cells_[y * world_width + x] = 0;
}

Terrain::Terrain(std::uint32_t seed, Arena arena)
    : cells_(world_width * world_height, 0) {
    if (arena == Arena::islands || arena == Arena::caverns) {
        // Own generators: floating masses (islands) or a slab with seeded tunnels (caverns).
        cells_.assign(cells_.size(), 0);
        if (arena == Arena::islands) {
            const int count = 5 + static_cast<int>(random_word(seed) % 3);
            for (int i = 0; i < count; ++i) {
                const int cx = 80 + (world_width - 160) * i / (count - 1);
                const int cy = 280 + static_cast<int>(random_word(seed) % 140);
                const int rx = 70 + static_cast<int>(random_word(seed) % 50);
                const int ry = 30 + static_cast<int>(random_word(seed) % 30);
                for (int y = cy - ry; y <= cy + ry * 2; ++y)
                    for (int x = cx - rx; x <= cx + rx; ++x) {
                        if (x < 0 || x >= world_width || y < 0 || y >= world_height - 12) continue;
                        const double nx = (x - cx) / static_cast<double>(rx);
                        const double ny = y < cy ? (y - cy) / static_cast<double>(ry)
                                                 : (y - cy) / static_cast<double>(ry * 2);
                        if (nx * nx + ny * ny <= 1.0) cells_[y * world_width + x] = 1;
                    }
            }
        } else {
            for (int y = 200; y < world_height - 12; ++y)
                for (int x = 0; x < world_width; ++x) cells_[y * world_width + x] = 1;
            const int tunnels = 6 + static_cast<int>(random_word(seed) % 4);
            for (int i = 0; i < tunnels; ++i) {
                double px = static_cast<double>(random_word(seed) % world_width);
                double py = 260.0 + static_cast<double>(random_word(seed) % 200);
                const double radius = 18.0 + static_cast<double>(random_word(seed) % 14);
                const double heading = (static_cast<double>(random_word(seed) % 628)) / 100.0;
                for (int step = 0; step < 60; ++step) {
                    px += std::cos(heading + 0.05 * step) * 9.0;
                    py += std::sin(heading + 0.05 * step) * 6.0;
                    const int x0 = static_cast<int>(px - radius), x1 = static_cast<int>(px + radius);
                    const int y0 = static_cast<int>(py - radius), y1 = static_cast<int>(py + radius);
                    for (int y = y0; y <= y1; ++y)
                        for (int x = x0; x <= x1; ++x) {
                            if (x < 0 || x >= world_width || y < 200 || y >= world_height - 12) continue;
                            const double dx = x - px, dy = y - py;
                            if (dx * dx + dy * dy <= radius * radius) cells_[y * world_width + x] = 0;
                        }
                }
            }
            // keep a solid roof-less top so units can stand on the upper surface
        }
        return;
    }
    // Sparse seeded control points give each arena a unique, gentle profile.
    constexpr int spacing = 80;
    int left = 310 + static_cast<int>(random_word(seed) % 100);
    int right = 310 + static_cast<int>(random_word(seed) % 100);
    for (int x = 0; x < world_width; ++x) {
        if (x && x % spacing == 0) {
            left = right;
            right = 310 + static_cast<int>(random_word(seed) % 100);
        }
        double t = (x % spacing) / static_cast<double>(spacing);
        t = t * t * (3.0 - 2.0 * t);
        int top = static_cast<int>(left + (right - left) * t);
        if (arena == Arena::basin) {
            const int center = world_width / 2;
            top += 88 * (center - std::abs(x - center)) / center - 40;
        } else if (arena == Arena::ridges) {
            const int ridge = std::abs(x % 240 - 120);
            top += ridge - 60;
        }
        for (int y = top; y < world_height - 12; ++y)
            cells_[y * world_width + x] = 1;
    }
}

bool Terrain::solid(int x, int y) const {
    return x >= 0 && x < world_width && y >= 0 && y < world_height &&
           cells_[y * world_width + x] != 0;
}

bool Terrain::solid(Vec2 p) const {
    return solid(static_cast<int>(std::floor(p.x)), static_cast<int>(std::floor(p.y)));
}

int Terrain::surface(int x) const {
    for (int y = 0; y < world_height; ++y)
        if (solid(x, y)) return y;
    return world_height;
}

Rect Terrain::dirty_rect() const {
    if (dirty_x1_ < dirty_x0_) return {};
    return {dirty_x0_, dirty_y0_, dirty_x1_ - dirty_x0_ + 1, dirty_y1_ - dirty_y0_ + 1};
}

void Terrain::clear_dirty() const {
    dirty_x0_ = world_width; dirty_y0_ = world_height; dirty_x1_ = dirty_y1_ = -1;
}

void Terrain::carve(Vec2 center, double radius) {
    if (indestructible_) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(center.x - radius)));
    const int x1 = std::min(world_width - 1, static_cast<int>(std::ceil(center.x + radius)));
    const int y0 = std::max(ceiling_, static_cast<int>(std::floor(center.y - radius)));
    const int y1 = std::min(world_height - 1, static_cast<int>(std::ceil(center.y + radius)));
    bool changed = false;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const double dx = x - center.x, dy = y - center.y;
            auto& cell = cells_[y * world_width + x];
            if (cell && dx * dx + dy * dy <= radius * radius) {
                cell = 0;
                changed = true;
                dirty_x0_ = std::min(dirty_x0_, x);
                dirty_x1_ = std::max(dirty_x1_, x);
                dirty_y0_ = std::min(dirty_y0_, y);
                dirty_y1_ = std::max(dirty_y1_, y);
            }
        }
    }
    if (changed) ++revision_;
}

void validate_match_config(const Config& config) {
    const bool scenario = config.scenario != nullptr;
    if (scenario) {
        std::size_t largest = 0;
        for (const auto& team : config.scenario->teams) largest = std::max(largest, team.units.size());
        if (config.rules_version < 55 || config.mode != MatchMode::skirmish || !given_map(config.arena) ||
            static_cast<std::size_t>(config.teams) != config.scenario->teams.size() ||
            static_cast<std::size_t>(config.units_per_team) != largest)
            throw std::invalid_argument("a scenario needs rules 55, a drawn map and its own team sizes");
    }
    const bool drill = scenario && config.scenario->time_limit > 0;
    if (config.teams < (drill ? 1 : 2) || config.teams > 6 || config.units_per_team < 1 ||
        config.units_per_team > (scenario ? 8 : 4))
        throw std::invalid_argument("match requires 2–6 teams, 1–4 units per team");
    if (config.rules_version < 1 || config.rules_version > current_rules_version)
        throw std::invalid_argument("unsupported simulation rules");
    if (config.arena < Arena::rolling || config.arena > (config.rules_version >= 54 ? Arena::cavern : Arena::custom) ||
        config.mode < MatchMode::skirmish || config.mode > MatchMode::challenge)
        throw std::invalid_argument("invalid arena or match mode");
    if (config.mode != MatchMode::skirmish &&
        (config.teams != 2 || config.ai_opponents || config.ai_first_team))
        throw std::invalid_argument("practice and challenge require a player and stationary targets");
    if (config.objective != 0 && (config.rules_version < 23 || config.mode != MatchMode::challenge || config.objective > (config.rules_version >= 26 ? 2 : 1)))
        throw std::invalid_argument("objective needs rules 23 and a challenge");
    if (config.weapon_lock != 0 && (config.rules_version < 22 || config.mode != MatchMode::challenge ||
        config.weapon_lock > selectable_weapons(config.rules_version)))
        throw std::invalid_argument("weapon lock needs rules 22 and a challenge");
    if ((config.mode == MatchMode::challenge && (config.turn_limit < 1 || config.turn_limit > 20)) ||
        (config.mode != MatchMode::challenge && config.turn_limit != 0))
        throw std::invalid_argument("invalid challenge turn limit");
    const Scheme& scheme = config.scheme;
    if (scheme.turn_seconds < 1 || scheme.turn_seconds > 255 || scheme.retreat_seconds < 0 || scheme.retreat_seconds > 60 ||
        scheme.round_minutes < 0 || scheme.round_minutes > 255 || scheme.sudden_death < 0 || scheme.sudden_death > 3 ||
        scheme.water_rise < 0 || scheme.water_rise > 3 || scheme.energy < 1 || scheme.energy > 255 ||
        scheme.weapon_crates < 0 || scheme.weapon_crates > 100 || scheme.health_crates < 0 || scheme.health_crates > 100 ||
        scheme.utility_crates < 0 || scheme.utility_crates > 100 || scheme.crate_health < 0 || scheme.crate_health > 255 ||
        scheme.mine_delay < 0 || scheme.mine_delay > 10)
        throw std::invalid_argument("invalid scheme");
    if (config.rules_version < 55 && scheme != Scheme{}) throw std::invalid_argument("schemes need rules 55");
    if (config.rules_version < 3 && (config.arena != Arena::rolling ||
        config.mode != MatchMode::skirmish || config.turn_limit != 0))
        throw std::invalid_argument("old rules do not support this match configuration");
}

Match::Match(Config config, std::vector<std::uint8_t> map_mask)
    : Match([&] { if (config.arena != Arena::cavern) config.arena = Arena::custom; return config; }(), Terrain(std::move(map_mask))) {}

Match::Match(Config config) : Match(config, Terrain(config.seed, config.arena)) {}

Match::Match(Config config, Terrain terrain) : config_(config), terrain_(std::move(terrain)) {
    validate_match_config(config);
    if (extended() && config_.arena == Arena::cavern) terrain_.set_ceiling(4);  // the reference's 8 px strip
    initial_cells_ = std::make_shared<const std::vector<std::uint8_t>>(terrain_.cells());
    rng_ = config.seed ^ 0x9e3779b9u;
    projectiles_.reserve(5);
    next_projectiles_.reserve(5);
    blasts_.reserve(5);
    events_.reserve(160);
    next_unit_.resize(config.teams);
    stock_.fill(config.scheme.ammo);
    delay_.fill(config.scheme.delay);
    if (config.scenario) {
        terrain_.set_indestructible(config.scenario->indestructible_land);
        for (std::size_t team = 0; team < config.scenario->teams.size(); ++team) {
            stock_[team] = config.scenario->teams[team].ammo;
            delay_[team] = config.scenario->teams[team].delay;
        }
    }
    for (int team = 0; team < config.teams; ++team) {
        next_unit_[team] = units_.size();
        for (int n = 0; n < config.units_per_team; ++n) {
            const int order = n * config.teams + team;
            const int count = config.teams * config.units_per_team;
            double x = 65 + (world_width - 130.0) * order / std::max(1, count - 1);
            if (config.mode != MatchMode::skirmish)
                x = (team == 0 ? 110.0 : 655.0) + n * 62.0;
            int surface = world_height;
            for (int dx = -8; dx <= 8; ++dx)
                surface = std::min(surface, terrain_.surface(static_cast<int>(x) + dx));
            Unit unit;
            unit.position = {x, surface - unit_radius};
            unit.team = team;
            unit.facing = x < world_width / 2 ? 1 : -1;
            unit.grounded = true;
            units_.push_back(unit);
        }
    }
    if (config.rules_version >= 31 && config.mode == MatchMode::skirmish && !config.scenario) {
        std::uint32_t state = config.seed ^ 0xba44e1u;
        for (int i = 0; i < 3; ++i) {
            const int x = world_width * (i + 1) / 4 - 30 + static_cast<int>(random_word(state) % 61u);
            barrels_.push_back({{static_cast<double>(x), terrain_.surface(x) - barrel_radius}});
        }
    }
    if (config.rules_version >= 32 && config.mode == MatchMode::skirmish && !config.scenario) {
        std::uint32_t state = config.seed ^ 0x3114e5u;
        for (int i = 0; i < 3; ++i) {
            int x = world_width * (2 * i + 1) / 6 - 25 + static_cast<int>(random_word(state) % 51u);
            for (int tries = 0; tries < 12; ++tries) {  // keep clear of the starting units so no mine arms on turn one
                bool near = false;
                for (const auto& unit : units_) near = near || std::abs(unit.position.x - x) < 36.0;
                if (!near) break;
                x = (x + 23) % (world_width - 40) + 20;
            }
            map_mines_.push_back({{static_cast<double>(x), terrain_.surface(x) - 3.0}, -1});
        }
    }
    if (schemed())
        for (auto& unit : units_) unit.health = config.scheme.energy;
    crate_state_ = config.seed ^ 0xc4a7e5u;
    if (schemed() && config.mode == MatchMode::skirmish && config.scheme.round_minutes > 0)
        round_left_ = config.scheme.round_minutes * 60 * 60;
    if (config.scenario) {
        // Each unit stands where the mission puts it; teams smaller than the largest have absent places.
        for (std::size_t team = 0; team < config.scenario->teams.size(); ++team) {
            const auto& members = config.scenario->teams[team].units;
            for (int n = 0; n < config.units_per_team; ++n) {
                Unit& unit = units_[team * static_cast<std::size_t>(config.units_per_team) + static_cast<std::size_t>(n)];
                if (static_cast<std::size_t>(n) >= members.size()) {
                    unit.health = 0;
                    unit.position = {-100.0, -100.0};
                    continue;
                }
                const ScenarioUnit& spec = members[static_cast<std::size_t>(n)];
                unit.health = spec.energy;
                unit.position = {static_cast<double>(spec.x), static_cast<double>(spec.y)};
                for (int lift = 0; lift < 40 && !body_clear(unit.position); ++lift) unit.position.y -= 1.0;
                for (int drop = 0; drop < world_height && unit.position.y < world_height &&
                                   body_clear({unit.position.x, unit.position.y + 1.0});
                     ++drop)
                    unit.position.y += 1.0;
                unit.facing = unit.position.x < world_width / 2 ? 1 : -1;
            }
        }
    } else if (config.rules_version >= 54 && given_map(config.arena)) {
        spawn_on_land();
    }
    if (config.scenario) apply_scenario_strikes();
    if (training()) {
        round_left_ = config.scenario->time_limit * 60;
        place_step();
    }
    start_turn(0);
}

// A drawn map has gaps, ledges and overhangs, so fixed columns would drop units into the water. Everything starts
// on a random place with solid ground and room to stand, as far as possible from what was placed before it.
void Match::spawn_on_land() {
    std::vector<Vec2> spots;
    for (int x = 12; x < world_width - 12; x += 3)
        for (int y = 24; y < world_height - 28; ++y) {
            if (!terrain_.solid(x, y) || terrain_.solid(x, y - 1)) continue;
            const Vec2 stand{static_cast<double>(x), y - unit_radius};
            if (!body_clear(stand) || !body_clear({stand.x, stand.y - unit_radius})) continue;
            if (!terrain_.solid(x - 3, y + 4) && !terrain_.solid(x + 3, y + 4)) continue;  // a needle tip
            spots.push_back(stand);
        }
    if (spots.empty()) return;
    std::uint32_t state = config_.seed ^ 0x5a7e54u;
    std::vector<Vec2> taken;
    std::vector<std::size_t> open;
    const auto pick = [&](double apart) {
        for (;; apart *= 0.7) {
            open.clear();
            for (std::size_t i = 0; i < spots.size(); ++i) {
                bool clear = true;
                for (const auto& other : taken) {
                    const double dx = spots[i].x - other.x, dy = spots[i].y - other.y;
                    clear = clear && dx * dx + dy * dy >= apart * apart;
                }
                if (clear) open.push_back(i);
            }
            if (!open.empty() || apart < 1.0) break;
        }
        const Vec2 spot = spots[open.empty() ? random_word(state) % spots.size() : open[random_word(state) % open.size()]];
        taken.push_back(spot);
        return spot;
    };
    for (int n = 0; n < config_.units_per_team; ++n)
        for (int team = 0; team < config_.teams; ++team) {
            Unit& unit = units_[static_cast<std::size_t>(team * config_.units_per_team + n)];
            unit.position = pick(150.0);
            unit.facing = unit.position.x < world_width / 2 ? 1 : -1;
        }
    for (auto& barrel : barrels_) {
        const Vec2 spot = pick(90.0);
        barrel.position = {spot.x, spot.y + unit_radius - barrel_radius};
    }
    for (auto& mine : map_mines_) {
        const Vec2 spot = pick(90.0);
        mine.position = {spot.x, spot.y + unit_radius - 3.0};
    }
}

// Whose turn follows. Rules 56, in a mission: the turn passes from one allied group to the next, and the teams of
// a group share its turns, so two allied computer teams do not play twice for each of the player's turns.
int Match::next_team() const {
    const auto alive = [this](int team) {
        return std::any_of(units_.begin(), units_.end(), [team](const Unit& u) { return u.team == team && u.health > 0; });
    };
    if (extended() && config_.scenario) {
        const auto group = [this](int team) { return config_.scenario->teams[static_cast<std::size_t>(team)].alliance; };
        const int current = group(active_team_);
        int after = -1, first = -1;  // a team of the lowest group above the current one, and of the lowest group of all
        for (int team = 0; team < config_.teams; ++team) {
            if (!alive(team)) continue;
            if (first < 0 || group(team) < group(first)) first = team;
            if (group(team) > current && (after < 0 || group(team) < group(after))) after = team;
        }
        const int chosen = group(after >= 0 ? after : first);
        int best = -1;  // the team of that group that has played least
        for (int team = 0; team < config_.teams; ++team)
            if (alive(team) && group(team) == chosen &&
                (best < 0 || team_turns_[static_cast<std::size_t>(team)] < team_turns_[static_cast<std::size_t>(best)]))
                best = team;
        return best;
    }
    int team = active_team_;
    do {
        team = (team + 1) % config_.teams;
    } while (!alive(team));
    return team;
}

void Match::start_turn(int team) {
    active_team_ = team;
    const auto first = static_cast<std::size_t>(team * config_.units_per_team);
    const auto last = first + config_.units_per_team;
    auto index = next_unit_[team];
    while (!units_[index].health) {
        index = index + 1 == last ? first : index + 1;
    }
    active_ = index;
    next_unit_[team] = index + 1 == last ? first : index + 1;
    phase_ = Phase::aiming;
    if (config_.scenario) add_scenario_events();
    weapon_ = config_.weapon_lock ? static_cast<Weapon>(config_.weapon_lock - 1) : Weapon::shell;
    charge_ = 0;
    remaining_ = turn_duration;
    retreat_left_ = 0;
    if (schemed()) {
        const auto t = static_cast<std::size_t>(team);
        ++team_turns_[t];
        remaining_ = config_.scheme.turn_seconds * 60;
        if (!config_.weapon_lock) hold_available_weapon(kept_weapon_[t]);
    }
    turn_age_ = 0;
    switched_allowed_ = true;
    fuse_setting_ = 0;
    low_gravity_ = fast_walk_ = laser_ = invisible_ = slow_fall_ = roped_ = false;
    crouch_left_ = shots_fired_ = second_wait_ = 0;
    chute_ = bungee_ = false;
    girder_held_ = 0;
    double_damage_ = false;
    cows_left_ = cow_wait_ = girders_laid_ = 0;
    for (std::size_t i = first; i < last; ++i) units_[i].frozen = false;
    jet_ = false;
    jet_fuel_ = dig_left_ = 0;
    turn_unit_ = active_;
    turn_health_ = units_[active_].health;
    ai_walk_ = 0;
    ai_walks_ = 0;
    ai_best_score_ = 0;
    ai_cursor_ = 0;
    std::uint32_t state = config_.seed ^ (static_cast<std::uint32_t>(tick_) * 31u);
    wind_ = static_cast<int>(random_word(state) % 25u) - 12;
    if (config_.scenario)
        wind_ = config_.scenario->fixed_wind ? config_.scenario->wind * 12 / 100
                                             : wind_ * config_.scenario->wind_percent / 100;
    emit(EventKind::turn_started, units_[active_].position, weapon_, 0, team);
    if (schemed() && config_.mode == MatchMode::skirmish && turns_taken_ > 0) drop_crate();
    if (units_[active_].health) ai_walks_ = 0;
}

bool Match::available(Weapon weapon) const {
    if (!schemed() || config_.weapon_lock || weapon == Weapon::skip || weapon == Weapon::surrender) return true;
    // Rules 56: a roof keeps out everything that comes from the sky, as in the reference.
    if (extended() && config_.arena == Arena::cavern &&
        (weapon == Weapon::airstrike || weapon == Weapon::napalm || weapon == Weapon::mailstrike ||
         weapon == Weapon::minestrike || weapon == Weapon::donkey || weapon == Weapon::armageddon ||
         weapon == Weapon::carpetbomb || weapon == Weapon::sheepstrike || weapon == Weapon::molesquadron ||
         weapon == Weapon::mbbomb))
        return false;
    if (config_.rules_version >= 57 && weapon == Weapon::rope && roped_) return true;  // the rope still in use
    if (shots_fired_ > 0 && weapon == weapon_) return true;  // the second barrel is already paid for
    // A girder pack already opened, or a doubling to take back, stay in hand with nothing left in stock.
    if (extended() && ((weapon == Weapon::girderpack && girders_laid_ > 0) ||
                       (weapon == Weapon::doubledamage && double_damage_)))
        return true;
    const auto team = static_cast<std::size_t>(active_team_);
    const auto index = static_cast<std::size_t>(weapon);
    return stock_[team][index] > 0 && team_turns_[team] > delay_[team][index];
}

int Match::ammo(Weapon weapon) const {
    if (!schemed() || weapon == Weapon::skip || weapon == Weapon::surrender) return unlimited_ammo;
    return stock_[static_cast<std::size_t>(active_team_)][static_cast<std::size_t>(weapon)];
}

int Match::delay_left(Weapon weapon) const {
    if (!schemed()) return 0;
    const auto team = static_cast<std::size_t>(active_team_);
    return std::max(0, delay_[team][static_cast<std::size_t>(weapon)] + 1 - team_turns_[team]);
}

// The preferred weapon if the team has it, else the first it has in the order of the cycle.
void Match::hold_available_weapon(Weapon preferred) {
    weapon_ = preferred;
    for (int slot = 0; !available(weapon_) && slot < selectable_weapons(config_.rules_version); ++slot)
        weapon_ = selectable_weapon(config_.rules_version, slot);
    if (!available(weapon_)) weapon_ = Weapon::skip;
}

void Match::consume(Weapon weapon) {
    if (!schemed() || config_.weapon_lock || weapon == Weapon::skip || weapon == Weapon::surrender) return;
    auto& left = stock_[static_cast<std::size_t>(active_team_)][static_cast<std::size_t>(weapon)];
    if (left > 0 && left < unlimited_ammo) --left;
}

// After a shot that ends the turn, a player's unit may still walk and jump; the CPU stays put.
void Match::begin_retreat() {
    retreat_left_ = schemed() && !is_ai_turn() && units_[active_].health ? config_.scheme.retreat_seconds * 60 : 0;
    retreat_health_ = units_[active_].health;
}

// Rules 55, between turns once the round time is over: sudden death strikes once, then the water climbs after
// every turn and takes whatever it reaches.
void Match::advance_sudden_death() {
    if (round_left_ != 0) return;
    if (!sudden_) {
        sudden_ = true;
        for (auto& unit : units_) {
            if (!unit.health) continue;
            if (config_.scheme.sudden_death == 1) unit.health = std::max(1, unit.health / 2);
            else if (config_.scheme.sudden_death == 2) unit.health = 1;
        }
    }
    // The reference climbs (rate squared * 5) pixels of its picture per turn; a cell is two of them.
    raise_water(config_.scheme.water_rise * config_.scheme.water_rise * 2.5);
}

// The water climbs and takes whatever it reaches.
void Match::raise_water(double cells) {
    water_level_ -= cells;
    for (auto& unit : units_)
        if (unit.health && unit.position.y >= water_level_ - 6) {
            unit.health = 0;
            emit(EventKind::lost_unit, unit.position, weapon_, 0, unit.team);
        }
    const auto drowned = [this](const auto& thing) { return thing.position.y >= water_level_ - 4; };
    barrels_.erase(std::remove_if(barrels_.begin(), barrels_.end(), drowned), barrels_.end());
    map_mines_.erase(std::remove_if(map_mines_.begin(), map_mines_.end(), drowned), map_mines_.end());
}

namespace {
bool stationary(const Config& config, std::size_t unit) {
    if (!config.scenario) return false;
    const auto per_team = static_cast<std::size_t>(config.units_per_team);
    const auto& members = config.scenario->teams[unit / per_team].units;
    return unit % per_team < members.size() && members[unit % per_team].stationary;
}
}

bool Match::training() const { return config_.scenario && config_.scenario->time_limit > 0; }

// Brings in the next step of a training that has something in it.
void Match::place_step() {
    const auto& sequence = config_.scenario->sequence;
    int last = -1;
    for (const ScenarioEvent& item : sequence) last = std::max(last, item.turn);
    for (int skipped = 0; skipped <= last + 1; ++skipped) {
        if (step_ > last) {
            if (!config_.scenario->repeats || last < 0) break;
            step_ = 0;
        }
        bool placed = false;
        for (const ScenarioEvent& item : sequence) {
            if (item.turn != step_) continue;
            Vec2 place{static_cast<double>(item.x), static_cast<double>(item.y)};
            const double foot = 7.0;
            if (item.on_ground)
                while (place.y < world_height - 14 && !terrain_.solid({place.x, place.y + foot + 1.0})) place.y += 1.0;
            if (item.kind == ScenarioKind::target) {
                targets_.push_back({place, item.on_ground ? 0.0 : std::max(0, item.fall - 1) * 0.025, item.bonus});
            } else {
                Crate crate;
                crate.position = place;
                crate.kind = item.kind == ScenarioKind::health_crate ? CrateKind::health : CrateKind::weapon;
                crate.content = static_cast<Weapon>(item.weapon);
                crate.amount = item.amount;
                crate.step = true;
                crate.bonus = item.bonus;
                crates_.push_back(crate);
            }
            placed = true;
        }
        ++step_;
        if (placed) return;
    }
}

void Match::take_item(int bonus) {
    ++taken_;
    if (round_left_ > 0) round_left_ += bonus * 60;
}

void Match::finish_training(bool success) {
    winner_ = success ? 0 : 1;
    phase_ = Phase::finished;
    emit(EventKind::match_finished, {}, weapon_, 0, winner_);
}

// Once a tick: the clock runs through everything, targets come down, and a cleared step brings the next.
void Match::update_training() {
    ++elapsed_;
    for (auto it = targets_.begin(); it != targets_.end();) {
        it->position.y += it->fall;
        if (it->position.y >= water_level_ - 4) it = targets_.erase(it);  // missed
        else ++it;
    }
    bool pending = !targets_.empty();
    for (const auto& crate : crates_) pending = pending || crate.step;
    if (!pending) place_step();
    pending = !targets_.empty();
    for (const auto& crate : crates_) pending = pending || crate.step;
    if (!pending) finish_training(true);
    else if (!units_[active_].health) finish_training(config_.scenario->scored && taken_ > 0);
    else if (round_left_ == 0) finish_training(config_.scenario->scored && taken_ > 0);
    else if (phase_ == Phase::aiming) remaining_ = round_left_;
}

void Match::apply_scenario_strikes() {
    for (const ScenarioEvent& event : config_.scenario->events) {
        if (event.turn != turns_taken_) continue;
        if (event.kind == ScenarioKind::earthquake) {
            for (int i = 0; i < weapon_def(Weapon::earthquake).count; ++i) {
                const int x = static_cast<int>(random() % world_width);
                terrain_.carve({static_cast<double>(x), terrain_.surface(x) + static_cast<double>(random() % 12)},
                               8.0 + random() % 10);
            }
        } else if (event.kind == ScenarioKind::armageddon) {
            const auto& def = weapon_def(Weapon::armageddon);
            for (int i = 0; i < def.count; ++i) {
                const int x = static_cast<int>(random() % world_width);
                if (terrain_.surface(x) < world_height)
                    detonate({static_cast<double>(x), static_cast<double>(terrain_.surface(x))}, def.child);
            }
        } else if (event.kind == ScenarioKind::nuclear) {
            for (auto& target : units_)
                if (target.health > 1) damage_unit(target, Weapon::nuclear, target.health / 2, 0.0);
            raise_water(10.0);
        } else if (event.kind == ScenarioKind::flood) {
            raise_water(event.amount / 2.0);
        }
    }
}

void Match::add_scenario_events() {
    for (const ScenarioEvent& event : config_.scenario->events) {
        if (event.turn != turns_taken_ || event.kind >= ScenarioKind::earthquake) continue;
        if (training() && turns_taken_ > 0) continue;
        Vec2 place{static_cast<double>(event.x), static_cast<double>(event.y)};
        const double foot = event.kind == ScenarioKind::mine ? 3.0 : event.kind == ScenarioKind::barrel ? 6.0 : 7.0;
        if (event.on_ground)  // rest it on the first ground below
            while (place.y < world_height - 14 && !terrain_.solid({place.x, place.y + foot + 1.0})) place.y += 1.0;
        if (event.kind == ScenarioKind::mine) {
            map_mines_.push_back({place, -1});
        } else if (event.kind == ScenarioKind::barrel) {
            barrels_.push_back({place});
        } else {
            Crate crate;
            crate.position = place;
            crate.kind = event.kind == ScenarioKind::health_crate ? CrateKind::health : CrateKind::weapon;
            crate.content = static_cast<Weapon>(event.weapon);
            crate.amount = event.amount;
            crate.vital = event.vital;
            crates_.push_back(crate);
        }
    }
}

// The mission's own end conditions; true when one of them settled the match.
bool Match::finish_scenario() {
    const Scenario& s = *config_.scenario;
    int enemy = 1;
    for (int team = 1; team < config_.teams; ++team)
        if (!friendly(team, 0)) { enemy = team; break; }
    bool won = false, lost = false;
    for (std::size_t team = 0; team < s.teams.size(); ++team)
        for (std::size_t n = 0; n < s.teams[team].units.size(); ++n)
            if (s.teams[team].units[n].vital &&
                !units_[team * static_cast<std::size_t>(config_.units_per_team) + n].health)
                (friendly(static_cast<int>(team), 0) ? lost : won) = true;
    if (s.goal == Goal::collect_crate) {
        if (vital_crate_taken_ >= 0) {
            // Rules 56: "wait until the crates are gone, then success" means all of them, and those still to come.
            bool more = false;
            if (extended() && s.all_crates) {
                for (const auto& crate : crates_) more = more || crate.kind != CrateKind::utility;
                for (const auto& event : s.events)
                    more = more || (event.turn > turns_taken_ && (event.kind == ScenarioKind::weapon_crate ||
                                                                  event.kind == ScenarioKind::health_crate));
            }
            if (!friendly(vital_crate_taken_, 0)) lost = true;
            else if (!more) won = true;
        }
        lost = lost || vital_crate_lost_;
    } else if (s.goal == Goal::destroy_crate) {
        won = won || vital_crate_lost_;
        lost = lost || vital_crate_taken_ >= 0;
    }
    bool players = false, enemies = false;
    for (const auto& unit : units_)
        if (unit.health) (friendly(unit.team, 0) ? players : enemies) = true;
    lost = lost || !players;
    won = won || (!enemies && (s.goal == Goal::eliminate || s.goal == Goal::survive));
    if (!won && !lost) return false;
    winner_ = lost ? enemy : 0;
    phase_ = Phase::finished;
    emit(EventKind::match_finished, {}, weapon_, 0, winner_);
    return true;
}

void Match::leave_ground(double up, double forward) {
    auto& u = units_[active_];
    u.vertical_velocity = up;
    u.horizontal_velocity = u.facing * forward;
    u.grounded = false;
    crouch_left_ = 0;
    switched_allowed_ = false;
    emit(EventKind::jump, u.position, weapon_, 0, u.team);
}

void Match::jump_keys(const Input& input) {
    auto& u = units_[active_];
    const bool can = u.health && u.grounded && !u.rope_hooked && !u.rope_extending && !jet_ && !chute_ && !bungee_ &&
                     !stationary(config_, active_);
    if (config_.rules_version >= 57 && crouch_left_ > 0) {  // crouched: only the second press counts
        if (!can) crouch_left_ = 0;
        else if (input.high_jump) leave_ground(backflip_speed, -backflip_drift);
        else if (--crouch_left_ == 0) leave_ground(high_jump_speed, 0.0);
        return;
    }
    if (input.jump && !jet_ && !chute_ && !bungee_) jump_active();
    else if (config_.rules_version >= 57 && input.high_jump && can) crouch_left_ = crouch_ticks;
}

void Match::jump_active() {
    auto& u = units_[active_];
    if (!u.grounded || stationary(config_, active_)) return;
    u.vertical_velocity = jump_for(config_.rules_version);
    if (config_.rules_version >= 41) u.horizontal_velocity = u.facing * hop_speed;
    u.grounded = false;
    switched_allowed_ = false;
    emit(EventKind::jump, u.position, weapon_, 0, u.team);
}

// Rules 55: up thrusts against gravity, left and right push; only thrust burns fuel. Values are the engine's own.
void Match::fly_jet(const Input& input) {
    auto& u = units_[active_];
    if (!u.health || jet_fuel_ <= 0) {
        jet_ = false;
        return;
    }
    const bool up = input.aim > 0;
    const int side = input.move < 0 ? -1 : (input.move > 0 ? 1 : 0);
    // Rules 56: the reference burns fuel by thrust (each direction on its own) and pushes harder sideways.
    const double limit = extended() ? 125.0 : 90.0, across = extended() ? 250.0 : 180.0;
    if (extended()) jet_fuel_ = std::max(0, jet_fuel_ - (up ? 1 : 0) - (side && !u.grounded ? 1 : 0));
    else if (up || (side && !u.grounded)) --jet_fuel_;
    if (up) {
        const double gravity_now = gravity_for(config_.rules_version) * (low_gravity_ ? 0.4 : 1.0);
        u.vertical_velocity = std::max(-limit, u.vertical_velocity - (gravity_now + 200.0) * tick_seconds);
        u.grounded = false;
        switched_allowed_ = false;
    }
    if (side && !u.grounded) {
        u.facing = side;
        u.horizontal_velocity = std::clamp(u.horizontal_velocity + side * across * tick_seconds,
                                           extended() ? -limit : -80.0, extended() ? limit : 80.0);
    }
}

// Rules 55: a torch burns a tunnel forward, level or at a slant; a drill bores straight down. Whoever is in the way
// is hurt once. Pressing fire again stops early, and the retreat follows. Speeds and damage are the engine's own.
void Match::dig(const Input& input) {
    auto& u = units_[active_];
    const double radius = unit_radius + 2.0;
    --dig_left_;
    Vec2 face = u.position;
    // Both work from the ground: over a hollow the bearer drops to the next floor and carries on.
    bool ground = false;
    for (int below = 1; below <= static_cast<int>(unit_radius) + 6; ++below)
        ground = ground || terrain_.solid({u.position.x, u.position.y + below});
    if (!ground && (dig_weapon_ == Weapon::drill || dig_dir_.y >= -0.2)) {
        if (body_clear({u.position.x, u.position.y + 1.5})) u.position.y += 1.5;
        u.vertical_velocity = 0.0;
        u.grounded = false;
    } else if (dig_weapon_ == Weapon::drill) {
        terrain_.carve({u.position.x, u.position.y + 1.0}, radius);
        u.position.y += extended() ? 0.25 : 0.35;
        u.vertical_velocity = 0.0;
        u.grounded = true;
        face = {u.position.x, u.position.y + unit_radius + 2.0};
    } else {
        const double pace = extended() ? 0.225 / std::max(0.5, std::abs(dig_dir_.x)) : 0.35;  // the reference holds the level speed
        const Vec2 next{u.position.x + dig_dir_.x * pace, u.position.y + dig_dir_.y * pace};
        terrain_.carve({next.x + dig_dir_.x * 3.0, next.y + dig_dir_.y * 3.0 - 0.5}, radius);
        if (body_clear(next)) u.position = next;
        face = {u.position.x + dig_dir_.x * (unit_radius + 2.0), u.position.y + dig_dir_.y * (unit_radius + 2.0)};
        u.vertical_velocity = 0.0;
        u.grounded = true;
    }
    for (std::size_t i = 0; i < units_.size() && i < 64; ++i) {
        auto& other = units_[i];
        if (i == active_ || !other.health || (dig_hit_ >> i & 1u) || distance(face, other.position) > unit_radius + 3.0) continue;
        dig_hit_ |= std::uint64_t{1} << i;
        if (extended()) {  // thrown up and to a side, as far as the reference's 2.1 px a tick each way
            const double side = dig_weapon_ == Weapon::drill ? (random() % 2 ? 1.0 : -1.0) : u.facing;
            damage_unit(other, dig_weapon_, 15, 53.0);
            other.horizontal_velocity = side * 53.0;
        } else {
            damage_unit(other, dig_weapon_, 15, dig_weapon_ == Weapon::drill ? 0.0 : u.facing * 60.0);
        }
    }
    if (input.release || u.position.y >= water_level_ - 6) dig_left_ = 0;
    if (dig_left_ <= 0) {
        phase_ = Phase::settling;
        settle_ticks_ = settle_duration;
        if (!extended()) begin_retreat();  // the reference gives no time to walk away from these two
    }
}

// Rules 56: the explosion of the things that blow up (a fallen worm, a crate, a barrel), as the reference has it:
// the damage falls off evenly to (damage + 2) cells away and throws outwards; the crater is its own size.
void Match::burst_at(Vec2 centre, int damage, Weapon weapon) {
    // The reference's crater: a fixed table step for each 100/15 of damage.
    const int strength = damage * damage_factor();
    const double crater = ((strength * 15 / 100) * 94 / 15 + 6) / 2.0;
    const double reach = strength + 2.0;
    terrain_.carve(centre, crater);
    emit(EventKind::explosion, centre, weapon, static_cast<int>(crater));
    blasts_.push_back({centre, crater, 18});
    for (auto& unit : units_) {
        if (!unit.health || unit.frozen) continue;
        const double d = distance(centre, unit.position);
        const int hurt = d < reach ? static_cast<int>(damage * (reach - d) / reach) : 0;
        if (hurt <= 0) continue;
        const Vec2 away = d > 0.5 ? Vec2{(unit.position.x - centre.x) / d, (unit.position.y - centre.y) / d} : Vec2{0.0, -1.0};
        damage_unit(unit, weapon, hurt, 0.0);
        if (!unit.health) continue;
        unit.horizontal_velocity = away.x * hurt * 5.0;
        unit.vertical_velocity = away.y * hurt * 5.0;
        unit.grounded = false;
    }
    for (auto it = targets_.begin(); it != targets_.end();) {
        if (distance(centre, it->position) < reach) {
            take_item(it->bonus);
            it = targets_.erase(it);
        } else {
            ++it;
        }
    }
    detonate_barrels(centre, reach - 4.0);
    detonate_crates(centre, reach - 4.0);
    std::vector<Vec2> hit;
    for (auto it = map_mines_.begin(); it != map_mines_.end();) {
        if (distance(centre, it->position) < reach) { hit.push_back(it->position); it = map_mines_.erase(it); }
        else ++it;
    }
    for (const Vec2& place : hit) detonate(place, Weapon::mine);
}

void Match::drop_object(Vec2& position, double& fall, double below) {
    fall += gravity_for(config_.rules_version) * tick_seconds * tick_seconds;
    for (double left = fall; left > 0.0; left -= 1.0) {
        if (terrain_.solid(static_cast<int>(position.x), static_cast<int>(position.y + below))) {
            fall = 0.0;
            return;
        }
        position.y += std::min(1.0, left);
    }
}

// Rules 55: when a turn ends, those who fell go off one after the other, as in the reference, and may take
// their neighbours with them.
void Match::bury_fallen() {
    constexpr double blast = 14.0;
    for (bool again = true; again;) {
        again = false;
        for (auto& fallen : units_) {
            if (fallen.health || fallen.buried) continue;
            fallen.buried = true;
            const Vec2 at = fallen.position;
            if (at.x < 0 || at.x >= world_width || at.y >= std::min<double>(water_level_ - 6, world_height)) continue;  // the sea took it
            if (extended()) {
                const std::size_t standing = static_cast<std::size_t>(std::count_if(units_.begin(), units_.end(), [](const Unit& u) { return u.health > 0; }));
                int before = 0, after = 0;
                for (const auto& unit : units_) before += unit.health;
                burst_at({at.x, at.y + 5.0}, 30, Weapon::mine);
                for (const auto& unit : units_) after += unit.health;
                again = again || after < before || standing == 0;
                while (fallen.position.y < world_height - unit_radius &&
                       !terrain_.solid({fallen.position.x, fallen.position.y + unit_radius + 1.0}))
                    fallen.position.y += 1.0;
                continue;
            }
            terrain_.carve(at, blast);
            emit(EventKind::explosion, at, Weapon::mine, static_cast<int>(blast), fallen.team);
            blasts_.push_back({at, blast, 18});
            for (auto& unit : units_) {
                if (!unit.health) continue;
                const double d = distance(at, unit.position);
                if (d >= blast + unit_radius) continue;
                damage_unit(unit, Weapon::mine, static_cast<int>(25 * (1.0 - d / (blast + unit_radius))) + 1,
                            unit.position.x < at.x ? -40.0 : 40.0);
                again = true;
            }
            // The grave comes to rest on whatever is left below.
            while (fallen.position.y < world_height - unit_radius &&
                   !terrain_.solid({fallen.position.x, fallen.position.y + unit_radius + 1.0}))
                fallen.position.y += 1.0;
        }
    }
}

void Match::end_turn() {
    if (training()) {  // shots do not end it: the same unit goes on while the clock runs
        if (!units_[active_].health || round_left_ == 0) {
            finish_training(config_.scenario->scored && taken_ > 0);
            return;
        }
        phase_ = Phase::aiming;
        remaining_ = round_left_;
        charge_ = 0;
        turn_age_ = 0;
        switched_allowed_ = true;
        retreat_left_ = 0;
        if (!available(weapon_)) hold_available_weapon(weapon_);
        return;
    }
    if (config_.rules_version >= 3) ++turns_taken_;
    if (schemed() && weapon_ != Weapon::skip && weapon_ != Weapon::surrender && weapon_ != Weapon::selectworm)
        kept_weapon_[static_cast<std::size_t>(active_team_)] = weapon_;
    if (schemed() && round_left_ == 0 && !sudden_ && config_.scheme.sudden_death == 0) {
        winner_ = -1;  // the round simply ends
        phase_ = Phase::finished;
        emit(EventKind::match_finished, {}, weapon_, 0, winner_);
        return;
    }
    if (schemed()) advance_sudden_death();
    if (config_.scenario) apply_scenario_strikes();
    if (schemed() && config_.mode == MatchMode::skirmish) bury_fallen();
    int surviving_teams = 0;
    int last_team = -1;
    for (int team = 0; team < config_.teams; ++team) {
        const bool alive = std::any_of(units_.begin(), units_.end(),
            [team](const Unit& u) { return u.team == team && u.health > 0; });
        if (alive) {
            ++surviving_teams;
            last_team = team;
        }
    }
    if (config_.objective == 1 && std::any_of(units_.begin(), units_.end(),
            [](const Unit& u) { return u.team == 0 && u.health < 100; })) {
        winner_ = 1;  // a unit of yours was hurt: the clean-run objective failed
        phase_ = Phase::finished;
        emit(EventKind::match_finished, {}, weapon_, 0, winner_);
        return;
    }
    if (config_.objective == 2 && !units_.empty() && units_.front().health <= 0) {
        winner_ = 1;  // the escorted unit (first unit of team 0) fell: the objective failed
        phase_ = Phase::finished;
        emit(EventKind::match_finished, {}, weapon_, 0, winner_);
        return;
    }
    if (config_.scenario) {
        if (finish_scenario()) return;
    } else if (surviving_teams <= 1) {
        winner_ = last_team;
        phase_ = Phase::finished;
        emit(EventKind::match_finished, {}, weapon_, 0, winner_);
        return;
    }
    if (config_.mode != MatchMode::skirmish) {
        if (config_.mode == MatchMode::challenge && turns_taken_ >= config_.turn_limit) {
            winner_ = 1;
            phase_ = Phase::finished;
            emit(EventKind::match_finished, {}, weapon_, 0, winner_);
        } else {
            start_turn(0);
        }
        return;
    }

    start_turn(next_team());
}

bool Match::body_clear(Vec2 p) const {
    if (p.x < unit_radius || p.x >= world_width - unit_radius) return false;
    return !terrain_.solid({p.x, p.y}) &&
           !terrain_.solid({p.x - unit_radius + 1, p.y}) &&
           !terrain_.solid({p.x + unit_radius - 1, p.y}) &&
           !terrain_.solid({p.x, p.y - unit_radius + 1}) &&
           !terrain_.solid({p.x, p.y + unit_radius - 1});
}

double Match::girder_angle() const { return (girder_index_ % 8 - 4) * pi / 8.0; }
double Match::girder_length() const { return girder_index_ >= 8 ? 70.0 : 35.0; }  // the reference's 140 and 70 px

// Rules 56: the whole girder inside the map and above the water, over no land and touching nothing.
bool Match::girder_fits(int x, int y) const {
    const Vec2 along{std::cos(girder_angle()), std::sin(girder_angle())};
    const double half = girder_length() / 2.0, side = girder_thickness / 2.0;
    const auto local = [&](Vec2 p) {
        const double dx = p.x - x, dy = p.y - y;
        return Vec2{dx * along.x + dy * along.y, dy * along.x - dx * along.y};
    };
    const int reach = static_cast<int>(half + side) + 1;
    for (int j = y - reach; j <= y + reach; ++j)
        for (int i = x - reach; i <= x + reach; ++i) {
            const Vec2 q = local({static_cast<double>(i), static_cast<double>(j)});
            if (std::abs(q.x) > half || std::abs(q.y) > side) continue;
            if (i < 0 || i >= world_width || j < 0 || j >= world_height || j >= water_level_ || terrain_.solid(i, j)) return false;
        }
    const auto touches = [&](Vec2 p, double radius) {
        const Vec2 q = local(p);
        return std::hypot(std::max(0.0, std::abs(q.x) - half), std::max(0.0, std::abs(q.y) - side)) < radius;
    };
    for (const auto& unit : units_) if (unit.health && touches(unit.position, unit_radius)) return false;
    for (const auto& crate : crates_) if (touches(crate.position, 7.0)) return false;
    for (const auto& barrel : barrels_) if (touches(barrel.position, barrel_radius)) return false;
    for (const auto& mine : map_mines_) if (touches(mine.position, 3.0)) return false;
    for (const auto& target : targets_) if (touches(target.position, target_radius)) return false;
    return true;
}

// Rules 56: the worm under its canopy or at the end of its cord. Reference values turned into this world's units.
void Match::hang(Unit& unit) {
    const double slow = low_gravity_ ? 0.4 : 1.0;
    if (chute_) {
        // Settles at 24 px/s of fall (12 holding up, 36 holding down) and 12 px/s sideways; no wind.
        const double fall = (24.0 - 12.0 * hang_aim_) * slow;
        unit.vertical_velocity += (fall - unit.vertical_velocity) * 0.17;
        unit.horizontal_velocity += (12.0 * hang_move_ - unit.horizontal_velocity) * 0.17;
    } else {
        const Vec2 d{unit.position.x - bungee_anchor_.x, unit.position.y - bungee_anchor_.y};
        const double length = std::max(1.0, std::hypot(d.x, d.y));
        const Vec2 out{d.x / length, d.y / length};
        Vec2 v{unit.horizontal_velocity, unit.vertical_velocity + gravity_for(config_.rules_version) * slow * tick_seconds};
        const double pull = (length > bungee_rest_ ? 8.33 * (length - bungee_rest_) : 0.0) + 62.5 * hang_aim_;
        v.x += (62.5 * hang_move_ - out.x * pull) * tick_seconds;
        v.y -= out.y * pull * tick_seconds;
        v.x *= 0.9958;
        v.y *= 0.9958;
        const double radial = v.x * out.x + v.y * out.y;
        const double excess = radial - std::clamp(radial, -200.0, 200.0);
        unit.horizontal_velocity = v.x - out.x * excess;
        unit.vertical_velocity = v.y - out.y * excess;
    }
    const Vec2 next{unit.position.x + unit.horizontal_velocity * tick_seconds,
                    unit.position.y + unit.vertical_velocity * tick_seconds};
    const bool landing = chute_ && !body_clear({next.x, next.y}) && unit.vertical_velocity > 0.0;
    if (body_clear(next)) {
        unit.position = next;
        unit.grounded = false;
    } else if (chute_) {
        if (body_clear({unit.position.x, next.y})) unit.position.y = next.y, unit.horizontal_velocity = 0.0;
        else if (landing) {
            while (body_clear({unit.position.x, unit.position.y + 0.25})) unit.position.y += 0.25;
            unit.grounded = true;
            unit.horizontal_velocity = unit.vertical_velocity = 0.0;
            chute_ = false;
        }
    } else {
        unit.horizontal_velocity *= -0.6;
        unit.vertical_velocity *= -0.6;
    }
}

// Rules 56: walking off a high enough ledge with the bungee in hand hooks it to the ledge.
void Match::catch_on_bungee(Vec2 ledge) {
    auto& u = units_[active_];
    constexpr double least = 60.0;  // about 120 reference px
    double drop = 0.0;
    while (drop < world_height && u.position.y + drop < water_level_ && body_clear({u.position.x, u.position.y + drop + 1.0}))
        drop += 1.0;
    if (drop < least) return;
    bungee_ = true;
    bungee_anchor_ = ledge;
    bungee_rest_ = drop * 0.875 - 25.0;
    u.grounded = false;
    u.horizontal_velocity = u.facing * 20.0;
    u.vertical_velocity = 0.0;
    switched_allowed_ = false;
    consume(Weapon::bungee);
    emit(EventKind::launch, ledge, Weapon::bungee, 0, active_team_);
}

void Match::update_units() {
    for (auto& unit : units_) {
        if (!unit.health) continue;
        // Rules 51: while the rope is out, update_rope moves the worm (fixed while the tip flies, pendulum when hooked).
        if (config_.rules_version >= 51 && (unit.rope_extending || unit.rope_hooked)) continue;
        // A torch or drill holds its bearer on the line it is cutting.
        if (dig_left_ > 0 && &unit == &units_[active_]) continue;
        if (extended() && &unit == &units_[active_]) {
            // The parachute in hand opens by itself in a fast enough fall (8 reference px a tick).
            if (!chute_ && !bungee_ && !jet_ && weapon_ == Weapon::parachute && phase_ == Phase::aiming &&
                !unit.grounded && unit.vertical_velocity > 200.0 && available(Weapon::parachute)) {
                chute_ = true;
                consume(Weapon::parachute);
                emit(EventKind::launch, unit.position, Weapon::parachute, 0, unit.team);
            }
            if (chute_ || bungee_) {
                hang(unit);
                if (unit.position.y >= water_level_ - 6) {
                    unit.health = 0;
                    chute_ = bungee_ = false;
                    emit(EventKind::lost_unit, unit.position, weapon_, 0, unit.team);
                }
                continue;
            }
        }
        unit.vertical_velocity += gravity_for(config_.rules_version) * (low_gravity_ ? 0.4 : 1.0) * tick_seconds;
        if (slow_fall_ && unit.vertical_velocity > 90.0) unit.vertical_velocity = 90.0;
        const double dy = unit.vertical_velocity * tick_seconds;
        const int substeps = std::max(1, static_cast<int>(std::ceil(std::abs(dy))));
        unit.grounded = false;
        if (config_.rules_version >= 41 && unit.horizontal_velocity != 0.0) {
            const Vec2 across{unit.position.x + unit.horizontal_velocity * tick_seconds, unit.position.y};
            if (body_clear(across)) unit.position = across; else unit.horizontal_velocity = 0.0;
        }
        for (int i = 0; i < substeps; ++i) {
            Vec2 proposed{unit.position.x, unit.position.y + dy / substeps};
            if (!body_clear(proposed)) {
                unit.grounded = dy >= 0.0;
                if (unit.grounded) unit.horizontal_velocity = 0.0;
                // Rules 47: a hard landing hurts (own tuning: nothing below 260 px/s, then one point per 12 px/s, at most 25).
                // Rules 48: reference-measured curve: damage starts at 206 px/s and grows one point per 9 px/s (no cap other than the health).
                if (config_.rules_version >= 47 && unit.grounded && (!schemed() || config_.scheme.fall_damage)) {
                    const double v = unit.vertical_velocity;
                    int hurt = 0;
                    if (config_.rules_version >= 48) { if (v >= 206.0) hurt = static_cast<int>((v - 206.0) / 9.0) + 1; }
                    else if (v > 260.0) hurt = std::min(25, static_cast<int>((v - 260.0) / 12.0) + 1);
                    hurt = unit.frozen ? 0 : hurt * damage_factor();
                    if (hurt > 0) {
                        const int actual = std::min(hurt, unit.health);
                        unit.health -= actual;
                        emit(EventKind::damage, unit.position, weapon_, actual, unit.team);
                        if (!unit.health) emit(EventKind::lost_unit, unit.position, weapon_, 0, unit.team);
                    }
                }
                unit.vertical_velocity = 0;
                break;
            }
            unit.position = proposed;
        }
        if (unit.position.y >= water_level_ - 6) {
            unit.health = 0;
            emit(EventKind::lost_unit, unit.position, weapon_, 0, unit.team);
        }
    }
}

// Rules 51: rope (weapon id 37). Reference: the tip flies 20 px per 50 Hz tick (worm state 0x70, routine 0x519a60),
// the length changes 4 px per tick (routines 0x513f00 and 0x500d00), the lowest crossing keeps 19/20 of the speed
// (0x4fcdf0). Pending measurement, own values for now: maximum length, swing torque per unit of move, damping rule.
void Match::update_rope(const Input& input) {
    if (config_.rules_version < 51 || units_.empty()) return;
    Unit& u = units_[active_];
    if (!u.health) return;
    // Reference units are 2 engine px (the gravity note in this file: 600 reference px/s2 = 300 engine px/s2), so the
    // reference values below are halved. Tip 1000 ref px/s (20 px per 50 Hz tick), reel 200 ref px/s (4 px per tick),
    // minimum 10 ref px (seen in the trace), maximum 90 x 21/5 ref px for the Blast Zone scheme (byte +0x4349 of the
    // scheme block, read at tick 700 of replay rq_u). The engine has no scheme selection yet.
    constexpr double tip_speed = 500.0;   // engine px/s
    constexpr double reel_speed = 100.0;  // engine px/s
    constexpr double min_length = 5.0;    // engine px
    constexpr double max_length = 189.0;  // engine px
    constexpr double swing_torque = 4.0;  // rad/s2 per unit of move, pending calibration
    constexpr double rope_restoring_scale = 1.14;  // rules 53: calibrated to the reference swing period (see CALIBRATION.md)
    constexpr double crossing_damping = 19.0 / 20.0;
    const auto release = [&u, this]() {
        const double v = u.rope_length * u.rope_omega;
        u.rope_hooked = false;
        u.horizontal_velocity = v * std::cos(u.rope_angle);
        u.vertical_velocity = -v * std::sin(u.rope_angle);
        u.grounded = false;
    };

    if (u.rope_extending) {
        if (input.jump) { u.rope_extending = false; return; }
        u.rope_tip.x += u.rope_dir.x * tip_speed * tick_seconds;
        u.rope_tip.y += u.rope_dir.y * tip_speed * tick_seconds;
        const double reach = std::hypot(u.rope_tip.x - u.position.x, u.rope_tip.y - u.position.y);
        if (reach > max_length || u.rope_tip.x < 0.0 || u.rope_tip.x >= world_width || u.rope_tip.y >= world_height) {
            u.rope_extending = false;  // the tip left the world or the rope is too long: no hook
            return;
        }
        if (terrain_.solid(u.rope_tip)) {
            u.rope_extending = false;
            u.rope_hooked = true;
            u.rope_anchor = u.rope_tip;
            u.rope_length = std::max(min_length, reach);
            u.rope_angle = std::atan2(u.position.x - u.rope_anchor.x, u.position.y - u.rope_anchor.y);
            u.rope_omega = 0.0;
            // Rules 57: as in the reference, a shot that misses costs nothing; the rope is spent when it takes hold,
            // once until the worm lands.
            if (config_.rules_version >= 57 && !roped_) {
                consume(Weapon::rope);
                roped_ = true;
            }
        }
        return;
    }
    if (!u.rope_hooked) return;
    if (input.jump || (config_.rules_version >= 57 && input.release)) { release(); return; }
    // aim > 0 is the up key: it shortens the rope.
    u.rope_length = std::clamp(u.rope_length - input.aim * reel_speed * tick_seconds, min_length, max_length);
    // Rules 53: the reference swing is about 14 % stiffer than a pendulum under the free-fall gravity (small swings
    // measured on the 50 Hz trace of the rope: half period 66.25 ticks, the pendulum gives 70.8); the cause is not identified.
    const double stiffness = config_.rules_version >= 53 ? rope_restoring_scale : 1.0;
    const double g = gravity_for(config_.rules_version) * (low_gravity_ ? 0.4 : 1.0) * stiffness;
    const double previous = u.rope_angle;
    const double alpha = -(g / u.rope_length) * std::sin(u.rope_angle) + input.move * swing_torque;
    u.rope_omega += alpha * tick_seconds;
    u.rope_angle += u.rope_omega * tick_seconds;
    if ((previous > 0.0 && u.rope_angle <= 0.0) || (previous < 0.0 && u.rope_angle >= 0.0))
        u.rope_omega *= crossing_damping;
    const Vec2 next{u.rope_anchor.x + u.rope_length * std::sin(u.rope_angle),
                    u.rope_anchor.y + u.rope_length * std::cos(u.rope_angle)};
    // Terrain pins the worm on the rope (the reference keeps a worm on a short rope still); only jump releases.
    if (body_clear(next)) u.position = next;
    else u.rope_omega = 0.0;
}

void Match::emit(EventKind kind, Vec2 position, Weapon weapon, int amount, int team) {
    events_.push_back({kind, tick_, position, weapon, amount, team});
}

void Match::fire(double power) {
    guide_valid_ = false;
    projectiles_.push_back(launch(units_[active_], std::clamp(power, 0.17, 1.0), weapon_, config_.rules_version));
    // Rules 49: the reference keyboard fuse (keys 1 to 5) only acts on the grenade, cluster bomb and banana; the sheep,
    // mole bomb, planted mine and dynamite keep their own fixed fuse (checked with keys 1 and 5 in the reference).
    if (config_.rules_version >= 50 && weapon_ == Weapon::supersheep)  // reference: launched and walking like a sheep; the second press makes it fly
        projectiles_.back() = launch(units_[active_], std::clamp(power, 0.17, 1.0), Weapon::sheep, config_.rules_version), projectiles_.back().weapon = Weapon::supersheep;
    const bool fixed_fuse = (config_.rules_version >= 34 && weapon_ == Weapon::dynamite) ||
        (config_.rules_version >= 49 && (weapon_ == Weapon::sheep || weapon_ == Weapon::molebomb || weapon_ == Weapon::mine)) ||
        (config_.rules_version >= 50 && weapon_ == Weapon::supersheep);
    if (config_.rules_version >= 7 && is_fused(weapon_) && fuse_setting_ && !fixed_fuse) projectiles_.back().fuse = fuse_setting_ * 60;  // rules 34: the reference dynamite fuse is fixed
    charge_ = 0;
    phase_ = Phase::projectile;
    emit(EventKind::launch, projectiles_.back().position, weapon_, 0, active_team_);
    consume(weapon_);
    begin_retreat();
}

void Match::detonate(Vec2 position, Weapon weapon) {
    const auto spec = weapon_spec(weapon);
    // Rules 19: the blast uses shot_radius, so the per-weapon overrides of rules 15-17 reach the real crater
    // (rules 15-18 applied them only to the AI's scoring, a defect kept frozen for the old tapes).
    const double radius = (config_.rules_version >= 19 ? shot_radius(weapon, config_.rules_version)
                                                       : radius_for(config_.rules_version, spec.radius)) * damage_factor();
    terrain_.carve(position, radius);
    emit(EventKind::explosion, position, weapon, static_cast<int>(radius));
    for (auto& unit : units_) {
        if (!unit.health || unit.frozen) continue;
        const double d = distance(position, unit.position);
        if (d < radius + unit_radius) {
            const int damage = static_cast<int>(damage_for(config_.rules_version, spec.damage) * damage_factor() *
                                                (1.0 - d / (radius + unit_radius)));
            const int actual_damage = std::min(unit.health, damage);
            unit.health = std::max(0, unit.health - damage);
            if (actual_damage) emit(EventKind::damage, unit.position, weapon, actual_damage, unit.team);
            if (unit.health) unit.vertical_velocity = -knockback_for(config_.rules_version) * (1.0 - d / (radius + unit_radius));
            else emit(EventKind::lost_unit, unit.position, weapon, 0, unit.team);
        }
    }
    blasts_.push_back({position, radius, 18});
    for (auto it = targets_.begin(); it != targets_.end();) {
        if (distance(position, it->position) < radius + target_radius) {
            take_item(it->bonus);
            it = targets_.erase(it);
        } else {
            ++it;
        }
    }
    if (config_.rules_version >= 31) detonate_barrels(position, radius);
    detonate_crates(position, radius);
    if (config_.rules_version >= 32) {  // a blast also sets off the mines it reaches
        std::vector<Vec2> hit;
        for (auto it = map_mines_.begin(); it != map_mines_.end();) {
            if (distance(position, it->position) < radius + 3.0) { hit.push_back(it->position); it = map_mines_.erase(it); }
            else ++it;
        }
        for (const Vec2& place : hit) detonate(place, Weapon::mine);
    }
}

// Rules 32: a unit within 18 px arms a map mine (one second fuse); a mine without ground falls and is lost under the world.
void Match::update_map_mines() {
    for (auto it = map_mines_.begin(); it != map_mines_.end();) {
        if (extended()) drop_object(it->position, it->fall, 4.0);
        else if (!terrain_.solid(static_cast<int>(it->position.x), static_cast<int>(it->position.y + 4))) it->position.y += 1.0;
        if (it->fuse < 0)
            for (const auto& unit : units_)
                if (unit.health && distance(unit.position, it->position) < 18.0) { it->fuse = schemed() ? std::max(1, config_.scheme.mine_delay * 60) : 60; break; }
        if (it->fuse > 0 && --it->fuse == 0) {
            const Vec2 place = it->position;
            it = map_mines_.erase(it);
            detonate(place, Weapon::mine);
            continue;
        }
        it = it->position.y > world_height + 20.0 ? map_mines_.erase(it) : it + 1;
    }
}

// Rules 31: every barrel inside the blast goes off with a charge-sized blast of its own (chains resolve in order).
void Match::detonate_barrels(Vec2 position, double radius) {
    std::vector<Vec2> hit;
    for (auto it = barrels_.begin(); it != barrels_.end();) {
        if (distance(position, it->position) < radius + barrel_radius) {
            hit.push_back(it->position);
            it = barrels_.erase(it);
        } else {
            ++it;
        }
    }
    for (const Vec2& place : hit) {
        if (extended()) burst_at(place, 50, Weapon::charge);
        else detonate(place, Weapon::charge);
    }
}

namespace {
constexpr double crate_radius = 7.0;
constexpr bool is_utility(Weapon weapon) {
    return weapon == Weapon::jetpack || weapon == Weapon::lowgravity || weapon == Weapon::fastwalk ||
           weapon == Weapon::laser || weapon == Weapon::invisible;
}
}

// At most one crate per turn: the scheme's three chances share one draw. Weapons follow the scheme's weights.
void Match::drop_crate() {
    const Scheme& s = config_.scheme;
    const int roll = static_cast<int>(random_word(crate_state_) % 100u);
    Crate crate;
    if (roll < s.weapon_crates) {
        crate.kind = CrateKind::weapon;
        unsigned total = 0;
        for (int i = 0; i < weapon_slots(config_.rules_version); ++i)
            if (!is_utility(static_cast<Weapon>(i))) total += s.crate_weight[static_cast<std::size_t>(i)];
        if (!total) return;
        unsigned pick = random_word(crate_state_) % total;
        for (int i = 0; i < weapon_slots(config_.rules_version); ++i) {
            if (is_utility(static_cast<Weapon>(i))) continue;
            const unsigned weight = s.crate_weight[static_cast<std::size_t>(i)];
            if (pick < weight) { crate.content = static_cast<Weapon>(i); break; }
            pick -= weight;
        }
    } else if (roll < s.weapon_crates + s.utility_crates) {
        constexpr Weapon utilities[] = {Weapon::jetpack, Weapon::lowgravity, Weapon::fastwalk, Weapon::laser,
                                        Weapon::invisible};
        crate.kind = CrateKind::utility;
        crate.content = utilities[random_word(crate_state_) % 5u];
    } else if (roll < s.weapon_crates + s.utility_crates + s.health_crates) {
        crate.kind = CrateKind::health;
    } else {
        return;
    }
    // A column with somewhere to fall: from the sky, or from just under the roof of a cave.
    for (int attempt = 0; attempt < 24; ++attempt) {
        const int x = 16 + static_cast<int>(random_word(crate_state_) % static_cast<std::uint32_t>(world_width - 32));
        int y = 0;
        while (y < world_height && terrain_.solid(x, y)) ++y;
        int floor = y;
        while (floor < world_height && !terrain_.solid(x, floor)) ++floor;
        if (floor >= world_height || floor >= water_level_ - 2 * crate_radius || floor - y < 3 * crate_radius) continue;
        crate.position = {static_cast<double>(x), y + crate_radius};
        crates_.push_back(crate);
        return;
    }
}

void Match::update_crates() {
    for (auto it = crates_.begin(); it != crates_.end();) {
        const bool ground = terrain_.solid(static_cast<int>(it->position.x), static_cast<int>(it->position.y + crate_radius));
        it->landed = ground;
        it->settled = it->settled || ground;
        if (extended() && it->settled) drop_object(it->position, it->fall, crate_radius);
        else if (!ground) it->position.y += 1.0;  // under its parachute: 60 world pixels a second
        if (it->position.y >= water_level_ - 4) {
            vital_crate_lost_ = vital_crate_lost_ || it->vital;
            it = crates_.erase(it);
            continue;
        }
        Unit* taker = nullptr;
        for (auto& unit : units_)
            if (unit.health && distance(unit.position, it->position) < unit_radius + crate_radius) { taker = &unit; break; }
        if (!taker && training())  // the racing event: the flying sheep picks them up
            for (const auto& shot : projectiles_)
                if (shot.weapon == Weapon::supersheep && distance(shot.position, it->position) < crate_radius + 6.0) {
                    taker = &units_[active_];
                    break;
                }
        if (!taker) { ++it; continue; }
        if (it->kind == CrateKind::health) {
            taker->health = std::min(999, taker->health + (it->amount ? it->amount : config_.scheme.crate_health));
        } else {
            auto& left = stock_[static_cast<std::size_t>(taker->team)][static_cast<std::size_t>(it->content)];
            if (left < unlimited_ammo)
                left = static_cast<std::uint8_t>(std::min<int>(unlimited_ammo - 1, left + std::max(1, it->amount)));
        }
        pickup_ = {tick_, it->position, it->kind, it->content, taker->team};
        if (it->vital) vital_crate_taken_ = taker->team;
        if (it->step) take_item(it->bonus);
        it = crates_.erase(it);
    }
}

void Match::detonate_crates(Vec2 position, double radius) {
    std::vector<Vec2> hit;
    for (auto it = crates_.begin(); it != crates_.end();) {
        if (distance(position, it->position) < radius + crate_radius) {
            hit.push_back(it->position);
            vital_crate_lost_ = vital_crate_lost_ || it->vital;
            it = crates_.erase(it);
        } else {
            ++it;
        }
    }
    for (const Vec2& place : hit) {
        if (extended()) burst_at(place, 50, Weapon::charge);
        else detonate(place, Weapon::charge);
    }
}

// Rules 31: a barrel left without ground falls one pixel per tick and is lost under the world.
void Match::update_barrels() {
    for (auto it = barrels_.begin(); it != barrels_.end();) {
        if (extended()) drop_object(it->position, it->fall, barrel_radius + 1);
        else if (!terrain_.solid(static_cast<int>(it->position.x), static_cast<int>(it->position.y + barrel_radius + 1))) it->position.y += 1.0;
        it = it->position.y > world_height + 20.0 ? barrels_.erase(it) : it + 1;
    }
}

void Match::split(const Shot& carrier, std::vector<Shot>& next) {
    // Rules 30: reference cluster bomb craters are r16 each (five calls), far below the banana's r60 that shares
    // the fragment type, so the cluster bomb's children use the small bomb type (base 20, also the air strike's).
    const Weapon child = config_.rules_version >= 30 && carrier.weapon == Weapon::cluster ? Weapon::airstrike
                                                                                          : Weapon::fragment;
    for (int i = -2; i <= 2; ++i) {
        next.push_back({carrier.position,
            {carrier.velocity.x * 0.5 + i * 42.0, std::min(carrier.velocity.y, 0.0) - 32.0},
            child, 0});
    }
    emit(EventKind::split, carrier.position, Weapon::burst, 5);
}

void Match::update_projectiles() {
    // A single deterministic pass; secondary shots start moving next tick.
    next_projectiles_.clear();
    for (auto shot : projectiles_) {
        const Vec2 old = shot.position;
        if (own_flight(shot.weapon)) {
            fly_extended(shot, next_projectiles_);
            continue;
        }
        if (weapon_steered(shot.weapon)) {  // steered flight: constant speed, turn rate limited, no gravity
            if (guide_valid_) {
                const double want = std::atan2(guide_y_ - shot.position.y, guide_x_ - shot.position.x);
                const double have = std::atan2(shot.velocity.y, shot.velocity.x);
                double turn = want - have;
                while (turn > pi) turn -= 2 * pi;
                while (turn < -pi) turn += 2 * pi;
                const double heading = have + std::clamp(turn, -0.05, 0.05);
                const double speed = std::max(240.0, std::hypot(shot.velocity.x, shot.velocity.y));
                shot.velocity = {std::cos(heading) * speed, std::sin(heading) * speed};
            }
            shot.position.x += shot.velocity.x * tick_seconds;
            shot.position.y += shot.velocity.y * tick_seconds;
            ++shot.age;
            if (guide_valid_ && distance(shot.position, {guide_x_, guide_y_}) < 6.0) {
                detonate(shot.position, shot.weapon);
                continue;
            }
        } else if (config_.rules_version >= 50 && shot.weapon == Weapon::supersheep && shot.airborne) {
            // Rules 50, reference routine 0x50ac60: constant speed along the heading (8 per 50 Hz tick, 200 px/s here),
            // heading turned 0x5b0/65536 of a circle per tick of key (8 degrees), 400 degrees per second.
            shot.heading += steer_ * (400.0 * pi / 180.0) * tick_seconds;
            shot.velocity = {std::sin(shot.heading) * 200.0, -std::cos(shot.heading) * 200.0};
            shot.position.x += shot.velocity.x * tick_seconds;
            shot.position.y += shot.velocity.y * tick_seconds;
            ++shot.age;
        } else if (weapon_def(shot.weapon).flies && !(config_.rules_version >= 50 && shot.weapon == Weapon::supersheep)) {  // rules 18: straight flight, no gravity
            shot.position.x += shot.velocity.x * tick_seconds;
            shot.position.y += shot.velocity.y * tick_seconds;
            ++shot.age;
        } else {
            advance(shot, wind_, config_.rules_version);
        }
        if (is_fused(shot.weapon) && shot.age >= (shot.fuse ? shot.fuse : fuse_ticks(shot.weapon, config_.rules_version))) {
            if (shot.weapon == Weapon::cluster && config_.rules_version >= 36) {  // reference: carrier blast, then five bomblets
                detonate(shot.position, shot.weapon);
                scatter(shot, next_projectiles_, Weapon::airstrike, 5);
            } else if (shot.weapon == Weapon::banana && config_.rules_version >= 38) {  // reference: parent blast, then the children
                detonate(shot.position, shot.weapon);
                scatter(shot, next_projectiles_, weapon_def(shot.weapon).child, weapon_def(shot.weapon).count);
            } else if (weapon_def(shot.weapon).count > 0) {  // rules 18: no central blast, the children scatter
                scatter(shot, next_projectiles_, weapon_def(shot.weapon).child, weapon_def(shot.weapon).count);
            } else {
                detonate(shot.position, shot.weapon);
            }
            continue;
        }
        const int steps = std::max(1, static_cast<int>(std::ceil(distance(old, shot.position))));
        Vec2 previous = old;
        bool terminated = false;
        for (int i = 1; i <= steps; ++i) {
            const double t = static_cast<double>(i) / steps;
            const Vec2 p{old.x + (shot.position.x - old.x) * t,
                         old.y + (shot.position.y - old.y) * t};
            bool hit_unit = false;
            if (!is_fused(shot.weapon) || (weapon_def(shot.weapon).impact && !(config_.rules_version >= 50 && shot.weapon == Weapon::supersheep && !shot.airborne))) {
                for (std::size_t u = 0; u < units_.size(); ++u) {
                    if (!units_[u].health || (u == active_ && shot.age < 12)) continue;
                    if (std::fabs(p.x - units_[u].position.x) >= unit_radius ||
                        std::fabs(p.y - units_[u].position.y) >= unit_radius) continue;
                    if (distance(p, units_[u].position) < unit_radius) {
                        hit_unit = true;
                        break;
                    }
                }
            }
            for (const auto& target : targets_) hit_unit = hit_unit || distance(p, target.position) < target_radius;
            if (water_level_ < world_height && p.y >= water_level_) {  // risen water swallows the shot
                terminated = true;
                break;
            }
            if (outside(p) || hit_unit) {
                detonate(p, shot.weapon);
                terminated = true;
                break;
            }
            if (terrain_.solid(p)) {
                if (is_fused(shot.weapon) && (weapon_def(shot.weapon).walks || (config_.rules_version >= 50 && shot.weapon == Weapon::supersheep && !shot.airborne))) {  // rules 18: walkers follow the ground
                    // Rules 52: a dropped super sheep keeps its walking direction (reference +0x3c8), not the wind-bent velocity.
                    const bool own_dir = config_.rules_version >= 52 && shot.walk_dir != 0;
                    const double dir = own_dir ? shot.walk_dir : (shot.velocity.x < 0 ? -1.0 : 1.0);
                    const bool blocked = terrain_.solid({p.x, previous.y});
                    shot.position = previous;
                    shot.velocity.y = 0.0;
                    shot.velocity.x = dir * 45.0;
                    if (blocked) {
                        if (!terrain_.solid({previous.x, previous.y - 3.0})) shot.position.y -= 3.0;
                        else {
                            shot.velocity.x = -dir * 45.0;
                            if (own_dir) shot.walk_dir = -shot.walk_dir;
                        }
                    }
                } else if (is_fused(shot.weapon) && !weapon_def(shot.weapon).impact) {
                    // Probe each axis at the last free point, preserving the
                    // fuse across a bounce. A corner can reflect both axes.
                    const bool horizontal = terrain_.solid({p.x, previous.y});
                    const bool vertical = terrain_.solid({previous.x, p.y});
                    if (horizontal || !vertical) shot.velocity.x *= -0.62;
                    else shot.velocity.x *= 0.75;
                    if (vertical || !horizontal) shot.velocity.y *= -0.55;
                    else shot.velocity.y *= 0.75;
                    shot.position = previous;
                    if (distance({}, shot.velocity) > 12.0)
                        emit(EventKind::bounce, previous, shot.weapon);
                } else {
                    detonate(p, shot.weapon);
                    if (weapon_def(shot.weapon).split_on_impact)
                        scatter(shot, next_projectiles_, weapon_def(shot.weapon).child, weapon_def(shot.weapon).count);
                    terminated = true;
                }
                break;
            }
            previous = p;
        }
        if (!terminated) {
            // Rules 49: the generic 600-tick guard used to cut the reference sheep (1196 ticks) and mole bomb (841) short;
            // fused weapons now follow their own fuse and only a far larger guard protects against a shot that never ends.
            if (shot.age >= (config_.rules_version >= 49 ? 3600 : 600)) detonate(shot.position, shot.weapon);
            else if (shot.weapon == Weapon::burst && shot.age >= 12 && shot.velocity.y >= 0.0)
                split(shot, next_projectiles_);
            else next_projectiles_.push_back(shot);
        }
    }
    projectiles_.swap(next_projectiles_);
    if (projectiles_.empty() && !cows_left_) {
        phase_ = Phase::settling;
        settle_ticks_ = settle_duration;
    }
}

Vec2 Match::predicted_impact(const Unit& unit, double angle, int facing, double power) const {
    return predicted_impact(unit, angle, facing, power, weapon_);
}

Vec2 Match::predicted_impact(const Unit& unit, double angle, int facing, double power, Weapon weapon) const {
    Unit copy = unit;
    copy.angle = angle;
    copy.facing = facing;
    Shot s = launch(copy, power, weapon, config_.rules_version);
    for (int i = 0; i < 600; ++i) {
        const Vec2 old = s.position;
        advance(s, wind_, config_.rules_version);
        const int steps = std::max(1, static_cast<int>(std::ceil(distance(old, s.position))));
        for (int j = 1; j <= steps; ++j) {
            const double t = static_cast<double>(j) / steps;
            const Vec2 p{old.x + (s.position.x - old.x) * t,
                         old.y + (s.position.y - old.y) * t};
            if (terrain_.solid(p) || outside(p) || p.y >= water_level_) return p;
            for (const auto& target : units_) {
                if (!target.health || (&target == &unit && s.age < 12)) continue;
                // Axis test first: hypot(dx, dy) >= max(|dx|, |dy|), so it never
                // rejects a hit and skips most of the square roots.
                if (std::fabs(p.x - target.position.x) >= unit_radius ||
                    std::fabs(p.y - target.position.y) >= unit_radius) continue;
                if (distance(p, target.position) < unit_radius) return p;
            }
        }
    }
    return s.position;
}

// Where a bouncing timed weapon goes off: the flight of update_projectiles up to the end of its fuse.
Vec2 Match::predicted_rest(const Unit& unit, double angle, int facing, double power, Weapon weapon) const {
    Unit copy = unit;
    copy.angle = angle;
    copy.facing = facing;
    Shot s = launch(copy, power, weapon, config_.rules_version);
    const int fuse = fuse_ticks(weapon, config_.rules_version);
    for (int tick = 0; tick < fuse; ++tick) {
        const Vec2 old = s.position;
        advance(s, wind_, config_.rules_version);
        const int steps = std::max(1, static_cast<int>(std::ceil(distance(old, s.position))));
        Vec2 previous = old;
        for (int i = 1; i <= steps; ++i) {
            const double t = static_cast<double>(i) / steps;
            const Vec2 p{old.x + (s.position.x - old.x) * t, old.y + (s.position.y - old.y) * t};
            if (outside(p) || p.y >= water_level_) return p;
            if (terrain_.solid(p)) {
                const bool horizontal = terrain_.solid({p.x, previous.y});
                const bool vertical = terrain_.solid({previous.x, p.y});
                if (horizontal || !vertical) s.velocity.x *= -0.62;
                else s.velocity.x *= 0.75;
                if (vertical || !horizontal) s.velocity.y *= -0.55;
                else s.velocity.y *= 0.75;
                s.position = previous;
                break;
            }
            previous = p;
        }
    }
    return s.position;
}

// Rules 55: a gun at an enemy in sight, or a blow at one within arm's reach, when that beats the best arc.
int Match::forced_weapon() const {
    if (!config_.scenario) return -1;
    const auto per_team = static_cast<std::size_t>(config_.units_per_team);
    const auto& members = config_.scenario->teams[active_ / per_team].units;
    return active_ % per_team < members.size() ? members[active_ % per_team].weapon : -1;
}

bool Match::within_radius(Vec2 target) const {
    if (!config_.scenario) return true;
    const auto per_team = static_cast<std::size_t>(config_.units_per_team);
    const auto& members = config_.scenario->teams[active_ / per_team].units;
    const int radius = active_ % per_team < members.size() ? members[active_ % per_team].radius : 0;
    const Vec2 from = units_[active_].position;
    return !radius || std::fabs(target.x - from.x) + std::fabs(target.y - from.y) <= radius;
}

bool Match::clear_shot(const Unit& from, const Unit& target) const {
    const double dx = target.position.x - from.position.x, dy = target.position.y - from.position.y;
    const double range = std::hypot(dx, dy);
    for (double s = unit_radius + 1.0; s < range - unit_radius; s += 2.0) {
        const Vec2 p{from.position.x + dx * s / range, from.position.y + dy * s / range};
        if (terrain_.solid(p)) return false;
        for (const auto& other : units_)
            if (&other != &units_[active_] && other.health && friendly(other.team, active_team_) &&
                distance(p, other.position) < unit_radius) return false;
    }
    return true;
}

// Rules 56: a gunner without a line looks for one along the ground it can walk to, as the reference's does, and
// goes there; the shot is chosen again on arrival.
bool Match::ai_walk_to_shot() {
    if (ai_walks_ > 3 || ai_best_hits_ || stationary(config_, active_) || turn_age_ > 1500) return false;
    const int forced = forced_weapon();
    bool gun = false;
    for (const Weapon weapon : {Weapon::shotgun, Weapon::minigun, Weapon::uzi, Weapon::handgun})
        gun = gun || (available(weapon) && (forced < 0 || static_cast<int>(weapon) == forced));
    if (!gun) return false;
    int best_steps = 0, best_direction = 0;
    for (const int direction : {-1, 1}) {
        Unit copy = units_[active_];
        for (int step = 1; step <= 900; ++step) {  // about 300 cells of ground
            if (!walk_step(copy, direction)) break;
            // Drops are fine as long as landing would not hurt (the fall damage of update_units starts at 206 px/s).
            const double harmless = 200.0 * 200.0 / (2.0 * gravity_for(config_.rules_version));
            double fall = 0;
            while (fall <= harmless && body_clear({copy.position.x, copy.position.y + 1.0})) copy.position.y += 1.0, fall += 1.0;
            if (fall > harmless || copy.position.y >= water_level_ - 8.0 || outside(copy.position)) break;
            if (step % 12) continue;
            bool sight = false;
            const auto per_team = static_cast<std::size_t>(config_.units_per_team);
            const auto& members = config_.scenario ? config_.scenario->teams[active_ / per_team].units
                                                   : std::vector<ScenarioUnit>{};
            const int radius = active_ % per_team < members.size() ? members[active_ % per_team].radius : 0;
            for (const auto& u : units_) {
                if (!u.health || friendly(u.team, active_team_)) continue;
                if (radius && std::fabs(u.position.x - copy.position.x) + std::fabs(u.position.y - copy.position.y) > radius) continue;
                sight = sight || clear_shot(copy, u);
            }
            if (sight && (!best_steps || step < best_steps)) { best_steps = step; best_direction = direction; }
            if (sight) break;
        }
    }
    if (!best_steps) return false;
    ++ai_walks_;
    ai_walk_dir_ = best_direction;
    ai_walk_ = best_steps;
    return true;
}

// Rules 56: a mission's Uzi or Minigun gunner without a line fires at the enemy all the same, from where it stands,
// and the bullets eat into the ground between them. Seen in the reference on mission 8.
bool Match::ai_fire_through() {
    const int forced = forced_weapon();
    if (forced != static_cast<int>(Weapon::uzi) && forced != static_cast<int>(Weapon::minigun)) return false;
    if (!available(static_cast<Weapon>(forced))) return false;
    const Unit* target = nullptr;
    double nearest = std::numeric_limits<double>::infinity();
    for (const auto& u : units_) {
        if (!u.health || friendly(u.team, active_team_) || !within_radius(u.position)) continue;
        const double range = distance(units_[active_].position, u.position);
        if (range < nearest) nearest = range, target = &u;
    }
    if (!target) return false;
    ai_shoot(*target, static_cast<Weapon>(forced));
    return true;
}

void Match::ai_shoot(const Unit& target, Weapon gun) {
    auto& me = units_[active_];
    me.facing = target.position.x < me.position.x ? -1 : 1;
    me.angle = std::atan2(me.position.y - target.position.y, std::fabs(target.position.x - me.position.x)) * 180.0 / pi;
    if (config_.scenario) {
        const int slack = 100 - config_.scenario->teams[static_cast<std::size_t>(active_team_)].skill;
        if (slack > 0) me.angle += (static_cast<int>(random() % static_cast<unsigned>(2 * slack + 1)) - slack) / 10.0;
    }
    weapon_ = gun;
    use_arsenal(Input{});
}

bool Match::ai_direct_attack() {
    auto& me = units_[active_];
    double best = ai_best_hits_ ? ai_best_score_ : 0.0;
    const Unit* target = nullptr;
    Weapon chosen = Weapon::skip;
    const int forced = extended() ? forced_weapon() : -1;
    const auto first_available = [&](std::initializer_list<Weapon> list) {
        for (const auto weapon : list)
            if (available(weapon) && (forced < 0 || static_cast<int>(weapon) == forced)) return weapon;
        return Weapon::skip;
    };
    for (const auto& u : units_) {
        if (!u.health || friendly(u.team, active_team_)) continue;
        const double dx = u.position.x - me.position.x, dy = u.position.y - me.position.y;
        if (std::fabs(dx) < 22.0 && std::fabs(dy) < 8.0 && best < 16.0) {
            const Weapon blow = first_available({Weapon::bat, Weapon::firepunch, Weapon::dragonball, Weapon::axe, Weapon::prod});
            if (blow != Weapon::skip) { best = 16.0; target = &u; chosen = blow; }
        }
        const double range = std::hypot(dx, dy);
        const double score = 14.0 - range / 60.0;
        if (extended()) {  // rules 56: guns carry across the map; the radius says who is worth it
            if (!within_radius(u.position) || !clear_shot(me, u)) continue;
            const double value = std::max(1.0, 14.0 - range / 60.0);
            if (value <= best) continue;
            const Weapon gun = first_available({Weapon::shotgun, Weapon::minigun, Weapon::uzi, Weapon::handgun});
            if (gun != Weapon::skip) { best = value; target = &u; chosen = gun; }
            continue;
        }
        if (range > 450.0 || score <= best) continue;
        bool sight = true;
        for (double s = unit_radius + 1.0; sight && s < range - unit_radius; s += 2.0) {
            const Vec2 p{me.position.x + dx * s / range, me.position.y + dy * s / range};
            sight = !terrain_.solid(p);
            for (const auto& other : units_)
                sight = sight && !(&other != &me && other.health && friendly(other.team, active_team_) &&
                                   distance(p, other.position) < unit_radius);
        }
        if (!sight) continue;
        const Weapon gun = first_available({Weapon::shotgun, Weapon::minigun, Weapon::uzi, Weapon::handgun});
        if (gun != Weapon::skip) { best = score; target = &u; chosen = gun; }
    }
    if (!target) return false;
    ai_shoot(*target, chosen);
    return true;
}

void Match::reset_ai_search() {
    ai_cursor_ = 0;
    ai_best_score_ = -std::numeric_limits<double>::infinity();
    ai_best_hits_ = false;
    ai_best_weapon_ = 0;
    ai_best_facing_ = units_[active_].facing;
    ai_best_angle_ = 50;
    ai_best_power_ = 0.5;
}

// Rules 5. The same exhaustive search as before, for shell, mortar and burst,
// but evaluated in slices of 48 trajectories per tick instead of one tick. When
// nothing in reach would be hit the unit walks toward the nearest enemy (up to
// three legs) and searches again.
void Match::update_ai_sliced() {
    if (turn_age_ < 45) return;
    if (ai_walk_ > 0) {
        walk_active(ai_walk_dir_);
        if (--ai_walk_ == 0) reset_ai_search();
        return;
    }
    // Rules 18: the AI also considers the arrow, the heavy launcher shell and the fire bottle.
    // Rules 55 adds the grenade and cluster bomb, whose bounces are followed to the end of the fuse.
    constexpr Weapon candidates[] = {Weapon::shell, Weapon::mortar, Weapon::burst, Weapon::longbow,
                                     Weapon::sheeplauncher, Weapon::molotov, Weapon::charge, Weapon::cluster};
    constexpr int per_weapon = 2 * 16 * 9;
    const int total = (schemed() ? 8 : config_.rules_version >= 18 ? 6 : 3) * per_weapon;
    constexpr int slice = 48;
    if (ai_cursor_ == 0 && ai_best_score_ == 0) reset_ai_search();
    const auto& unit = units_[active_];
    for (int n = 0; n < slice && ai_cursor_ < total; ++n) {
        const int index = ai_cursor_++;
        const int w = index / per_weapon, r = index % per_weapon;
        const int facing = r / 144 ? 1 : -1;
        // Rules 55: also level and downward shots, for enemies below.
        const int angle = schemed() ? std::min(85, -40 + 9 * ((r % 144) / 9)) : 10 + 5 * ((r % 144) / 9);
        const double power = (r % 9 + 2) / 10.0;
        const Weapon weapon = candidates[w];
        if (!available(weapon)) continue;
        if (extended() && forced_weapon() >= 0 && static_cast<int>(weapon) != forced_weapon()) continue;
        // Rules 55: measured over whole matches, these three almost never landed where the search expected.
        if (schemed() && !(extended() && forced_weapon() >= 0) && (weapon == Weapon::longbow || weapon == Weapon::burst || weapon == Weapon::molotov)) continue;
        const auto spec = weapon_spec(weapon);
        const Vec2 impact = weapon == Weapon::charge || weapon == Weapon::cluster
                                ? predicted_rest(unit, angle, facing, power, weapon)
                                : predicted_impact(unit, angle, facing, power, weapon);
        double score = 0, nearest = std::numeric_limits<double>::infinity();
        bool hits = false;
        for (const auto& u : units_) {
            if (!u.health) continue;
            const double d = distance(impact, u.position);
            // Rules 56: score with the radius the blast will really have, overrides included.
            const double reach = std::max(0.0, (extended() ? shot_radius(weapon, config_.rules_version)
                                                           : radius_for(config_.rules_version, spec.radius)) + unit_radius - d);
            if (!friendly(u.team, active_team_) && extended() && !within_radius(u.position)) {
                score -= 5.0 * reach * spec.damage / 120.0;  // rules 56: out of its radius counts against
            } else if (!friendly(u.team, active_team_)) {
                nearest = std::min(nearest, d);
                score += reach * spec.damage / 120.0;
                hits |= reach > 0;
            } else {
                score -= 1.6 * reach * spec.damage / 120.0;
            }
        }
        score -= nearest * 0.10;
        if (score > ai_best_score_) {
            ai_best_score_ = score;
            ai_best_hits_ = hits;
            ai_best_weapon_ = w;
            ai_best_facing_ = facing;
            ai_best_angle_ = angle;
            ai_best_power_ = power;
        }
    }
    if (ai_cursor_ < total) return;
    if (schemed() && ai_direct_attack()) return;
    if (extended() && ai_fire_through()) return;
    if (extended() && ai_walk_to_shot()) return;
    if (!ai_best_hits_ && ai_walks_ < 3 && turn_age_ < 700) {
        double best = std::numeric_limits<double>::infinity();
        for (const auto& u : units_) {
            if (!u.health || friendly(u.team, active_team_)) continue;
            const double d = std::abs(u.position.x - unit.position.x);
            if (d < best) {
                best = d;
                ai_walk_dir_ = u.position.x < unit.position.x ? -1 : 1;
            }
        }
        ++ai_walks_;
        ai_walk_ = 80;
        return;
    }
    // Rules 54: on drawn maps an enemy can be out of every arc's reach. The CPU then calls an air strike (at most
    // twice a team) on one that has open sky above and no friend close by.
    if (!ai_best_hits_ && config_.rules_version >= 54 && config_.arena == Arena::custom && !config_.weapon_lock &&
        ai_strikes_[static_cast<std::size_t>(active_team_)] < 2 && available(Weapon::airstrike)) {
        for (const auto& u : units_) {
            if (!u.health || friendly(u.team, active_team_)) continue;
            bool clear = true;
            for (double y = u.position.y - unit_radius - 1.0; clear && y >= 0.0; y -= 1.0)
                clear = !terrain_.solid({u.position.x, y});
            for (const auto& other : units_)
                clear = clear && !(other.health && this->friendly(other.team, active_team_) &&
                                   std::fabs(other.position.x - u.position.x) < 60.0);
            if (!clear) continue;
            ++ai_strikes_[static_cast<std::size_t>(active_team_)];
            weapon_ = Weapon::airstrike;
            call_airstrike(static_cast<int>(u.position.x));
            return;
        }
    }
    auto& me = units_[active_];
    if (extended() && forced_weapon() == static_cast<int>(Weapon::airstrike) && available(Weapon::airstrike)) {
        for (const auto& u : units_) {
            if (!u.health || friendly(u.team, active_team_) || !within_radius(u.position)) continue;
            weapon_ = Weapon::airstrike;
            call_airstrike(static_cast<int>(u.position.x));
            return;
        }
    }
    if (!available(candidates[ai_best_weapon_]) ||
        (extended() && forced_weapon() >= 0 && static_cast<int>(candidates[ai_best_weapon_]) != forced_weapon())) {  // nothing the CPU knows how to aim is left
        weapon_ = Weapon::skip;
        phase_ = Phase::settling;
        settle_ticks_ = 1;
        return;
    }
    me.angle = ai_best_angle_;
    me.facing = ai_best_facing_;
    weapon_ = candidates[ai_best_weapon_];
    double power = ai_best_power_;
    if (config_.scenario) {  // a mission's teams aim no better than their skill
        const int slack = 100 - config_.scenario->teams[static_cast<std::size_t>(active_team_)].skill;
        if (slack > 0) {
            const auto span = static_cast<unsigned>(2 * slack + 1);
            me.angle += (static_cast<int>(random() % span) - slack) / 8.0;
            power *= 1.0 + (static_cast<int>(random() % span) - slack) / 500.0;
        }
    }
    fire(power);
}

void Match::update_ai() {
    if (config_.rules_version >= 5) { update_ai_sliced(); return; }
    if (turn_age_ < 45) return;
    auto& unit = units_[active_];
    double best = -std::numeric_limits<double>::infinity();
    double best_angle = 50, best_power = 0.5;
    int best_facing = unit.facing;
    for (int facing : {-1, 1}) {
        for (int angle = 10; angle <= 85; angle += 5) {
            for (int p = 2; p <= 10; ++p) {
                const double power = p / 10.0;
                const Vec2 impact = predicted_impact(unit, angle, facing, power);
                double score = 0;
                double nearest = std::numeric_limits<double>::infinity();
                for (const auto& u : units_) {
                    if (!u.health) continue;
                    const double d = distance(impact, u.position);
                    if (u.team != active_team_) {
                        nearest = std::min(nearest, d);
                        score += std::max(0.0, shot_radius(weapon_, config_.rules_version) + unit_radius - d);
                    } else {
                        score -= 1.6 * std::max(0.0, shot_radius(weapon_, config_.rules_version) + unit_radius - d);
                    }
                }
                score -= nearest * 0.10;
                if (score > best) {
                    best = score;
                    best_angle = angle;
                    best_power = power;
                    best_facing = facing;
                }
            }
        }
    }
    unit.angle = best_angle;
    unit.facing = best_facing;
    fire(best_power);
}

void Match::walk_active(int direction) {
    if (stationary(config_, active_)) return;
    auto& u = units_[active_];
    switched_allowed_ = false;
    u.facing = direction < 0 ? -1 : 1;
    walk_step(u, u.facing);
}

// Rules 39: the reference worm walks 1.1 to 2.3 % of the map per second (measured two ways, see CALIBRATION.md),
// against 7.2 % before.
bool Match::walk_step(Unit& u, int direction) const {
    const double dx = direction * (fast_walk_ ? 2.3 : 1.15) * (config_.rules_version >= 39 ? 0.3 : 1.0);
    for (int lift = 0; lift <= (u.grounded ? 4 : 0); ++lift) {
        Vec2 p{u.position.x + dx, u.position.y - lift};
        if (body_clear(p)) {
            u.position = p;
            return true;
        }
    }
    return false;
}

void Match::step(const Input& input) {
    events_.clear();
    if (phase_ == Phase::finished) return;
    ++tick_;
    if (round_left_ > 0) --round_left_;
    for (auto& blast : blasts_) --blast.ticks;
    blasts_.erase(std::remove_if(blasts_.begin(), blasts_.end(),
        [](const Blast& blast) { return blast.ticks <= 0; }), blasts_.end());
    // Rules 57: the fire key lets go of the rope (and does not shoot another one on the same press).
    const bool detaching = config_.rules_version >= 57 && !units_.empty() && units_[active_].rope_hooked && input.release;
    update_rope(input);
    bool let_go = detaching;
    if (extended()) {
        const bool mine = phase_ == Phase::aiming && !is_ai_turn();
        hang_move_ = mine ? std::clamp(input.move, -1, 1) : 0;
        hang_aim_ = mine ? std::clamp(input.aim, -1, 1) : 0;
        if (mine && (chute_ || bungee_) && input.release) {  // fire lets go; the worm keeps its speed
            chute_ = bungee_ = false;
            let_go = true;
        }
    }
    if (phase_ == Phase::aiming && !dig_left_) {
        // Fire switches a fuelled pack off and on again without spending another.
        if (input.release && weapon_ == Weapon::jetpack && jet_fuel_ > 0 && !is_ai_turn()) jet_ = !jet_;
        if (jet_) fly_jet(input);
    }
    update_units();
    if (roped_) {  // landed: the rope is over, and the next one is another from the stock
        const Unit& u = units_[active_];
        if (!u.health || (u.grounded && !u.rope_hooked && !u.rope_extending)) {
            roped_ = false;
            if (schemed() && !available(weapon_)) hold_available_weapon(Weapon::shell);
        }
    }
    if (config_.rules_version >= 31) update_barrels();
    if (config_.rules_version >= 32) update_map_mines();
    update_crates();
    if (training()) {
        update_training();
        if (phase_ == Phase::finished) return;
    }

    if (retreat_left_ > 0 && units_[active_].health < retreat_health_) retreat_left_ = 0;
    if (retreat_left_ > 0 && phase_ != Phase::aiming) {
        --retreat_left_;
        const bool steering = weapon_ == Weapon::supersheep || weapon_def(weapon_).kind == Behaviour::steered;
        if (units_[active_].health && !steering) {
            if (input.move) walk_active(input.move);
            jump_keys(input);
        }
    }

    if (phase_ == Phase::projectile) {
        if (config_.rules_version >= 8 && input.has_target && weapon_steered(weapon_)) {
            guide_valid_ = true;
            guide_x_ = input.target_x;
            guide_y_ = input.target_y;
        }
        if (config_.rules_version >= 49 && input.release && weapon_ == Weapon::sheep) {   // reference: a second fire press blows the sheep up at once
            for (auto it = projectiles_.begin(); it != projectiles_.end(); ++it)
                if (it->weapon == Weapon::sheep) { const Shot shot = *it; projectiles_.erase(it); detonate(shot.position, shot.weapon); break; }
        }
        if (config_.rules_version >= 50 && input.release) {
            // Rules 52, reference routine 0x50b020: a fire press while the super sheep flies drops it, with a third of
            // its speed, walking in the heading's half (+1 for headings under 180 degrees, as the reference compares 0x8000).
            Shot* flying = nullptr;
            if (config_.rules_version >= 52)
                for (auto& shot : projectiles_)
                    if (shot.weapon == Weapon::supersheep && shot.airborne) { flying = &shot; break; }
            if (flying) {
                double h = std::fmod(flying->heading, 2 * pi);
                if (h < 0.0) h += 2 * pi;
                const double dir = h < pi ? 1.0 : -1.0;
                flying->airborne = false;
                flying->velocity = {dir * std::max(std::abs(flying->velocity.x / 3.0), 1.0), flying->velocity.y / 3.0};
                flying->walk_dir = static_cast<int>(dir);
            } else {
                // The first press sends the walking super sheep straight up (rules 50).
                for (auto& shot : projectiles_)
                    if (shot.weapon == Weapon::supersheep && !shot.airborne) { shot.airborne = true; shot.heading = 0.0; shot.velocity = {0.0, -200.0}; break; }
            }
        }
        steer_ = input.move;
        if (cows_left_ > 0) release_herd();
        update_projectiles();
        return;
    }
    if (phase_ == Phase::settling) {
        if (volley_left_ > 0) { update_volley(); return; }  // rules 44: the turn waits for the last shot
        if (--settle_ticks_ <= 0) {
            if (retreat_left_ > 0) settle_ticks_ = 1;
            else end_turn();
        }
        return;
    }
    if (!units_[active_].health || (config_.mode != MatchMode::practice && --remaining_ <= 0)) {
        end_turn();
        return;
    }
    ++turn_age_;
    // Rules 55: as in the reference, a unit hurt on its own turn loses the rest of it.
    if (schemed() && config_.mode == MatchMode::skirmish && !training()) {
        const int health = units_[active_].health;
        if (turn_unit_ != active_) {
            turn_unit_ = active_;
            turn_health_ = health;
        } else if (health < turn_health_) {
            chute_ = bungee_ = false;
            jet_ = false;
            dig_left_ = 0;
            charge_ = 0;
            retreat_left_ = 0;
            phase_ = Phase::settling;
            settle_ticks_ = settle_duration;
            return;
        }
        turn_health_ = health;
    }
    if (dig_left_ > 0) {
        dig(input);
        return;
    }
    if (shots_fired_ > 0 && volley_left_ > 0) update_volley();
    if (is_ai_turn()) {
        if (shots_fired_ == 0) update_ai();
        else if (volley_left_ == 0 && --second_wait_ <= 0) use_arsenal(Input{});  // the same aim again
        return;
    }
    if (config_.rules_version >= 7 && input.fuse_seconds >= 1 && input.fuse_seconds <= 5)
        fuse_setting_ = input.fuse_seconds;
    if (input.switch_unit && switched_allowed_) {
        auto next = active_;
        const auto first = static_cast<std::size_t>(active_team_ * config_.units_per_team);
        const auto last = first + config_.units_per_team;
        do { next = next + 1 == last ? first : next + 1; } while (!units_[next].health);
        active_ = next;
    }
    auto& u = units_[active_];
    // Rules 56: with the girder in hand left and right turn it instead of walking.
    const bool turning_girder = extended() && (weapon_ == Weapon::girder || weapon_ == Weapon::girderpack) &&
                                available(weapon_) && u.grounded;
    if (turning_girder) {
        const int key = std::clamp(input.move, -1, 1);
        if (key && key != girder_held_) girder_index_ = (girder_index_ + key + 16) % 16;
        girder_held_ = key;
    } else if (input.move && (!jet_ || u.grounded) && !chute_ && !bungee_) {
        const Vec2 before = u.position;
        const bool stood = u.grounded;
        walk_active(input.move);
        if (extended() && stood && weapon_ == Weapon::bungee && available(weapon_)) catch_on_bungee(before);
    }
    jump_keys(input);
    // Rules 55: from nearly straight down to nearly straight up, as in the reference. While flying, up is thrust.
    if (!jet_) u.angle = std::clamp(u.angle + input.aim * 1.2, schemed() ? -88.0 : 5.0, schemed() ? 88.0 : 85.0);
    if (input.change_weapon && !config_.weapon_lock && !shots_fired_) {
        const int count = selectable_weapons(config_.rules_version);
        int slot = weapon_slot(weapon_);
        for (int n = 0; n < count; ++n) {
            slot = (slot + 1) % count;
            if (available(selectable_weapon(config_.rules_version, slot))) break;
        }
        weapon_ = selectable_weapon(config_.rules_version, slot);
    }
    if (input.charging) charge_ = std::min(1.0, charge_ + charge_step_for(config_.rules_version));
    if (input.release && !let_go && !chute_ && !bungee_ && !(shots_fired_ && volley_left_) && available(weapon_) &&
        !(schemed() && weapon_ == Weapon::jetpack && jet_fuel_ > 0)) {
        const auto kind = weapon_def(weapon_).kind;
        if (extended() && use_extended(input)) {
        } else if (config_.rules_version >= 18 && kind != Behaviour::ballistic && kind != Behaviour::fused &&
            kind != Behaviour::steered) {
            use_arsenal(input);
        } else if (weapon_ == Weapon::airstrike) {
            if (input.has_target && config_.arena != Arena::cavern)
                call_airstrike(std::clamp(input.target_x, 0, world_width - 1));
        } else {
            fire(std::max(0.17, charge_));
        }
    }
}

// Rules 6: five fragments enter from above the world, 26 px apart, the outer
// ones slightly later (slower), so the blasts walk across the target.
// Rules 28: the reference air strike drops four bombs 32 px apart, each crater call r24, instead of five r40.
void Match::call_airstrike(int x) {
    if (config_.rules_version >= 28) {
        for (int k = 0; k < 4; ++k)
            projectiles_.push_back({{x + (k - 1.5) * 16.0, -10.0 - 14.0 * std::abs(k - 1.5)},
                                    {0.0, 150.0}, Weapon::airstrike, 0});
    } else {
        for (int k = 0; k < 5; ++k)
            projectiles_.push_back({{static_cast<double>(x + (k - 2) * 26), -10.0 - 14.0 * std::abs(k - 2)},
                                    {0.0, 150.0}, Weapon::fragment, 0});
    }
    charge_ = 0;
    phase_ = Phase::projectile;
    emit(EventKind::launch, {static_cast<double>(x), 0.0}, Weapon::airstrike, 0, active_team_);
    consume(Weapon::airstrike);
    begin_retreat();
}

std::uint64_t Match::state_hash() const {
    std::uint64_t hash = 14695981039346656037ull;
    hash_word(hash, config_.seed);
    hash_word(hash, config_.teams);
    hash_word(hash, config_.units_per_team);
    hash_word(hash, config_.ai_first_team);
    hash_word(hash, config_.ai_opponents);
    hash_word(hash, terrain_.revision());
    for (auto cell : terrain_.cells()) {
        hash ^= cell;
        hash *= 1099511628211ull;
    }
    for (const auto& u : units_) {
        hash_double(hash, u.position.x);
        hash_double(hash, u.position.y);
        hash_double(hash, u.vertical_velocity);
        if (config_.rules_version >= 41) hash_double(hash, u.horizontal_velocity);
        hash_double(hash, u.angle);
        hash_word(hash, u.team);
        hash_word(hash, u.health);
        hash_word(hash, u.facing);
        hash_word(hash, u.grounded);
        if (config_.rules_version >= 51) {
            hash_word(hash, (u.rope_extending ? 1u : 0u) | (u.rope_hooked ? 2u : 0u));
            hash_double(hash, u.rope_dir.x);
            hash_double(hash, u.rope_dir.y);
            hash_double(hash, u.rope_tip.x);
            hash_double(hash, u.rope_tip.y);
            hash_double(hash, u.rope_anchor.x);
            hash_double(hash, u.rope_anchor.y);
            hash_double(hash, u.rope_length);
            hash_double(hash, u.rope_angle);
            hash_double(hash, u.rope_omega);
        }
    }
    if (config_.rules_version >= 57) {
        hash_word(hash, roped_);
        for (const int value : {crouch_left_, shots_fired_, second_wait_}) hash_word(hash, static_cast<std::uint64_t>(value));
    }
    for (auto n : next_unit_) hash_word(hash, n);
    for (int value : {tick_, remaining_, settle_ticks_, turn_age_, active_team_, winner_,
                      static_cast<int>(phase_), static_cast<int>(weapon_)})
        hash_word(hash, value);
    hash_word(hash, active_);
    hash_word(hash, switched_allowed_);
    hash_double(hash, charge_);
    hash_double(hash, wind_);
    // Preserve the original rules-1 digest for archived recordings. Rule 2
    // includes the version and all simultaneous shots and blasts.
    if (config_.rules_version >= 2) hash_word(hash, config_.rules_version);
    if (config_.rules_version >= 3) {
        hash_word(hash, static_cast<int>(config_.arena));
        hash_word(hash, static_cast<int>(config_.mode));
        hash_word(hash, config_.turn_limit);
        hash_word(hash, turns_taken_);
    }
    if (config_.rules_version >= 44) { hash_word(hash, volley_left_); hash_word(hash, volley_wait_); }
    if (config_.rules_version >= 7) hash_word(hash, fuse_setting_);
    if (config_.rules_version >= 8) {
        hash_word(hash, guide_valid_);
        hash_double(hash, guide_x_);
        hash_double(hash, guide_y_);
    }
    if (config_.rules_version >= 5) {
        hash_word(hash, ai_cursor_);
        hash_word(hash, ai_walk_);
        hash_word(hash, ai_walk_dir_ + 1);
        hash_word(hash, ai_walks_);
        hash_word(hash, ai_best_weapon_);
        hash_word(hash, ai_best_facing_ + 1);
        hash_word(hash, ai_best_angle_);
        hash_word(hash, ai_best_hits_);
        hash_double(hash, ai_best_score_);
        hash_double(hash, ai_best_power_);
    }
    if (config_.rules_version >= 32) {
        hash_word(hash, map_mines_.size());
        for (const auto& m : map_mines_) { hash_double(hash, m.position.x); hash_double(hash, m.position.y); hash_word(hash, static_cast<std::uint64_t>(m.fuse + 1)); }
    }
    if (config_.rules_version >= 31) {
        hash_word(hash, barrels_.size());
        for (const auto& b : barrels_) { hash_double(hash, b.position.x); hash_double(hash, b.position.y); }
    }
    if (config_.rules_version >= 18) {
        hash_word(hash, rng_);
        hash_word(hash, (low_gravity_ ? 1u : 0u) | (fast_walk_ ? 2u : 0u) | (laser_ ? 4u : 0u) |
                        (invisible_ ? 8u : 0u) | (slow_fall_ ? 16u : 0u));
    }
    if (config_.rules_version >= 55) {
        for (int team = 0; team < config_.teams; ++team) {
            const auto t = static_cast<std::size_t>(team);
            for (int i = 0; i < weapon_slots(config_.rules_version); ++i) hash_word(hash, stock_[t][static_cast<std::size_t>(i)]);
            hash_word(hash, static_cast<std::uint64_t>(team_turns_[t]));
            hash_word(hash, static_cast<int>(kept_weapon_[t]));
        }
        hash_word(hash, static_cast<std::uint64_t>(retreat_left_));
        if (extended()) {
            hash_word(hash, static_cast<std::uint64_t>(girder_index_ * 4 + girder_held_ + 1));
            hash_word(hash, (chute_ ? 1u : 0u) | (bungee_ ? 2u : 0u));
            if (bungee_) { hash_double(hash, bungee_anchor_.x); hash_double(hash, bungee_anchor_.y); hash_double(hash, bungee_rest_); }
            for (const auto& crate : crates_) { hash_double(hash, crate.fall); hash_word(hash, crate.settled); }
            for (const auto& barrel : barrels_) hash_double(hash, barrel.fall);
            for (const auto& mine : map_mines_) hash_double(hash, mine.fall);
            hash_word(hash, static_cast<std::uint64_t>(cows_left_ * 64 + cow_wait_));
            hash_word(hash, static_cast<std::uint64_t>(girders_laid_ * 2 + (double_damage_ ? 1 : 0)));
            for (std::size_t i = 0; i < units_.size(); ++i) if (units_[i].frozen) hash_word(hash, i + 1);
            for (const auto& shot : projectiles_) hash_word(hash, static_cast<std::uint64_t>(shot.part * 4096 + shot.bounces));
        }
        if (jet_fuel_ || dig_left_) {
            hash_word(hash, jet_);
            hash_word(hash, static_cast<std::uint64_t>(jet_fuel_));
            hash_word(hash, static_cast<std::uint64_t>(dig_left_));
        }
        hash_word(hash, static_cast<std::uint64_t>(round_left_ + 1));
        hash_word(hash, sudden_);
        hash_double(hash, water_level_);
        hash_word(hash, crate_state_);
        hash_word(hash, crates_.size());
        for (const auto& crate : crates_) {
            hash_double(hash, crate.position.x);
            hash_double(hash, crate.position.y);
            hash_word(hash, static_cast<int>(crate.kind));
            hash_word(hash, static_cast<int>(crate.content));
        }
        if (config_.scenario) {
            hash_word(hash, static_cast<std::uint64_t>(vital_crate_taken_ + 1));
            hash_word(hash, vital_crate_lost_);
            if (training()) {
                hash_word(hash, static_cast<std::uint64_t>(step_));
                hash_word(hash, static_cast<std::uint64_t>(taken_));
                for (const auto& target : targets_)
                    hash_word(hash, static_cast<std::uint64_t>(static_cast<std::int64_t>(target.position.y * 256)));
                hash_word(hash, targets_.size());
            }
        }
    }
    hash_word(hash, projectiles_.size());
    for (const auto& shot : projectiles_) {
        hash_double(hash, shot.position.x);
        hash_double(hash, shot.position.y);
        hash_double(hash, shot.velocity.x);
        hash_double(hash, shot.velocity.y);
        hash_word(hash, shot.age);
        if (config_.rules_version >= 7) hash_word(hash, shot.fuse);
        hash_word(hash, static_cast<int>(shot.weapon));
        if (config_.rules_version >= 50) { hash_word(hash, shot.airborne ? 1 : 0); hash_double(hash, shot.heading); }
        if (config_.rules_version >= 52) hash_word(hash, static_cast<std::uint64_t>(shot.walk_dir + 1));
    }
    hash_word(hash, blasts_.size());
    for (const auto& blast : blasts_) {
        hash_double(hash, blast.position.x);
        hash_double(hash, blast.position.y);
        hash_double(hash, blast.radius);
        hash_word(hash, blast.ticks);
    }
    return hash;
}

#include "arsenal.inc"

} // namespace artillery
