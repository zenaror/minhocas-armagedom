// SPDX-License-Identifier: MPL-2.0
#include "world.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace artillery;

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

int main() {
    try {
        Terrain a(7), b(7), different(8);
        check(a.cells() == b.cells(), "same seed must regenerate identical terrain");
        check(a.cells() != different.cells(), "different seeds should vary");
        const int top = a.surface(480);
        check(a.solid(480, top), "valid terrain surface");
        a.carve({480, static_cast<double>(top + 10)}, 32);
        check(!a.solid(480, top), "blast removes terrain");
        check(a.revision() == 1, "terrain revision updates after edit");
        check(b.solid(480, top), "terrain instances independent");

        // The dirty rectangle is exactly the bounding box of the changed cells.
        {
            Terrain t(7);
            check(t.dirty_rect().empty(), "fresh terrain has no dirty area");
            auto box_of_difference = [](const std::vector<std::uint8_t>& before, const std::vector<std::uint8_t>& after) {
                int x0 = world_width, y0 = world_height, x1 = -1, y1 = -1;
                for (int y = 0; y < world_height; ++y)
                    for (int x = 0; x < world_width; ++x)
                        if (before[y * world_width + x] != after[y * world_width + x]) {
                            x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
                        }
                return Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
            };
            const auto before = t.cells();
            t.carve({300, static_cast<double>(t.surface(300) + 5)}, 40);
            t.carve({330, static_cast<double>(t.surface(330) + 20)}, 25);
            const auto expect = box_of_difference(before, t.cells());
            const auto dirty = t.dirty_rect();
            check(dirty.x == expect.x && dirty.y == expect.y && dirty.w == expect.w && dirty.h == expect.h,
                  "dirty rectangle equals the changed bounding box");
            t.clear_dirty();
            check(t.dirty_rect().empty(), "dirty rectangle clears");
            t.carve({300, static_cast<double>(t.surface(300) + 5)}, 40);
            check(t.dirty_rect().w >= 0, "second carve in an existing hole is harmless");
            t.clear_dirty();
            t.carve({900, -50}, 10);  // outside the world: nothing to change
            check(t.dirty_rect().empty(), "empty carve leaves no dirty area");
        }

        Config two;
        two.ai_opponents = false;
        Match game(two), duplicate(two);
        Input action;
        action.switch_unit = true;
        game.step(action);
        duplicate.step(action);
        check(game.active_unit() == 1, "switch to another owned unit");
        action = {};
        action.move = 1;
        for (int tick = 0; tick < 10; ++tick) {
            game.step(action);
            duplicate.step(action);
        }
        const auto selected = game.active_unit();
        action = {};
        action.switch_unit = true;
        game.step(action);
        duplicate.step(action);
        check(game.active_unit() == selected, "switch disabled after moving");
        action = {};
        action.charging = true;
        for (int tick = 0; tick < 56; ++tick) {
            game.step(action);
            duplicate.step(action);
        }
        action = {};
        action.release = true;
        game.step(action);
        duplicate.step(action);
        check(!game.projectiles().empty(), "release launches projectile");
        for (int tick = 0; tick < 1000 && game.active_team() == 0; ++tick) {
            game.step();
            duplicate.step();
            check(game.state_hash() == duplicate.state_hash(), "fixed input determinism");
        }
        check(game.active_team() == 1 || game.phase() == Phase::finished, "turn progresses after firing");

        Config ai;
        ai.ai_first_team = true;
        ai.seed = 4;
        ai.units_per_team = 1;
        Match duel(ai), twin(ai);
        while (duel.phase() != Phase::finished && duel.tick() < 18000) {
            duel.step();
            twin.step();
            if (duel.tick() % 600 == 0)
                check(duel.state_hash() == twin.state_hash(), "AI match deterministic");
        }
        check(duel.phase() == Phase::finished, "AI completes a duel");
        check(duel.state_hash() == twin.state_hash(), "AI final state deterministic");
        check(duel.terrain().revision() > 0, "AI shots changed terrain");
        check(std::any_of(duel.units().begin(), duel.units().end(), [](const Unit& u) {
            return u.health == 0;
        }), "winner resolved after elimination");
        std::cout << "AI duel: ticks=" << duel.tick() << " winner=" << duel.winner()
                  << " terrain_edits=" << duel.terrain().revision() << '\n';
        // Rules 2: the timed charge must bounce then detonate, and the
        // burst capsule must spawn five independently resolved fragments.
        for (Weapon weapon : {Weapon::charge, Weapon::burst}) {
            Config arsenal;
            arsenal.seed = 4;
            arsenal.ai_opponents = false;
            Match round(arsenal), copy(arsenal);
            auto step = [&](Input input = {}) { round.step(input); copy.step(input); };
            for (int i = 0; i < static_cast<int>(weapon); ++i) {
                Input select; select.change_weapon = true; step(select);
            }
            check(round.weapon() == weapon, "weapon selection");
            if (weapon == Weapon::charge) {
                Input aim; aim.aim = -1;
                for (int i = 0; i < 30; ++i) step(aim);
            }
            Input load; load.charging = true;
            for (int i = 0; i < 60; ++i) step(load);
            Input fire; fire.release = true; step(fire);
            check(!round.events().empty() && round.events().front().kind == EventKind::launch,
                  "launch event");
            int bounces = 0, splits = 0, explosions = 0;
            std::size_t peak_shots = 0;
            for (int i = 0; i < 800 && round.active_team() == 0 && round.phase() != Phase::finished; ++i) {
                step();
                peak_shots = std::max(peak_shots, round.projectiles().size());
                for (const auto& event : round.events()) {
                    bounces += event.kind == EventKind::bounce;
                    splits += event.kind == EventKind::split;
                    explosions += event.kind == EventKind::explosion;
                }
                check(round.events().size() == copy.events().size(), "event length differs");
                for (std::size_t j = 0; j < round.events().size(); ++j) {
                    const auto& a = round.events()[j]; const auto& b = copy.events()[j];
                    check(a.kind == b.kind && a.tick == b.tick && a.weapon == b.weapon &&
                          a.position.x == b.position.x && a.position.y == b.position.y &&
                          a.amount == b.amount && a.team == b.team, "event sequence differs");
                }
            }
            check(round.state_hash() == copy.state_hash(), "arsenal deterministic");
            check(round.active_team() == 1 || round.phase() == Phase::finished, "arsenal turn did not end");
            if (weapon == Weapon::charge) check(bounces > 0 && explosions == 1, "timed charge mechanics");
            else check(splits == 1 && explosions == 5 && peak_shots == 5, "burst mechanics");
            check(round.terrain().revision() > 0, "weapon should deform terrain");
            std::cout << weapon_name(weapon) << " bounces=" << bounces << " splits=" << splits
                      << " explosions=" << explosions << " simultaneous=" << peak_shots << '\n';
        }
        for (int teams : {2, 6}) {
            for (unsigned seed : {1u, 4u, 13u}) {
                ai.seed = seed;
                ai.teams = teams;
                ai.units_per_team = 2;
                Match round(ai);
                while (round.phase() != Phase::finished && round.tick() < 60000)
                    round.step();
                check(round.phase() == Phase::finished, "AI matrix must reach end of match");
                check(round.terrain().revision() > 0, "AI matrix must alter terrain");
                std::cout << "AI teams=" << teams << " seed=" << seed
                          << " ticks=" << round.tick() << " winner=" << round.winner()
                          << " terrain_edits=" << round.terrain().revision() << '\n';
            }
        }

        // Rules 28: the air strike drops four bombs 16 px apart (32 px on the 1920 scale) whose craters use the
        // reference call radius of 24 (12 px here); rules 27 keeps five fragment bombs of base radius 40.
        for (std::uint16_t rules : {27, 28}) {
            Config config;
            config.rules_version = rules;
            config.mode = MatchMode::practice;
            config.ai_opponents = false;
            config.seed = 7;
            Match match(config);
            Input idle;
            while (match.phase() != Phase::aiming) match.step(idle);
            for (int i = 0; i < 12 && match.weapon() != Weapon::airstrike; ++i) {
                Input next;
                next.change_weapon = true;
                match.step(next);
                match.step(idle);
            }
            check(match.weapon() == Weapon::airstrike, "air strike selectable");
            Input fire;
            fire.release = true;
            fire.has_target = true;
            fire.target_x = 480;
            fire.target_y = 300;
            match.step(fire);
            std::vector<double> radii;
            std::vector<double> xs;
            for (int i = 0; i < 4000 && match.turns_taken() == 0; ++i) {
                match.step(idle);
                for (const auto& e : match.events())
                    if (e.kind == EventKind::explosion) xs.push_back(e.position.x);
                for (const auto& b : match.blasts())
                    if (b.ticks == 18) radii.push_back(b.radius);
            }
            const std::size_t bombs = rules >= 28 ? 4 : 5;
            check(radii.size() >= bombs, "air strike detonates every bomb");
            for (std::size_t i = 0; i < bombs; ++i)
                check(radii[i] == (rules >= 28 ? 12.0 : 20.0), "air strike bomb radius follows the rules version");
            if (rules >= 28) {
                check(xs.size() >= 4, "air strike blast positions recorded");
                std::sort(xs.begin(), xs.end());
                xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
                check(xs.size() >= 4 && xs.back() - xs.front() >= 24.0, "air strike bombs are spread out");
            }
        }

        // Rules 31: three explosive barrels stand on the terrain in skirmish matches; rules 30 has none.
        {
            Config config;
            config.mode = MatchMode::skirmish;
            config.ai_opponents = false;
            config.seed = 7;
            config.rules_version = 30;
            check(Match(config).barrels().empty(), "rules 30 has no barrels");
            config.rules_version = 31;
            Match match(config);
            check(match.barrels().size() == 3, "rules 31 skirmish places three barrels");
            for (const auto& barrel : match.barrels())
                check(match.terrain().solid(static_cast<int>(barrel.position.x), static_cast<int>(barrel.position.y) + 8),
                      "barrel stands on the ground");
            config.mode = MatchMode::practice;
            check(Match(config).barrels().empty(), "no barrels outside skirmish");
            // A shell fired along the ground eventually hits something; the hash must include the barrels.
            Config other = config;
            other.mode = MatchMode::skirmish;
            Match a(other), b(other);
            Input idle;
            for (int i = 0; i < 600; ++i) { a.step(idle); b.step(idle); }
            check(a.state_hash() == b.state_hash(), "barrels are deterministic");
        }

        // Rules 32: three map mines in skirmish matches; rules 31 has none.
        {
            Config config;
            config.mode = MatchMode::skirmish;
            config.ai_opponents = false;
            config.seed = 7;
            config.rules_version = 31;
            check(Match(config).map_mines().empty(), "rules 31 has no map mines");
            config.rules_version = 32;
            Match match(config);
            check(match.map_mines().size() == 3, "rules 32 skirmish places three map mines");
            for (const auto& mine : match.map_mines())
                check(match.terrain().solid(static_cast<int>(mine.position.x), static_cast<int>(mine.position.y) + 5), "map mine rests on the ground");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
