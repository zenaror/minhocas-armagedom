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
        check(game.projectile().has_value(), "release launches projectile");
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
