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
static_assert(arsenal_first + arsenal_count - 1 == static_cast<int>(Weapon::doubledamage), "arsenal table must match the enum");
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
    return def.kind == Behaviour::strike || weapon == Weapon::teleport || weapon == Weapon::girder ||
           weapon == Weapon::girderpack;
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
    if (unit.frozen) return;
    amount *= damage_factor();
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
    const double pellet_radius = arsenal_radius(weapon, def) * damage_factor();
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
        if ((used == Weapon::girder || used == Weapon::girderpack) &&
            (!input.has_target || !girder_fits(input.target_x, input.target_y))) return;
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
        if ((used != Weapon::girderpack || !girders_laid_) && !shots_fired_ &&  // the pack is one item for five girders
            !(used == Weapon::rope && config_.rules_version >= 57)) consume(used);  // the rope is spent when it hooks
    }
    emit(EventKind::launch, u.position, weapon_, 0, active_team_);
    switch (def.kind) {
    case Behaviour::gun:
        shoot(def, weapon_);
        // Rules 57: the shotgun's two barrels; the worm may walk and aim between them.
        if (config_.rules_version >= 57 && used == Weapon::shotgun && !training()) {  // a training never ends on a shot
            const bool enemies = std::any_of(units_.begin(), units_.end(), [&](const Unit& t) { return t.health > 0 && !friendly(t.team, active_team_); });
            if (shots_fired_ == 0 && enemies) {
                shots_fired_ = 1;
                second_wait_ = 45;
                switched_allowed_ = false;
                ends_turn = false;
            } else {
                shots_fired_ = 0;
            }
        }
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
        if (schemed() && weapon_ != Weapon::girder && weapon_ != Weapon::girderpack) {  // the torch and the drill take their time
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
        if ((weapon_ == Weapon::girder || weapon_ == Weapon::girderpack) && extended()) {
            const Vec2 along{std::cos(girder_angle()), std::sin(girder_angle())};
            const double half = girder_length() / 2.0, side = girder_thickness / 2.0;
            const int reach = static_cast<int>(half + side) + 1;
            for (int j = input.target_y - reach; j <= input.target_y + reach; ++j)
                for (int i = input.target_x - reach; i <= input.target_x + reach; ++i) {
                    const double dx = i - input.target_x, dy = j - input.target_y;
                    if (std::abs(dx * along.x + dy * along.y) <= half && std::abs(dy * along.x - dx * along.y) <= side)
                        terrain_.fill_rect(i, j, i, j);
                }
            if (weapon_ == Weapon::girderpack) ends_turn = ++girders_laid_ >= 5;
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

// Rules 56: the weapons the earlier versions did not have. Numbers are the reference's, in this world's units:
// half its pixels, and 25 of these units a second for each of its pixels a tick.
namespace {
constexpr double sky_start = -104.0;   // where the strike planes fly
constexpr double strike_drift = 100.0; // the bombs keep the plane's speed sideways
}

bool Match::own_flight(Weapon weapon) const {
    return extended() && (weapon == Weapon::madcow || weapon == Weapon::mingvase || weapon == Weapon::carpetbomb ||
                          weapon == Weapon::sheepstrike || weapon == Weapon::molesquadron || weapon == Weapon::mbbomb);
}

bool Match::use_extended(const Input& input) {
    auto& u = units_[active_];
    const Weapon used = weapon_;
    const auto retreat_at_least = [&](int seconds) {
        begin_retreat();
        if (retreat_left_ > 0) retreat_left_ = std::max(retreat_left_, seconds * 60);
    };
    switch (used) {
    case Weapon::carpetbomb:
    case Weapon::sheepstrike:
    case Weapon::molesquadron:
    case Weapon::mbbomb: {
        if (!input.has_target) return true;
        consume(used);
        emit(EventKind::launch, {static_cast<double>(input.target_x), 0.0}, used, 0, active_team_);
        if (used == Weapon::mbbomb) {
            projectiles_.push_back({{static_cast<double>(input.target_x), sky_start}, {0.0, 0.0}, used});
        } else {
            // The plane comes from behind the thrower and lets go early enough for the fall to carry to the point.
            const double spacing = used == Weapon::molesquadron ? 25.0 : 16.0;
            const double fall = std::sqrt(2.0 * std::max(0.0, input.target_y - sky_start) / gravity_for(config_.rules_version));
            for (int k = 0; k < 5; ++k) {
                Shot shot{{input.target_x - u.facing * strike_drift * fall + (k - 2) * spacing, sky_start},
                          {u.facing * strike_drift, 0.0}, used};
                shot.bounces = used == Weapon::carpetbomb ? 5 : used == Weapon::sheepstrike ? 2 : 0;
                projectiles_.push_back(shot);
            }
        }
        begin_retreat();
        break;
    }
    case Weapon::madcow: {
        // Three cows unless the number keys say otherwise, one every half second, each one of the stock.
        const int stock = stock_[static_cast<std::size_t>(active_team_)][static_cast<std::size_t>(used)];
        const int herd = std::min(fuse_setting_ ? fuse_setting_ : 3, config_.weapon_lock || stock >= unlimited_ammo ? 5 : stock);
        cows_left_ = std::max(1, herd);
        cow_wait_ = 0;
        emit(EventKind::launch, u.position, used, 0, active_team_);
        release_herd();
        retreat_at_least(3);
        break;
    }
    case Weapon::mingvase: {
        consume(used);
        Shot shot{{u.position.x + u.facing * 8.0, u.position.y - 4.0}, {u.facing * 24.0, -30.0}, used};
        shot.fuse = 300;
        projectiles_.push_back(shot);
        emit(EventKind::launch, shot.position, used, 0, active_team_);
        retreat_at_least(5);
        break;
    }
    case Weapon::freeze: {
        consume(used);
        emit(EventKind::launch, u.position, used, 0, active_team_);
        for (auto& unit : units_)
            if (unit.health && unit.team == active_team_) unit.frozen = true;
        charge_ = 0;
        phase_ = Phase::settling;
        settle_ticks_ = settle_duration;
        return true;
    }
    case Weapon::doubledamage: {
        double_damage_ = !double_damage_;
        auto& left = stock_[static_cast<std::size_t>(active_team_)][static_cast<std::size_t>(used)];
        if (double_damage_) consume(used);
        else if (!config_.weapon_lock && left < unlimited_ammo - 1) ++left;  // taken back
        emit(EventKind::launch, u.position, used, 0, active_team_);
        charge_ = 0;
        if (!available(weapon_)) hold_available_weapon(Weapon::shell);
        return true;
    }
    default:
        return false;
    }
    charge_ = 0;
    phase_ = Phase::projectile;
    return true;
}

void Match::release_herd() {
    if (cow_wait_ > 0) {
        --cow_wait_;
        return;
    }
    const auto& u = units_[active_];
    if (!u.health || !available(Weapon::madcow)) {
        cows_left_ = 0;
        return;
    }
    consume(Weapon::madcow);
    Shot cow{{u.position.x + u.facing * 6.0, u.position.y}, {0.0, 0.0}, Weapon::madcow};
    cow.walk_dir = u.facing;
    cow.part = 1;  // it starts by dropping to the ground
    projectiles_.push_back(cow);
    --cows_left_;
    cow_wait_ = cows_left_ ? 29 : 0;
}

void Match::fly_extended(Shot shot, std::vector<Shot>& next) {
    const Weapon weapon = shot.weapon;
    const double g = gravity_for(config_.rules_version);
    ++shot.age;
    if (shot.position.y >= std::min<double>(water_level_, world_height) ||
        (shot.position.y > 0 && (shot.position.x < 0 || shot.position.x >= world_width)) || shot.age > 3600)
        return;  // gone into the sea or off the side
    // Whoever stands where the shot passes.
    const auto unit_at = [&](Vec2 p) {
        for (std::size_t i = 0; i < units_.size(); ++i)
            if (units_[i].health && !(i == active_ && shot.age < 20) && distance(p, units_[i].position) < unit_radius) return true;
        for (const auto& target : targets_)
            if (distance(p, target.position) < target_radius) return true;
        return false;
    };
    // Moves along the velocity one cell at a time; returns where it met land or a unit.
    const auto advance_to = [&](bool units, bool& land, bool& body) {
        const Vec2 from = shot.position,
                   to{from.x + shot.velocity.x * tick_seconds, from.y + shot.velocity.y * tick_seconds};
        const int steps = std::max(1, static_cast<int>(std::ceil(distance(from, to))));
        Vec2 previous = from;
        land = body = false;
        for (int i = 1; i <= steps; ++i) {
            const Vec2 p{from.x + (to.x - from.x) * i / steps, from.y + (to.y - from.y) * i / steps};
            body = units && unit_at(p);
            land = !body && terrain_.solid(p);
            if (body || land) {
                shot.position = previous;
                return p;
            }
            previous = p;
        }
        shot.position = to;
        return to;
    };
    bool land = false, body = false;
    switch (weapon) {
    case Weapon::carpetbomb:
    case Weapon::sheepstrike: {
        const bool carpet = weapon == Weapon::carpetbomb;
        const int damage = carpet ? 30 : 50;
        shot.velocity.y += g * tick_seconds;
        const Vec2 hit = advance_to(true, land, body);
        if (body || (land && shot.bounces <= 1)) {
            burst_at(hit, damage, weapon);
            return;
        }
        if (land) {
            // Each contact but the last goes off and the bomb bounces on, sometimes back the way it came.
            --shot.bounces;
            const bool wall = terrain_.solid({hit.x, shot.position.y});
            burst_at(hit, damage, weapon);
            const double keep = carpet ? 0.7 : 0.5;
            if (wall) shot.velocity.x = -shot.velocity.x;
            else shot.velocity.y = -std::abs(shot.velocity.y);
            shot.velocity.x *= keep;
            shot.velocity.y *= keep;
            if (random() % 2) {
                const double back = shot.velocity.x > 0 ? -1.0 : 1.0;
                shot.velocity.x = back * (std::abs(shot.velocity.x) + std::abs(shot.velocity.y));
            }
        }
        break;
    }
    case Weapon::molesquadron: {
        if (shot.part == 1) {
            // Under ground it follows the same arc at a tenth of the pace, cutting as it goes.
            const Vec2 step{shot.velocity.x * tick_seconds * 0.1, shot.velocity.y * tick_seconds * 0.1};
            shot.velocity.y += g * tick_seconds * 0.1;
            const double speed = std::max(1.0, std::hypot(shot.velocity.x, shot.velocity.y));
            shot.position.x += step.x;
            shot.position.y += step.y;
            const Vec2 ahead{shot.position.x + shot.velocity.x / speed * 5.0, shot.position.y + shot.velocity.y / speed * 5.0};
            const bool in_land = terrain_.solid(ahead) || terrain_.solid({shot.position.x, shot.position.y + 5.0});
            terrain_.carve(shot.position, 4.0);
            if (unit_at(shot.position)) {
                burst_at(shot.position, 30, weapon);
                return;
            }
            if (in_land) shot.bounces = 12;
            else if (--shot.bounces <= 0) shot.part = 2;
            break;
        }
        shot.velocity.y += g * tick_seconds;
        const Vec2 hit = advance_to(true, land, body);
        if (body || (land && shot.part == 2)) {
            burst_at(hit, 30, weapon);
            return;
        }
        if (land) {
            shot.part = 1;
            shot.bounces = 12;
        }
        break;
    }
    case Weapon::mbbomb: {
        // It floats down: a tenth of its speed is lost each reference tick, and the wind has most of its pull.
        shot.velocity.x += wind_ * wind_scale_for(config_.rules_version) * 0.7 * tick_seconds;
        shot.velocity.y += g * tick_seconds;
        shot.velocity.x *= 0.916;
        shot.velocity.y *= 0.916;
        const Vec2 hit = advance_to(true, land, body);
        if (body || land) {
            burst_at(hit, 100, weapon);
            return;
        }
        break;
    }
    case Weapon::mingvase: {
        shot.velocity.y += g * tick_seconds;
        const bool shard = shot.part == 1;
        if (!shard && shot.age >= shot.fuse) {
            const Vec2 at = shot.position;
            burst_at(at, 75, weapon);
            for (int i = -1; i <= 1; ++i) {
                // Three pieces fly up and apart, each as strong as the vase.
                const double angle = i * 12.5 * pi / 180.0;
                const double speed = 240.0 * (0.85 + (random() % 301) / 1000.0);
                Shot piece{{at.x, at.y - 6.0}, {std::sin(angle) * speed, -std::cos(angle) * speed}, weapon};
                piece.part = 1;
                next.push_back(piece);
            }
            return;
        }
        const Vec2 hit = advance_to(shard, land, body);
        if (shard && (land || body || shot.age >= 540)) {
            burst_at(hit, 75, weapon);
            return;
        }
        if (land) {  // the vase itself only bounces, losing most of its speed
            if (terrain_.solid({hit.x, shot.position.y})) shot.velocity.x = -shot.velocity.x;
            else shot.velocity.y = -shot.velocity.y;
            shot.velocity.x *= 0.3;
            shot.velocity.y *= 0.3;
        }
        break;
    }
    case Weapon::madcow: {
        const auto clear = [&](Vec2 p) {
            return !terrain_.solid(p) && !terrain_.solid({p.x - 4.0, p.y}) && !terrain_.solid({p.x + 4.0, p.y}) &&
                   !terrain_.solid({p.x, p.y - 4.0}) && !terrain_.solid({p.x, p.y + 4.0});
        };
        if (shot.age >= 600) {  // ten seconds
            burst_at(shot.position, 75, weapon);
            return;
        }
        if (shot.part == 1) {  // in the air
            shot.velocity.y += g * tick_seconds;
            const Vec2 to{shot.position.x + shot.velocity.x * tick_seconds, shot.position.y + shot.velocity.y * tick_seconds};
            if (clear(to)) shot.position = to;
            else if (shot.velocity.y > 0.0 && clear({shot.position.x, to.y})) shot.position.y = to.y, shot.velocity.x = 0.0;
            else if (shot.velocity.y > 0.0) {
                while (clear({shot.position.x, shot.position.y + 0.5})) shot.position.y += 0.5;
                shot.part = 0;
                shot.velocity = {0.0, 0.0};
            } else {
                shot.velocity.y = 0.0;
            }
            break;
        }
        // Walking: 50 units a second, up steps of two units, a jump at a drop, and it goes off against a wall.
        const bool ground = !clear({shot.position.x, shot.position.y + 1.0});
        if (!ground) {
            const double speed = (2.5 + (random() % 101) / 100.0) * 0.5 * 25.0 * 0.707;
            shot.part = 1;
            shot.velocity = {shot.walk_dir * speed, -speed};
            break;
        }
        bool moved = false;
        for (int lift = 0; lift <= 2 && !moved; ++lift) {
            const Vec2 to{shot.position.x + shot.walk_dir * (50.0 * tick_seconds), shot.position.y - lift};
            if (clear(to)) shot.position = to, moved = true;
        }
        if (!moved) {
            burst_at(shot.position, 75, weapon);
            return;
        }
        for (int drop = 0; drop < 2 && clear({shot.position.x, shot.position.y + 1.0}) &&
                           !clear({shot.position.x, shot.position.y + 3.0}); ++drop)
            shot.position.y += 1.0;  // follows a gentle slope down
        break;
    }
    default:
        return;
    }
    next.push_back(shot);
}
