// SPDX-License-Identifier: MPL-2.0
// Rules 18 arsenal: data table and effects for the weapons after `cluster`. Included by world.cpp inside
// namespace artillery, so it can use the anonymous-namespace helpers there. Every weapon is an own
// implementation of a classic artillery-game idea; numbers are design values to calibrate later.

namespace {
constexpr Weapon none_child = Weapon::shell;
// name, note, kind, speed, radius, damage, fuse, count, spread, child, walks, flies, impact, split_on_impact
const WeaponDef arsenal_table[] = {
    {"Banana bomb", "Bounces, splits into 5 blasts after 2.5 s", Behaviour::fused, 260, 40, 80, 150, 5, 0, Weapon::fragment, false, false, false, false},
    {"Holy bomb", "Bounces, one huge blast after 3 s", Behaviour::fused, 250, 120, 200, 180, 0, 0, none_child, false, false, false, false},
    {"Super banana", "Splits into 5 shells after 2.5 s", Behaviour::fused, 250, 40, 80, 150, 5, 0, Weapon::shell, false, false, false, false},
    {"Mine", "Dropped, goes off after 3 s", Behaviour::fused, 60, 60, 120, 180, 0, 0, none_child, false, false, false, false},
    {"Walker", "Walks along the ground, blows after 5 s", Behaviour::fused, 80, 60, 120, 300, 0, 0, none_child, true, false, false, false},
    {"Flyer", "Flies straight, blows on contact or after 5 s", Behaviour::fused, 300, 60, 130, 300, 0, 0, none_child, false, true, true, false},
    {"Fire bottle", "Shatters into 5 flames on impact", Behaviour::ballistic, 330, 25, 20, 0, 5, 0, Weapon::flame, false, false, false, true},
    {"Slow walker", "Plods along, big blast after 6 s", Behaviour::fused, 60, 70, 140, 360, 0, 0, none_child, true, false, false, false},
    {"Heavy drop", "Pick a point: one huge weight falls", Behaviour::strike, 0, 100, 180, 0, 1, 0, Weapon::donkey, false, false, false, false},
    {"Longbow", "Fast thin arrow", Behaviour::ballistic, 520, 16, 40, 0, 0, 0, none_child, false, false, false, false},
    {"Homing bird", "Steer it with the target cursor", Behaviour::steered, 300, 40, 60, 0, 0, 0, none_child, false, false, false, false},
    {"Walker launcher", "Fires a heavy shell", Behaviour::ballistic, 340, 55, 100, 0, 0, 0, none_child, false, false, false, false},
    {"Scattergun", "Two quick pellets", Behaviour::gun, 0, 12, 25, 0, 2, 0.02, none_child, false, false, false, false},
    {"Pistol", "Six aimed shots", Behaviour::gun, 0, 8, 12, 0, 6, 0.04, none_child, false, false, false, false},
    {"Machine pistol", "Ten loose shots", Behaviour::gun, 0, 8, 8, 0, 10, 0.08, none_child, false, false, false, false},
    {"Chain gun", "Twenty wild shots", Behaviour::gun, 0, 8, 6, 0, 20, 0.10, none_child, false, false, false, false},
    {"Flame fist", "Punch that also digs", Behaviour::melee, 30, 40, 30, 0, 10, 0, none_child, false, false, false, false},
    {"Spirit fist", "Long reach punch", Behaviour::melee, 70, 60, 35, 0, 14, 0, none_child, false, false, false, false},
    {"Dash blast", "Dashes forward and explodes", Behaviour::melee, 80, 90, 50, 0, 0, 0, none_child, false, false, false, false},
    {"Poke", "Light shove", Behaviour::melee, 30, 0, 5, 0, 14, 0, none_child, false, false, false, false},
    {"Club", "Knocks a unit far away", Behaviour::melee, 30, 0, 20, 0, 36, 0, none_child, false, false, false, false},
    {"Axe", "Heavy chop that digs", Behaviour::melee, 28, 36, 40, 0, 6, 0, none_child, false, false, false, false},
    {"Fire rain", "Pick a point: eight flames fall", Behaviour::strike, 0, 0, 0, 0, 8, 22, Weapon::flame, false, false, false, false},
    {"Shell rain", "Pick a point: six shells fall", Behaviour::strike, 0, 0, 0, 0, 6, 28, Weapon::shell, false, false, false, false},
    {"Mine rain", "Pick a point: five mines fall", Behaviour::strike, 0, 0, 0, 0, 5, 30, Weapon::mine, false, false, false, false},
    {"Plank", "Pick a point: lays a solid plank", Behaviour::terrain, 60, 6, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Torch", "Burns a tunnel along the aim", Behaviour::terrain, 70, 14, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Drill", "Bores straight down", Behaviour::terrain, 80, 14, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Teleport", "Pick a point to jump to", Behaviour::move, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Jet burst", "Boost up and forward", Behaviour::move, 170, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Grapple hop", "Zip along the aim", Behaviour::move, 90, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Soft lowering", "Slow descent for this turn", Behaviour::move, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Canopy", "Slow descent for this turn", Behaviour::move, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Tremor", "Pits open across the land", Behaviour::global, 0, 30, 0, 0, 24, 0, none_child, false, false, false, false},
    {"Meteor storm", "Rain of blasts across the world", Behaviour::global, 0, 0, 0, 0, 24, 0, Weapon::fragment, false, false, false, false},
    {"Fallout", "Every unit loses half its health", Behaviour::global, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Evener", "Every unit ends on the same health", Behaviour::global, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Sanctuary", "Heals your whole team", Behaviour::global, 0, 0, 25, 0, 0, 0, none_child, false, false, false, false},
    {"Skip turn", "Ends the turn", Behaviour::turn, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Surrender", "Your team gives up", Behaviour::turn, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Pick unit", "Switch to the next unit of your team", Behaviour::turn, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Low gravity", "Lighter gravity this turn", Behaviour::toggle, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Fast walk", "Faster walking this turn", Behaviour::toggle, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Laser sight", "Shows the aim line", Behaviour::toggle, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Cloak", "Hides your unit", Behaviour::toggle, 0, 0, 0, 0, 0, 0, none_child, false, false, false, false},
    {"Flame", "Secondary flame", Behaviour::ballistic, 0, 22, 15, 0, 0, 0, none_child, false, false, false, false},
    {"Suicide bomber", "Runs forward and blows up, small blast", Behaviour::melee, 80, 26, 60, 0, 0, 0, none_child, false, false, false, false},
    {"Burrower", "Walks, then a big blast after 5 s", Behaviour::fused, 70, 45, 110, 300, 0, 0, none_child, true, false, false, false},
    {"Flame thrower", "Short wide burst of fire", Behaviour::gun, 0, 6, 5, 0, 12, 0.15, none_child, false, false, false, false},
    {"Gas canister", "Bursts into flames on impact", Behaviour::ballistic, 300, 20, 25, 0, 4, 0, Weapon::flame, false, false, false, true},
    {"Seeker bullet", "Steer it with the target cursor", Behaviour::steered, 420, 12, 50, 0, 0, 0, none_child, false, false, false, false},
};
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
void Match::shoot(const WeaponDef& def, Weapon weapon) {
    const auto& shooter = units_[active_];
    const double pellet_radius = arsenal_radius(weapon, def);
    for (int i = 0; i < def.count; ++i) {
        const double jitter = def.spread * ((random() % 2001) / 1000.0 - 1.0);
        const double angle = shooter.angle * pi / 180.0 + jitter;
        const Vec2 dir{shooter.facing * std::cos(angle), -std::sin(angle)};
        for (int step = 6; step < 520; step += 2) {
            const Vec2 p{shooter.position.x + dir.x * step, shooter.position.y + dir.y * step};
            if (outside(p) || p.y < 0) break;
            bool hit_unit = false;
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
        if (blast > 0) {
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
        return;
    case Behaviour::terrain:
        if (weapon_ == Weapon::girder) {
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
        } else if (weapon_ == Weapon::jetpack) {
            u.vertical_velocity = -def.speed;
            u.grounded = false;
            for (int i = 0; i < 40; ++i) {
                const Vec2 next{u.position.x + u.facing, u.position.y - 1.0};
                if (!body_clear(next)) break;
                u.position = next;
            }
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
    }
}
