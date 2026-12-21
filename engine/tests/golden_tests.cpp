// SPDX-License-Identifier: MPL-2.0
// Golden regression for every rules version: small recorded tapes plus long
// scripted matches whose results were pinned from the engine before any change.
// A mismatch means simulation behaviour changed; add a rules version instead of
// editing the pinned values. Run with --print to list current results.
#include "golden_tapes.hpp"
#include "replay.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <string>

using namespace artillery;

namespace {
struct Scenario {
    const char* name;
    Config config;
    int scripted;      // 0 idle, 1 fixed script, 2 search player (plans on a copy), 3 dynamite player, 4 air strike player, 5 fuse player, 6 missile player
    int max_ticks;
    std::uint64_t hash;
    int ticks;
    int winner;
    int phase;
};

Config make(std::uint16_t rules, int teams, int units, std::uint32_t seed, Arena arena,
            MatchMode mode, int limit, bool ai, bool ai_first) {
    Config c;
    c.rules_version = rules; c.teams = teams; c.units_per_team = units; c.seed = seed;
    c.arena = arena; c.mode = mode; c.turn_limit = limit;
    c.ai_opponents = ai; c.ai_first_team = ai_first;
    return c;
}

// Deterministic human script: every turn it walks, aims, rotates weapons and
// fires with a charge that depends on the seed and the turn counter.
Input script(const Match& m) {
    Input in;
    if (m.phase() != Phase::aiming || m.is_ai_turn()) return in;
    const int age = 1200 - m.turn_ticks();
    const int turn = m.turns_taken() + static_cast<int>(m.config().seed);
    if (age == 0 && turn % 3 == 0) in.switch_unit = true;
    if (age >= 5 && age < 5 + 8 * (turn % 4)) in.move = (turn & 1) ? 1 : -1;
    if (age == 20 && turn % 5 == 0) in.jump = true;
    if (age >= 30 && age < 30 + 6 * (turn % 6)) in.aim = (turn & 2) ? 1 : -1;
    if ((age == 40 || age == 41) && turn % 2 == 1) in.change_weapon = true;
    if (age >= 60 && age < 60 + 25 + 9 * (turn % 7)) in.charging = true;
    if (age == 60 + 25 + 9 * (turn % 7)) in.release = true;
    return in;
}

// Search player: tries a grid of facing/aim/weapon/charge plans on copies of the
// match and plays the one that hurts the other teams most. Fully deterministic.
struct Driver {
    int age = 0;
    std::vector<Input> plan;
    std::size_t index = 0;
    bool fired = false;
};

int health_balance(const Match& m, int team) {
    int other = 0, own = 0;
    for (const auto& u : m.units()) (u.team == team ? own : other) += u.health;
    return other - own;
}

std::vector<Input> make_plan(int facing, int aim_dir, int aim_ticks, int weapon_presses,
                             int charge_ticks) {
    std::vector<Input> plan;
    Input first; first.move = facing; plan.push_back(first);
    for (int i = 0; i < aim_ticks; ++i) { Input a; a.aim = aim_dir; plan.push_back(a); }
    for (int i = 0; i < weapon_presses; ++i) {
        Input w; w.change_weapon = true; plan.push_back(w);
        plan.push_back({});
    }
    for (int i = 0; i < charge_ticks; ++i) { Input c; c.charging = true; plan.push_back(c); }
    Input r; r.release = true; plan.push_back(r);
    return plan;
}

std::vector<Input> best_plan(const Match& start) {
    const int team = start.active_team();
    const int presses = selectable_weapons(start.config().rules_version);
    const int base = health_balance(start, team);
    int best_score = base;
    std::vector<Input> best = make_plan(1, 1, 0, 0, 40);
    for (int facing : {-1, 1})
        for (int aim_dir : {-1, 1})
            for (int aim_ticks = 0; aim_ticks <= 32; aim_ticks += 4)
                for (int weapon = 0; weapon < presses; ++weapon)
                    for (int charge = 20; charge <= 84; charge += 8) {
                        const auto plan = make_plan(facing, aim_dir, aim_ticks, weapon, charge);
                        Match copy = start;
                        std::size_t at = 0;
                        const int turn = copy.turns_taken();
                        bool left_aiming = false;
                        for (int i = 0; i < 2500 && copy.phase() != Phase::finished; ++i) {
                            copy.step(at < plan.size() ? plan[at++] : Input{});
                            if (copy.phase() != Phase::aiming) left_aiming = true;
                            if (left_aiming && copy.phase() == Phase::aiming) break;
                            if (copy.turns_taken() != turn && copy.phase() == Phase::aiming) break;
                        }
                        const int score = base - health_balance(copy, team);
                        if (score > best_score - base) {
                            best_score = score + base;
                            best = plan;
                        }
                    }
    return best;
}

Input seek(const Match& m, Driver& d) {
    if (m.phase() != Phase::aiming) { if (!d.plan.empty()) d.fired = true; return {}; }
    if (m.is_ai_turn()) return {};
    if (d.fired) { d.plan.clear(); d.fired = false; }
    if (d.plan.empty()) { d.plan = best_plan(m); d.index = 0; }
    return d.index < d.plan.size() ? d.plan[d.index++] : Input{};
}

// Dynamite player (rules 4): selects Dynamite, walks toward the nearest enemy,
// drops it and stays; the blast radius also catches its owner now and then.
Input dynamite_script(const Match& m, Driver& d) {
    Input in;
    if (m.phase() != Phase::aiming) { d.age = 0; return in; }
    if (m.is_ai_turn()) return in;
    ++d.age;
    if (d.age == 2 || d.age == 4 || d.age == 6 || d.age == 8) in.change_weapon = true;
    const auto& me = m.units()[m.active_unit()];
    double best = 1e9, dx = 0;
    for (const auto& u : m.units())
        if (u.health && u.team != me.team && std::abs(u.position.x - me.position.x) < best) {
            best = std::abs(u.position.x - me.position.x);
            dx = u.position.x - me.position.x;
        }
    if (d.age >= 10 && d.age < 260 && best > 40) in.move = dx < 0 ? -1 : 1;
    if (d.age == 260) in.release = true;
    return in;
}

// Air strike player (rules 6): cycles to the air strike, first fires without a
// target (must be ignored), then calls it on the nearest enemy with a small error.
Input airstrike_script(const Match& m, Driver& d) {
    Input in;
    if (m.phase() != Phase::aiming) { d.age = 0; return in; }
    if (m.is_ai_turn()) return in;
    ++d.age;
    if (d.age >= 2 && d.age <= 10 && d.age % 2 == 0 && m.weapon() != Weapon::airstrike) in.change_weapon = true;
    if (d.age == 14) in.release = true;  // no target: ignored
    const auto& me = m.units()[m.active_unit()];
    double best = 1e9, tx = me.position.x;
    for (const auto& u : m.units())
        if (u.health && u.team != me.team && std::abs(u.position.x - me.position.x) < best) {
            best = std::abs(u.position.x - me.position.x);
            tx = u.position.x;
        }
    if (d.age == 20) {
        in.release = true;
        in.has_target = true;
        in.target_x = static_cast<int>(tx) + static_cast<int>(m.tick() % 17) - 8;
        in.target_y = 300;
    }
    return in;
}

// Fuse player (rules 7): picks a timed weapon, sets a varying fuse, throws it
// toward the nearest enemy with a varying charge.
Input fuse_script(const Match& m, Driver& d) {
    Input in;
    if (m.phase() != Phase::aiming) { d.age = 0; return in; }
    if (m.is_ai_turn()) return in;
    ++d.age;
    const int pick = (m.tick() / 600) % 2 ? 4 : 2;  // dynamite or timed charge
    if (d.age >= 2 && d.age <= 12 && d.age % 2 == 0 && weapon_slot(m.weapon()) != pick) in.change_weapon = true;
    if (d.age == 14) in.fuse_seconds = 1 + (m.tick() / 7) % 5;
    const auto& me = m.units()[m.active_unit()];
    double dx = 0, best = 1e9;
    for (const auto& u : m.units())
        if (u.health && u.team != me.team && std::abs(u.position.x - me.position.x) < best) {
            best = std::abs(u.position.x - me.position.x);
            dx = u.position.x - me.position.x;
        }
    if (pick == 4 && d.age >= 20 && d.age < 200 && best > 50) in.move = dx < 0 ? -1 : 1;
    if (pick == 2 && d.age >= 16 && d.age < 16 + (m.tick() % 50)) in.charging = true;
    if (d.age == 220 || (pick == 2 && d.age == 70 + static_cast<int>(m.tick() % 50))) in.release = true;
    return in;
}

// Missile player (rules 8): selects the guided missile, fires it over the
// enemy and steers it onto the nearest one while it flies.
Input missile_script(const Match& m, Driver& d) {
    Input in;
    const auto& me = m.units()[m.active_unit()];
    const Unit* target = nullptr;
    double best = 1e9;
    for (const auto& u : m.units())
        if (u.health && u.team != me.team && std::abs(u.position.x - me.position.x) < best) {
            best = std::abs(u.position.x - me.position.x);
            target = &u;
        }
    if (m.phase() == Phase::projectile) {
        if (target && m.weapon() == Weapon::missile && (m.tick() / 40) % 3) {  // sometimes let it fly unguided
            in.has_target = true;
            in.target_x = static_cast<int>(target->position.x);
            in.target_y = static_cast<int>(target->position.y);
        }
        return in;
    }
    if (m.phase() != Phase::aiming) { d.age = 0; return in; }
    if (m.is_ai_turn()) return in;
    ++d.age;
    if (d.age >= 2 && d.age <= 14 && d.age % 2 == 0 && weapon_slot(m.weapon()) != 6) in.change_weapon = true;
    if (d.age >= 16 && d.age < 40) in.aim = 1;
    if (d.age >= 40 && d.age < 40 + (m.tick() % 40)) in.charging = true;
    if (d.age == 90) in.release = true;
    return in;
}

struct Result { std::uint64_t hash; int ticks, winner, phase; };

struct Coverage {
    int launches[8] = {}, explosions = 0, bounces = 0, splits = 0, drowned = 0, damage = 0, jumps = 0;
};

Result run(const Scenario& s, Coverage* cover = nullptr) {
    Match match(s.config);
    Replay tape(s.config);
    Driver driver;
    while (match.phase() != Phase::finished && match.tick() < s.max_ticks) {
        tape.advance(match, s.scripted == 6 ? missile_script(match, driver) : s.scripted == 5 ? fuse_script(match, driver) : s.scripted == 4 ? airstrike_script(match, driver) : s.scripted == 3 ? dynamite_script(match, driver) :
                                s.scripted == 2 ? seek(match, driver) : s.scripted ? script(match) : Input{});
        if (cover)
            for (const auto& e : match.events()) {
                switch (e.kind) {
                case EventKind::launch: ++cover->launches[static_cast<int>(e.weapon)]; break;
                case EventKind::explosion: ++cover->explosions; break;
                case EventKind::bounce: ++cover->bounces; break;
                case EventKind::split: ++cover->splits; break;
                case EventKind::lost_unit: ++cover->drowned; break;
                case EventKind::damage: ++cover->damage; break;
                case EventKind::jump: ++cover->jumps; break;
                default: break;
                }
            }
    }
    std::ostringstream out(std::ios::binary);
    tape.write(out, match);
    std::istringstream in(out.str(), std::ios::binary);
    const Match restored = Replay::read(in).restore();
    if (restored.state_hash() != match.state_hash() || restored.tick() != match.tick())
        throw std::runtime_error(std::string("replay restore diverged: ") + s.name);
    return {match.state_hash(), match.tick(), match.winner(), static_cast<int>(match.phase())};
}

#include "golden_scenarios.inc"
}

int main(int argc, char** argv) {
    const bool print = argc == 2 && std::strcmp(argv[1], "--print") == 0;
    try {
        for (const auto& tape : golden_tapes) {
            std::string bytes;
            const std::string hex = tape.hex;
            for (std::size_t i = 0; i < hex.size(); i += 2)
                bytes.push_back(static_cast<char>(std::stoul(hex.substr(i, 2), nullptr, 16)));
            std::istringstream in(bytes, std::ios::binary);
            const Match match = Replay::read(in).restore();
            if (match.state_hash() != tape.hash || match.tick() != tape.ticks)
                throw std::runtime_error(std::string("golden tape changed: ") + tape.name);
        }
        for (const auto& s : scenarios) {
            Coverage cover;
            const auto r = run(s, print ? &cover : nullptr);
            if (print) {
                std::printf("    {\"%s\", 0x%016llxull, %d, %d, %d}, // shell %d mortar %d charge %d burst %d frag %d dyn %d air %d msl %d expl %d bounce %d split %d dmg %d lost %d jump %d\n",
                            s.name, static_cast<unsigned long long>(r.hash), r.ticks, r.winner, r.phase,
                            cover.launches[0], cover.launches[1], cover.launches[2], cover.launches[3],
                            cover.launches[4], cover.launches[5], cover.launches[6], cover.launches[7], cover.explosions, cover.bounces, cover.splits,
                            cover.damage, cover.drowned, cover.jumps);
                continue;
            }
            if (r.hash != s.hash || r.ticks != s.ticks || r.winner != s.winner || r.phase != s.phase) {
                std::fprintf(stderr, "golden scenario changed: %s (hash %016llx ticks %d winner %d phase %d)\n",
                             s.name, static_cast<unsigned long long>(r.hash), r.ticks, r.winner, r.phase);
                return 1;
            }
        }
        if (!print)
            std::cout << std::size(golden_tapes) << " golden tapes and " << std::size(scenarios)
                      << " golden scenarios match their pinned results\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
