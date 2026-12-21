// SPDX-License-Identifier: MPL-2.0
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace artillery {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double gravity = 190.0;
constexpr double unit_radius = 9.0;
constexpr int turn_duration = 20 * 60;
constexpr int settle_duration = 120;

std::uint32_t random_word(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

double distance(Vec2 a, Vec2 b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

double shot_radius(Weapon weapon) {
    return weapon == Weapon::shell ? 53.0 : 72.0;
}

Shot launch(const Unit& u, double power, Weapon weapon) {
    const double angle = u.angle * pi / 180.0;
    const Vec2 direction{u.facing * std::cos(angle), -std::sin(angle)};
    const double speed = (weapon == Weapon::shell ? 440.0 : 325.0) * power + 60.0;
    return {{u.position.x + direction.x * 14.0, u.position.y + direction.y * 14.0},
            {direction.x * speed, direction.y * speed}, weapon, 0};
}

void advance(Shot& s, double wind) {
    s.velocity.x += wind * tick_seconds;
    s.velocity.y += gravity * tick_seconds;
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

Terrain::Terrain(std::uint32_t seed)
    : cells_(world_width * world_height, 0) {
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
        const int top = static_cast<int>(left + (right - left) * t);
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

void Terrain::carve(Vec2 center, double radius) {
    const int x0 = std::max(0, static_cast<int>(std::floor(center.x - radius)));
    const int x1 = std::min(world_width - 1, static_cast<int>(std::ceil(center.x + radius)));
    const int y0 = std::max(0, static_cast<int>(std::floor(center.y - radius)));
    const int y1 = std::min(world_height - 1, static_cast<int>(std::ceil(center.y + radius)));
    bool changed = false;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const double dx = x - center.x, dy = y - center.y;
            auto& cell = cells_[y * world_width + x];
            if (cell && dx * dx + dy * dy <= radius * radius) {
                cell = 0;
                changed = true;
            }
        }
    }
    if (changed) ++revision_;
}

Match::Match(Config config) : config_(config), terrain_(config.seed) {
    if (config.teams < 2 || config.teams > 6 || config.units_per_team < 1 ||
        config.units_per_team > 4)
        throw std::invalid_argument("match requires 2–6 teams, 1–4 units per team");
    next_unit_.resize(config.teams);
    for (int team = 0; team < config.teams; ++team) {
        next_unit_[team] = units_.size();
        for (int n = 0; n < config.units_per_team; ++n) {
            const int order = n * config.teams + team;
            const int count = config.teams * config.units_per_team;
            const double x = 65 + (world_width - 130.0) * order / std::max(1, count - 1);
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
    start_turn(0);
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
    weapon_ = Weapon::shell;
    charge_ = 0;
    remaining_ = turn_duration;
    turn_age_ = 0;
    switched_allowed_ = true;
    std::uint32_t state = config_.seed ^ (static_cast<std::uint32_t>(tick_) * 31u);
    wind_ = static_cast<int>(random_word(state) % 25u) - 12;
}

void Match::end_turn() {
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
    if (surviving_teams <= 1) {
        winner_ = last_team;
        phase_ = Phase::finished;
        return;
    }
    int team = active_team_;
    do {
        team = (team + 1) % config_.teams;
    } while (std::none_of(units_.begin(), units_.end(),
               [team](const Unit& u) { return u.team == team && u.health > 0; }));
    start_turn(team);
}

bool Match::body_clear(Vec2 p) const {
    if (p.x < unit_radius || p.x >= world_width - unit_radius) return false;
    return !terrain_.solid({p.x, p.y}) &&
           !terrain_.solid({p.x - unit_radius + 1, p.y}) &&
           !terrain_.solid({p.x + unit_radius - 1, p.y}) &&
           !terrain_.solid({p.x, p.y - unit_radius + 1}) &&
           !terrain_.solid({p.x, p.y + unit_radius - 1});
}

void Match::update_units() {
    for (auto& unit : units_) {
        if (!unit.health) continue;
        unit.vertical_velocity += gravity * tick_seconds;
        const double dy = unit.vertical_velocity * tick_seconds;
        const int substeps = std::max(1, static_cast<int>(std::ceil(std::abs(dy))));
        unit.grounded = false;
        for (int i = 0; i < substeps; ++i) {
            Vec2 proposed{unit.position.x, unit.position.y + dy / substeps};
            if (!body_clear(proposed)) {
                unit.grounded = dy >= 0.0;
                unit.vertical_velocity = 0;
                break;
            }
            unit.position = proposed;
        }
        if (unit.position.y >= world_height - 6) unit.health = 0;
    }
}

void Match::fire(double power) {
    projectile_ = launch(units_[active_], std::clamp(power, 0.17, 1.0), weapon_);
    charge_ = 0;
    phase_ = Phase::projectile;
}

void Match::detonate(Vec2 position, Weapon weapon) {
    const double radius = shot_radius(weapon);
    terrain_.carve(position, radius);
    for (auto& unit : units_) {
        if (!unit.health) continue;
        const double d = distance(position, unit.position);
        if (d < radius + unit_radius) {
            const int damage = static_cast<int>(120 * (1.0 - d / (radius + unit_radius)));
            unit.health = std::max(0, unit.health - damage);
            if (unit.health) unit.vertical_velocity = -70 * (1.0 - d / (radius + unit_radius));
        }
    }
    blast_ = Blast{position, radius, 18};
    projectile_.reset();
    phase_ = Phase::settling;
    settle_ticks_ = settle_duration;
}

void Match::update_projectile() {
    const Vec2 old = projectile_->position;
    advance(*projectile_, wind_);
    const Shot shot = *projectile_;
    const int steps = std::max(1, static_cast<int>(std::ceil(distance(old, shot.position))));
    for (int i = 1; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps;
        const Vec2 p{old.x + (shot.position.x - old.x) * t,
                     old.y + (shot.position.y - old.y) * t};
        bool hit_unit = false;
        for (std::size_t u = 0; u < units_.size(); ++u) {
            if (!units_[u].health || (u == active_ && shot.age < 12)) continue;
            if (distance(p, units_[u].position) < unit_radius) {
                hit_unit = true;
                break;
            }
        }
        if (terrain_.solid(p) || hit_unit || outside(p)) {
            detonate(p, shot.weapon);
            return;
        }
    }
    if (shot.age >= 600) detonate(shot.position, shot.weapon);
}

Vec2 Match::predicted_impact(const Unit& unit, double angle, int facing, double power) const {
    Unit copy = unit;
    copy.angle = angle;
    copy.facing = facing;
    Shot s = launch(copy, power, weapon_);
    for (int i = 0; i < 600; ++i) {
        const Vec2 old = s.position;
        advance(s, wind_);
        const int steps = std::max(1, static_cast<int>(std::ceil(distance(old, s.position))));
        for (int j = 1; j <= steps; ++j) {
            const double t = static_cast<double>(j) / steps;
            const Vec2 p{old.x + (s.position.x - old.x) * t,
                         old.y + (s.position.y - old.y) * t};
            if (terrain_.solid(p) || outside(p)) return p;
            for (const auto& target : units_) {
                if (target.health && (&target != &unit || s.age >= 12) &&
                    distance(p, target.position) < unit_radius) return p;
            }
        }
    }
    return s.position;
}

void Match::update_ai() {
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
                        score += std::max(0.0, shot_radius(weapon_) + unit_radius - d);
                    } else {
                        score -= 1.6 * std::max(0.0, shot_radius(weapon_) + unit_radius - d);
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

void Match::step(const Input& input) {
    if (phase_ == Phase::finished) return;
    ++tick_;
    if (blast_ && --blast_->ticks <= 0) blast_.reset();
    update_units();

    if (phase_ == Phase::projectile) {
        update_projectile();
        return;
    }
    if (phase_ == Phase::settling) {
        if (--settle_ticks_ <= 0) end_turn();
        return;
    }
    if (!units_[active_].health || --remaining_ <= 0) {
        end_turn();
        return;
    }
    ++turn_age_;
    if (is_ai_turn()) {
        update_ai();
        return;
    }
    if (input.switch_unit && switched_allowed_) {
        auto next = active_;
        const auto first = static_cast<std::size_t>(active_team_ * config_.units_per_team);
        const auto last = first + config_.units_per_team;
        do { next = next + 1 == last ? first : next + 1; } while (!units_[next].health);
        active_ = next;
    }
    auto& u = units_[active_];
    if (input.move) {
        switched_allowed_ = false;
        u.facing = input.move < 0 ? -1 : 1;
        const double dx = u.facing * 1.15;
        for (int lift = 0; lift <= (u.grounded ? 4 : 0); ++lift) {
            Vec2 p{u.position.x + dx, u.position.y - lift};
            if (body_clear(p)) {
                u.position = p;
                break;
            }
        }
    }
    if (input.jump && u.grounded) {
        u.vertical_velocity = -111;
        u.grounded = false;
        switched_allowed_ = false;
    }
    u.angle = std::clamp(u.angle + input.aim * 1.2, 5.0, 85.0);
    if (input.change_weapon) weapon_ = weapon_ == Weapon::shell ? Weapon::mortar : Weapon::shell;
    if (input.charging) charge_ = std::min(1.0, charge_ + 0.012);
    if (input.release) fire(std::max(0.17, charge_));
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
        hash_double(hash, u.angle);
        hash_word(hash, u.team);
        hash_word(hash, u.health);
        hash_word(hash, u.facing);
        hash_word(hash, u.grounded);
    }
    for (auto n : next_unit_) hash_word(hash, n);
    for (int value : {tick_, remaining_, settle_ticks_, turn_age_, active_team_, winner_,
                      static_cast<int>(phase_), static_cast<int>(weapon_)})
        hash_word(hash, value);
    hash_word(hash, active_);
    hash_word(hash, switched_allowed_);
    hash_double(hash, charge_);
    hash_double(hash, wind_);
    hash_word(hash, projectile_.has_value());
    if (projectile_) {
        hash_double(hash, projectile_->position.x);
        hash_double(hash, projectile_->position.y);
        hash_double(hash, projectile_->velocity.x);
        hash_double(hash, projectile_->velocity.y);
        hash_word(hash, projectile_->age);
        hash_word(hash, static_cast<int>(projectile_->weapon));
    }
    hash_word(hash, blast_.has_value());
    if (blast_) {
        hash_double(hash, blast_->position.x);
        hash_double(hash, blast_->position.y);
        hash_double(hash, blast_->radius);
        hash_word(hash, blast_->ticks);
    }
    return hash;
}

} // namespace artillery
