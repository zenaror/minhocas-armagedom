// SPDX-License-Identifier: MPL-2.0
// Rules 18 arsenal: data table and effects for the weapons after `cluster`. Included by world.cpp inside
// namespace artillery, so it can use the anonymous-namespace helpers there. Every weapon is an own
// implementation of a classic artillery-game idea; numbers are design values to calibrate later.

namespace {
constexpr Weapon none_child = Weapon::shell;
// Table generated from data/arsenal.json (fields: name, note, kind, speed, radius, damage, fuse, count, spread,
// child, walks, flies, impact, split_on_impact).
#include "arsenal_table.inc"
constexpr int arsenal_count = static_cast<int>(sizeof arsenal_table / sizeof arsenal_table[0]);
constexpr int arsenal_first = static_cast<int>(Weapon::banana);
static_assert(arsenal_first + arsenal_count - 1 == static_cast<int>(Weapon::magicbullet), "arsenal table must match the enum");
const WeaponDef cluster_def = {"Cluster bomb", "Bounces, splits into 5 fragments after 2.5 s", Behaviour::fused,
                               250, 40, 65, 150, 5, 0, Weapon::fragment, false, false, false, false};
const WeaponDef base_def = {"", "", Behaviour::ballistic, 0, 0, 0, 0, 0, 0, Weapon::shell, false, false, false, false};
}  // namespace

const WeaponDef& weapon_def(Weapon weapon) {
    const int id = static_cast<int>(weapon);
    if (id >= arsenal_first && id < arsenal_first + arsenal_count) return arsenal_table[id - arsenal_first];
    if (weapon == Weapon::cluster) return cluster_def;
    return base_def;
}

bool weapon_needs_target(Weapon weapon) {
    if (weapon == Weapon::airstrike) return true;
    const auto& def = weapon_def(weapon);
    return def.kind == Behaviour::strike || weapon == Weapon::teleport || weapon == Weapon::girder;
}

bool weapon_steered(Weapon weapon) {
    return weapon == Weapon::missile || weapon_def(weapon).kind == Behaviour::steered;
}

double Match::arsenal_radius(Weapon weapon, const WeaponDef& def) const {
    return config_.rules_version >= 19 ? shot_radius(weapon, config_.rules_version)
                                       : radius_for(config_.rules_version, def.radius);
}

std::uint32_t Match::random() { return random_word(rng_); }

void Terrain::fill_rect(int x0, int y0, int x1, int y1) {
    bool changed = false;
    for (int y = std::max(0, y0); y <= std::min(world_height - 1, y1); ++y) {
        for (int x = std::max(0, x0); x <= std::min(world_width - 1, x1); ++x) {
            auto& cell = cells_[y * world_width + x];
            if (!cell) {
                cell = 1;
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

void Match::scatter(const Shot& carrier, std::vector<Shot>& next, Weapon child, int count) {
    for (int i = 0; i < count; ++i) {
        const double slot = count > 1 ? i - (count - 1) / 2.0 : 0.0;
        next.push_back({carrier.position,
            {carrier.velocity.x * 0.5 + slot * 42.0, std::min(carrier.velocity.y, 0.0) - 32.0},
            child, 0});
    }
    emit(EventKind::split, carrier.position, carrier.weapon, count);
}

void Match::damage_unit(Unit& unit, Weapon weapon, int amount, double push) {
    const int actual = std::min(unit.health, amount);
    unit.health -= actual;
    if (actual) emit(EventKind::damage, unit.position, weapon, actual, unit.team);
    if (unit.health) unit.vertical_velocity -= push;
    else emit(EventKind::lost_unit, unit.position, weapon, 0, unit.team);
}

// Hitscan: each pellet walks the aim line (with spread) until terrain or another unit stops it.
// Rules 44: the reference pistol fires one shot every 30 reference ticks and the machine gun one every 4
// (lab runs hg1, mg1), so the volley is spread over time instead of landing in one tick.
static int volley_gap_for(Weapon weapon, std::uint16_t rules) {
    if (weapon == Weapon::handgun) return 36;
    if (weapon == Weapon::minigun) return 5;
    if (weapon == Weapon::uzi && rules >= 45) return 7;  // rules 45: reference uzi, one shot every 6 reference ticks (run uz1)
    return 0;
}

void Match::shoot(const WeaponDef& def, Weapon weapon) {
    const int gap = config_.rules_version >= 44 ? volley_gap_for(weapon, config_.rules_version) : 0;
    if (gap > 0 && def.count > 1) {
        shoot_pellets(def, weapon, 1);
        volley_left_ = def.count - 1;
        volley_gap_ = gap;
        volley_wait_ = gap;
        return;
    }
    shoot_pellets(def, weapon, def.count);
}

void Match::update_volley() {
    if (volley_left_ <= 0) return;
    if (--volley_wait_ > 0) return;
    shoot_pellets(weapon_def(weapon_), weapon_, 1);
    --volley_left_;
    volley_wait_ = volley_gap_;
}

void Match::shoot_pellets(const WeaponDef& def, Weapon weapon, int pellets) {
    const auto& shooter = units_[active_];
    const double pellet_radius = arsenal_radius(weapon, def);
    for (int i = 0; i < pellets; ++i) {
        const double jitter = def.spread * ((random() % 2001) / 1000.0 - 1.0);
        const double angle = shooter.angle * pi / 180.0 + jitter;
        const Vec2 dir{shooter.facing * std::cos(angle), -std::sin(angle)};
        for (int step = 6; step < 520; step += 2) {
            const Vec2 p{shooter.position.x + dir.x * step, shooter.position.y + dir.y * step};
            if (outside(p) || p.y < 0) break;
            bool hit_unit = false;
            for (auto it = targets_.begin(); it != targets_.end(); ++it)
                if (distance(p, it->position) < target_radius) {
                    take_item(it->bonus);
                    targets_.erase(it);
                    hit_unit = true;
                    break;
                }
            if (hit_unit) break;
            for (std::size_t u = 0; u < units_.size(); ++u) {
                auto& target = units_[u];
                if (u == active_ || !target.health) continue;
                if (distance(p, target.position) < unit_radius) {
                    damage_unit(target, weapon, damage_for(config_.rules_version, def.damage), 40.0);
                    hit_unit = true;
                    break;
                }
            }
            if (hit_unit) break;
            if (terrain_.solid(p)) {
                terrain_.carve(p, pellet_radius);
                emit(EventKind::explosion, p, weapon, static_cast<int>(pellet_radius));
                blasts_.push_back({p, pellet_radius, 8});
                break;
            }
        }
    }
}

void Match::use_arsenal(const Input& input) {
    const auto& def = weapon_def(weapon_);
    auto& u = units_[active_];
    const double angle = u.angle * pi / 180.0;
    const Vec2 dir{u.facing * std::cos(angle), -std::sin(angle)};
    bool ends_turn = true;
    const Weapon used = weapon_;
    if (extended()) {
        if (used == Weapon::girder && (!input.has_target || !girder_fits(input.target_x, input.target_y))) return;
        if (used == Weapon::parachute) {  // opened by hand in a fall; standing, it waits
            if (!u.grounded && u.vertical_velocity > 0.0) {
                chute_ = true;
                consume(used);
                emit(EventKind::launch, u.position, used, 0, active_team_);
            }
            return;
        }
        if (used == Weapon::bungee) return;  // it catches whoever walks off a ledge with it in hand
    }
    if (schemed()) {
        if (weapon_needs_target(used) && !input.has_target) return;  // nothing is spent without a target
        consume(used);
    }
    emit(EventKind::launch, u.position, weapon_, 0, active_team_);
    switch (def.kind) {
    case Behaviour::gun:
        shoot(def, weapon_);
        break;
    case Behaviour::melee: {
        if (weapon_ == Weapon::kamikaze) {
            for (int i = 0; i < static_cast<int>(def.speed); ++i) {
                const Vec2 next{u.position.x + u.facing, u.position.y};
                if (body_clear(next)) u.position = next;
                else if (body_clear({next.x, next.y - 2})) u.position = {next.x, next.y - 2};
                else break;
            }
            detonate(u.position, weapon_);
            damage_unit(u, weapon_, 25, 0.0);
            break;
        }
        const Vec2 center{u.position.x + dir.x * def.speed, u.position.y + dir.y * def.speed};
        const double blast = arsenal_radius(weapon_, def);
        for (auto it = targets_.begin(); it != targets_.end();)  // a blow reaches a training target too
            if (distance(center, it->position) < unit_radius + target_radius) {
                take_item(it->bonus);
                it = targets_.erase(it);
            } else {
                ++it;
            }
        // Rules 27: the reference fire punch, dragon ball and battle axe removed 0 px of terrain (lab runs 183-185);
        // they only strike units, so they no longer carve or flash.
        const bool strikes_only = config_.rules_version >= 27 &&
            (weapon_ == Weapon::firepunch || weapon_ == Weapon::dragonball || weapon_ == Weapon::axe);
        if (blast > 0 && !strikes_only) {
            terrain_.carve(center, blast);
            emit(EventKind::explosion, center, weapon_, static_cast<int>(blast));
            blasts_.push_back({center, blast, 10});
        }
        for (std::size_t i = 0; i < units_.size(); ++i) {
            auto& target = units_[i];
            if (i == active_ || !target.health) continue;
            if (distance(center, target.position) > blast + unit_radius + 14.0) continue;
            damage_unit(target, weapon_, damage_for(config_.rules_version, def.damage), 60.0);
            for (int s = 0; s < def.count; ++s) {  // shove along the facing direction
                const Vec2 next{target.position.x + u.facing, target.position.y};
                if (!body_clear(next)) break;
                target.position = next;
            }
        }
        break;
    }
    case Behaviour::strike:
        if (!input.has_target) return;
        for (int k = 0; k < def.count; ++k) {
            const double offset = (k - (def.count - 1) / 2.0) * def.spread;
            projectiles_.push_back({{std::clamp(input.target_x + offset, 0.0, world_width - 1.0),
                                     -10.0 - 8.0 * std::abs(k - (def.count - 1) / 2.0)},
                                    {0.0, 150.0}, def.child, 0});
        }
        phase_ = Phase::projectile;
        begin_retreat();
        return;
    case Behaviour::terrain:
        if (schemed() && weapon_ != Weapon::girder) {  // the torch and the drill take their time
            dig_weapon_ = weapon_;
            dig_left_ = weapon_ == Weapon::drill && !extended() ? 240 : 300;  // rules 56: both last 5 s
            const double step = extended() ? pi / 8.0 : pi / 6.0;
            const double slant = u.angle > 20.0 ? step : (u.angle < -20.0 ? -step : 0.0);
            dig_dir_ = {u.facing * std::cos(slant), -std::sin(slant)};
            dig_hit_ = 0;
            switched_allowed_ = false;
            charge_ = 0;
            return;
        }
        if (weapon_ == Weapon::girder && extended()) {
            const Vec2 along{std::cos(girder_angle()), std::sin(girder_angle())};
            const double half = girder_length() / 2.0, side = girder_thickness / 2.0;
            const int reach = static_cast<int>(half + side) + 1;
            for (int j = input.target_y - reach; j <= input.target_y + reach; ++j)
                for (int i = input.target_x - reach; i <= input.target_x + reach; ++i) {
                    const double dx = i - input.target_x, dy = j - input.target_y;
                    if (std::abs(dx * along.x + dy * along.y) <= half && std::abs(dy * along.x - dx * along.y) <= side)
                        terrain_.fill_rect(i, j, i, j);
                }
        } else if (weapon_ == Weapon::girder) {
            if (!input.has_target) return;
            const int half = static_cast<int>(def.speed / 2);
            terrain_.fill_rect(input.target_x - half, input.target_y - 3, input.target_x + half, input.target_y + 3);
            ends_turn = false;
        } else {
            const double step = 6.0;
            const double reach = def.speed;
            const double blast = arsenal_radius(weapon_, def);
            const Vec2 d = weapon_ == Weapon::drill ? Vec2{0.0, 1.0} : dir;
            for (double s = 8.0; s < reach; s += step) terrain_.carve({u.position.x + d.x * s, u.position.y + d.y * s}, blast);
            emit(EventKind::explosion, u.position, weapon_, static_cast<int>(blast));
        }
        break;
    case Behaviour::move:
        if (weapon_ == Weapon::teleport) {
            if (!input.has_target) return;
            Vec2 p{static_cast<double>(input.target_x), static_cast<double>(input.target_y)};
            for (int lift = 0; lift < 60 && !body_clear(p); ++lift) p.y -= 1.0;
            if (body_clear(p)) {
                u.position = p;
                u.vertical_velocity = 0.0;
            }
        } else if (weapon_ == Weapon::jetpack && schemed()) {
            // Fire with the pack on switches it off (handled before this); with fuel left it may be lit again.
            jet_ = true;
            jet_fuel_ = jet_tank();
            switched_allowed_ = false;
            ends_turn = false;
        } else if (weapon_ == Weapon::jetpack) {
            u.vertical_velocity = -def.speed;
            u.grounded = false;
            for (int i = 0; i < 40; ++i) {
                const Vec2 next{u.position.x + u.facing, u.position.y - 1.0};
                if (!body_clear(next)) break;
                u.position = next;
            }
            ends_turn = false;
        } else if (weapon_ == Weapon::rope && config_.rules_version >= 51) {
            // Rules 51: the tip flies along the aim; update_rope hooks it or lets it go.
            u.rope_extending = true;
            u.rope_hooked = false;
            u.rope_dir = dir;
            u.rope_tip = u.position;
            ends_turn = false;
        } else if (weapon_ == Weapon::rope) {
            for (int i = 0; i < static_cast<int>(def.speed); ++i) {
                const Vec2 next{u.position.x + dir.x, u.position.y + dir.y};
                if (!body_clear(next)) break;
                u.position = next;
            }
            ends_turn = false;
        } else {
            slow_fall_ = true;
            ends_turn = false;
        }
        break;
    case Behaviour::global:
        if (weapon_ == Weapon::earthquake) {
            for (int i = 0; i < def.count; ++i) {
                const int x = static_cast<int>(random() % world_width);
                terrain_.carve({static_cast<double>(x), terrain_.surface(x) + static_cast<double>(random() % 12)},
                               8.0 + random() % 10);
            }
        } else if (weapon_ == Weapon::armageddon) {
            for (int i = 0; i < def.count; ++i)
                projectiles_.push_back({{static_cast<double>(random() % world_width), -10.0 - random() % 400},
                                        {static_cast<double>(static_cast<int>(random() % 101) - 50), 160.0}, def.child, 0});
            phase_ = Phase::projectile;
            begin_retreat();
            return;
        } else if (weapon_ == Weapon::nuclear) {
            for (auto& target : units_)
                if (target.health > 1) damage_unit(target, weapon_, target.health / 2, 0.0);
        } else if (weapon_ == Weapon::scales) {
            int total = 0, living = 0;
            for (const auto& target : units_) if (target.health) { total += target.health; ++living; }
            if (living) for (auto& target : units_) if (target.health) target.health = std::max(1, total / living);
        } else {
            for (auto& target : units_)
                if (target.health && target.team == active_team_) target.health = std::min(100, target.health + def.damage);
        }
        break;
    case Behaviour::turn:
        if (weapon_ == Weapon::surrender) {
            for (auto& target : units_)
                if (target.health && target.team == active_team_) {
                    target.health = 0;
                    emit(EventKind::lost_unit, target.position, weapon_, 0, target.team);
                }
        } else if (weapon_ == Weapon::selectworm) {
            auto next = active_;
            const auto first = static_cast<std::size_t>(active_team_ * config_.units_per_team);
            const auto last = first + config_.units_per_team;
            do { next = next + 1 == last ? first : next + 1; } while (!units_[next].health);
            active_ = next;
            ends_turn = false;
        }
        break;
    case Behaviour::toggle:
        if (weapon_ == Weapon::lowgravity) low_gravity_ = true;
        else if (weapon_ == Weapon::fastwalk) fast_walk_ = true;
        else if (weapon_ == Weapon::laser) laser_ = true;
        else invisible_ = true;
        ends_turn = false;
        break;
    default:
        break;
    }
    charge_ = 0;
    if (ends_turn) {
        phase_ = Phase::settling;
        settle_ticks_ = weapon_ == Weapon::skip || weapon_ == Weapon::surrender ? 1 : settle_duration;
        const bool at_once = extended() && (used == Weapon::girder || used == Weapon::teleport);  // no walking after
        if (used != Weapon::skip && used != Weapon::surrender && !at_once) begin_retreat();
    } else if (schemed() && !jet_ && !available(weapon_)) {
        hold_available_weapon(Weapon::shell);
    }
}
