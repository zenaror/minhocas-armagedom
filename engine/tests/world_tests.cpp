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
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
