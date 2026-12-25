// SPDX-License-Identifier: MPL-2.0
// Rules 56: the parachute, the bungee, the turning girder and the cavern roof, on a drawn map with a high ledge.
#include "world.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

// A platform at the left, high over a floor; each team has one unit, the first on the platform.
Match ledge(Weapon held, std::uint16_t rules = current_rules_version) {
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(world_width) * world_height, 0);
    for (int y = 150; y < 170; ++y)
        for (int x = 0; x < 120; ++x) cells[static_cast<std::size_t>(y) * world_width + x] = 1;
    for (int y = 450; y < world_height; ++y)
        for (int x = 0; x < world_width; ++x) cells[static_cast<std::size_t>(y) * world_width + x] = 1;
    Config config;
    config.units_per_team = 1;
    config.ai_opponents = false;
    config.rules_version = rules;
    config.scheme.ammo[static_cast<std::size_t>(held)] = 5;
    config.scheme.delay[static_cast<std::size_t>(held)] = 0;
    Match match(config, cells);
    for (int t = 0; t < 30; ++t) match.step({});
    Input change;
    change.change_weapon = true;
    for (int t = 0; t < 200 && match.weapon() != held; ++t) match.step(change);
    check(match.weapon() == held, "weapon in hand");
    check(match.units()[0].position.y < 150, "starts on the platform");
    return match;
}

void walk_off(Match& match) {
    Input right;
    right.move = 1;
    for (int t = 0; t < 600 && match.units()[0].position.x < 135 && !match.on_bungee(); ++t) match.step(right);
}
}  // namespace

int main() {
    try {
        {
            Match match = ledge(Weapon::shell);
            walk_off(match);
            for (int t = 0; t < 240; ++t) match.step({});
            check(match.units()[0].health < 100, "the drop hurts without help");
        }
        {
            Match match = ledge(Weapon::parachute);
            walk_off(match);
            bool opened = false;
            for (int t = 0; t < 1500 && !match.units()[0].grounded; ++t) {
                match.step({});
                opened = opened || match.parachuting();
                if (match.parachuting()) check(match.units()[0].vertical_velocity < 320, "the canopy slows the fall");
            }
            check(opened && !match.parachuting() && match.units()[0].health == 100, "it opens by itself and lands softly");
            check(match.phase() == Phase::aiming, "the turn goes on");
        }
        {
            Match match = ledge(Weapon::bungee);
            walk_off(match);
            check(match.on_bungee() && std::fabs(match.bungee_anchor().y - 141) < 12, "hooked at the ledge");
            double lowest = 0;
            for (int t = 0; t < 900; ++t) {
                match.step({});
                lowest = std::max(lowest, match.units()[0].position.y);
            }
            check(match.on_bungee() && match.units()[0].health == 100 && lowest < 500 && match.units()[0].position.y > 250,  // a map mine may dig under it
                  "it hangs under the ledge without falling");
            Input fire;
            fire.release = true;
            match.step(fire);
            check(!match.on_bungee(), "fire lets go");
        }
        {
            Match match = ledge(Weapon::girder);
            const double level = match.girder_angle();
            check(level == 0.0 && match.girder_length() == 70.0, "starts long and level");
            Input turn;
            turn.move = 1;
            for (int t = 0; t < 10; ++t) match.step(turn);
            check(std::fabs(match.girder_angle() - std::acos(-1.0) / 8.0) < 1e-9 && match.units()[0].position.x < 80,
                  "a held key turns it once and the worm stays");
            check(!match.girder_fits(60, 150) && match.girder_fits(400, 250), "only over nothing");
            Input place;
            place.release = place.has_target = true;
            place.target_x = 60;
            place.target_y = 160;
            match.step(place);
            check(match.phase() == Phase::aiming, "a refused place spends nothing");
            place.target_x = 400;
            place.target_y = 250;
            match.step(place);
            check(match.terrain().solid(400, 250) && !match.terrain().solid(400, 300) && match.retreat_ticks() == 0,
                  "laid, and no time to walk after");
        }
        {
            Terrain terrain(std::vector<std::uint8_t>(static_cast<std::size_t>(world_width) * world_height, 1));
            terrain.set_ceiling(4);
            terrain.carve({100.0, 2.0}, 20.0);
            check(terrain.solid(100, 3) && !terrain.solid(100, 10), "only the strip of the roof stays");
        }
        std::cout << "parachute, bungee, girder and cavern roof verified\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
