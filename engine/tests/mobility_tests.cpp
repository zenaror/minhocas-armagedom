// SPDX-License-Identifier: MPL-2.0
// Rules 56: the parachute, the bungee, the turning girder and the cavern roof, on a drawn map with a high ledge.
#include "world.hpp"

#include <cmath>
#include <iostream>
#include <memory>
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

// A flat floor and two teams of one, with plenty of the weapons named.
Match field(std::initializer_list<Weapon> stocked) {
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(world_width) * world_height, 0);
    for (int y = 400; y < world_height; ++y)
        for (int x = 0; x < world_width; ++x) cells[static_cast<std::size_t>(y) * world_width + x] = 1;
    Config config;
    config.units_per_team = 1;
    config.ai_opponents = false;
    config.scheme.energy = 250;
    for (const Weapon weapon : stocked) {
        config.scheme.ammo[static_cast<std::size_t>(weapon)] = 5;
        config.scheme.delay[static_cast<std::size_t>(weapon)] = 0;
    }
    Match match(config, cells);
    for (int t = 0; t < 60; ++t) match.step({});
    return match;
}

void hold(Match& match, Weapon weapon) {
    Input change;
    change.change_weapon = true;
    for (int t = 0; t < 200 && match.weapon() != weapon; ++t) match.step(change);
    check(match.weapon() == weapon, "weapon in hand");
}

Input at(Vec2 point) {
    Input input;
    input.release = input.has_target = true;
    input.target_x = static_cast<int>(point.x);
    input.target_y = static_cast<int>(point.y);
    return input;
}

void next_turn(Match& match) {
    const int turn = match.turns_taken();
    for (int t = 0; t < 6000 && match.phase() != Phase::finished &&
                    (match.turns_taken() == turn || match.phase() != Phase::aiming); ++t) match.step({});
}

// What a sheep strike by the second team takes from the first, after the first did `before`.
int struck(Weapon before, bool doubled) {
    Match match = field({Weapon::freeze, Weapon::skip, Weapon::sheepstrike, Weapon::doubledamage});
    hold(match, before);
    Input fire;
    fire.release = true;
    match.step(fire);
    next_turn(match);
    check(match.active_team() == 1, "the other team's turn");
    hold(match, Weapon::sheepstrike);
    if (doubled) {
        hold(match, Weapon::doubledamage);
        match.step(fire);
        check(match.doubled() && match.ammo(Weapon::doubledamage) == 4, "doubling spends one");
        match.step(fire);
        check(!match.doubled() && match.ammo(Weapon::doubledamage) == 5, "and can be taken back");
        match.step(fire);
        hold(match, Weapon::sheepstrike);
    }
    match.step(at(match.units()[0].position));
    next_turn(match);
    return 250 - match.units()[0].health;
}
// A floor and a roof within a rope's reach, the rope in hand.
Match roofed(int ropes, std::uint16_t rules = current_rules_version) {
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(world_width) * world_height, 0);
    for (int y = 0; y < world_height; ++y)
        if ((y >= 250 && y < 262) || y >= 400)
            for (int x = 0; x < world_width; ++x) cells[static_cast<std::size_t>(y) * world_width + x] = 1;
    Config config;
    config.units_per_team = 1;
    config.ai_opponents = false;
    config.rules_version = rules;
    config.scheme.ammo[static_cast<std::size_t>(Weapon::rope)] = ropes;
    config.scheme.delay[static_cast<std::size_t>(Weapon::rope)] = 0;
    config.arena = Arena::custom;
    auto scenario = std::make_shared<Scenario>();
    scenario->teams.resize(2);
    for (int team = 0; team < 2; ++team) {
        auto& side = scenario->teams[static_cast<std::size_t>(team)];
        side.alliance = team;
        ScenarioUnit unit;
        unit.x = 200 + 500 * team;
        unit.y = 385;
        side.units = {unit};
        side.ammo[static_cast<std::size_t>(Weapon::rope)] = ropes;
    }
    config.scenario = scenario;
    Match match(config, cells);
    for (int t = 0; t < 120; ++t) match.step({});
    hold(match, Weapon::rope);
    return match;
}

// One shot of the rope at the angle the worm aims, followed until it holds or gives up.
void shoot_rope(Match& match, double angle) {
    for (int t = 0; t < 200 && std::fabs(match.units()[match.active_unit()].angle - angle) > 1.0; ++t) {
        Input aim;
        aim.aim = angle > match.units()[match.active_unit()].angle ? 1 : -1;
        match.step(aim);
    }
    Input fire;
    fire.release = true;
    match.step(fire);
    for (int t = 0; t < 60 && match.units()[match.active_unit()].rope_extending; ++t) match.step({});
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
        {
            const int plain = struck(Weapon::skip, false), shielded = struck(Weapon::freeze, false);
            const int twice = struck(Weapon::skip, true);
            std::cout << "strike " << plain << " frozen " << shielded << " doubled " << twice << '\n';
            check(plain > 0 && shielded == 0, "a frozen worm is not hurt");
            check(twice > plain, "damage x2 hurts more");
        }
        {
            Match match = field({Weapon::madcow});
            hold(match, Weapon::madcow);
            Input fire;
            fire.release = true;
            match.step(fire);
            std::size_t most = 0;
            for (int t = 0; t < 120; ++t) {
                match.step({});
                most = std::max(most, match.projectiles().size());
            }
            check(match.ammo(Weapon::madcow) == 2 && most >= 2 && match.herd_left() == 0, "three cows, one after another");
            next_turn(match);
            check(match.turns_taken() == 1 && match.projectiles().empty(), "the herd goes off and the turn ends");
        }
        {
            Match match = field({Weapon::girderpack});
            hold(match, Weapon::girderpack);
            for (int k = 0; k < 5; ++k) {
                check(match.phase() == Phase::aiming && match.weapon() == Weapon::girderpack, "another girder");
                match.step(at({100.0 + 160.0 * k, 150.0}));
                check(match.terrain().solid(100 + 160 * k, 150), "laid");
            }
            check(match.ammo(Weapon::girderpack) == 4 && match.phase() != Phase::aiming, "five for one item, then the turn ends");
        }
        for (const Weapon weapon : {Weapon::carpetbomb, Weapon::molesquadron, Weapon::mbbomb, Weapon::mingvase}) {
            Match match = field({weapon});
            hold(match, weapon);
            const auto ground = match.terrain().revision();
            match.step(at({480.0, 400.0}));
            next_turn(match);
            check(match.terrain().revision() > ground && match.turns_taken() == 1, "it lands, goes off and ends the turn");
        }
        {  // two allied gunners behind a wall: they share their group's turns and shoot through the ground
            std::vector<std::uint8_t> cells(static_cast<std::size_t>(world_width) * world_height, 0);
            for (int y = 400; y < world_height; ++y)
                for (int x = 0; x < world_width; ++x) cells[static_cast<std::size_t>(y) * world_width + x] = 1;
            for (int y = 300; y < 400; ++y)
                for (int x = 470; x < 500; ++x) cells[static_cast<std::size_t>(y) * world_width + x] = 1;
            auto scenario = std::make_shared<Scenario>();
            scenario->teams.resize(3);
            const int places[3] = {600, 300, 340};
            for (int team = 0; team < 3; ++team) {
                auto& side = scenario->teams[static_cast<std::size_t>(team)];
                side.cpu = team > 0;
                side.alliance = team > 0 ? 1 : 0;
                ScenarioUnit unit;
                unit.x = places[team];
                unit.y = 380;
                if (team) unit.weapon = static_cast<int>(Weapon::uzi);
                side.units = {unit};
            }
            Config config;
            config.teams = 3;
            config.units_per_team = 1;
            config.arena = Arena::custom;
            config.scenario = scenario;
            Match match(config, cells);
            std::vector<int> order{match.active_team()};
            int shots = 0, turns = 0;
            for (int t = 0; t < 60 * 600 && turns < 4 && match.phase() != Phase::finished; ++t) {
                match.step({});
                for (const auto& event : match.events()) shots += event.kind == EventKind::launch;
                if (match.turns_taken() != turns) {
                    turns = match.turns_taken();
                    order.push_back(match.active_team());
                }
            }
            check(order == std::vector<int>({0, 1, 0, 2, 0}), "allied computer teams share their group's turns");
            check(shots == 2, "each gunner fires with the wall in the way");
        }
        {
            const auto hooked = [](const Match& m) { return m.units()[m.active_unit()].rope_hooked; };
            Input fire, reel;
            fire.release = true;
            reel.aim = 1;
            Match match = roofed(2);
            shoot_rope(match, 0);
            check(!hooked(match) && match.ammo(Weapon::rope) == 2, "a rope that misses costs nothing");
            shoot_rope(match, 88);
            check(hooked(match) && match.ammo(Weapon::rope) == 1, "a rope is spent when it takes hold");
            for (int t = 0; t < 18; ++t) match.step(reel);  // high enough to be airborne, too low to be hurt
            match.step(fire);
            check(!hooked(match) && !match.units()[match.active_unit()].rope_extending, "fire lets go without shooting again");
            shoot_rope(match, 88);
            check(hooked(match) && match.ammo(Weapon::rope) == 1, "a new shot from the air costs nothing");
            match.step(fire);
            for (int t = 0; t < 120; ++t) match.step({});
            shoot_rope(match, 88);
            check(hooked(match) && match.ammo(Weapon::rope) == 0, "after landing the next rope is another one");
            for (int t = 0; t < 18; ++t) match.step(reel);  // high enough to be airborne, too low to be hurt
            match.step(fire);
            check(match.weapon() == Weapon::rope, "the last rope stays in hand in the air");
            shoot_rope(match, 88);
            check(hooked(match), "and can be shot again");
            match.step(fire);
            for (int t = 0; t < 120; ++t) match.step({});
            check(match.weapon() != Weapon::rope, "on the ground it is gone");

            Match old = roofed(2, 56);
            shoot_rope(old, 0);
            check(old.ammo(Weapon::rope) == 1, "the earlier rules keep spending on every shot");
        }
        {
            const auto apex = [](Match& match, int presses) {
                const Vec2 from = match.units()[match.active_unit()].position;
                const auto unit = match.active_unit();
                Input jump;
                jump.high_jump = true;
                double top = from.y;
                for (int t = 0; t < 200; ++t) {
                    match.step(t < presses * 2 && t % 2 == 0 ? jump : Input{});
                    top = std::min(top, match.units()[unit].position.y);
                }
                check(match.units()[unit].grounded && match.units()[unit].health >= 100, "back on the floor unhurt");
                return std::pair<double, double>{from.y - top, (match.units()[unit].position.x - from.x) * match.units()[unit].facing};
            };
            Match up = field({}), flip = field({});
            const auto high = apex(up, 1);
            check(std::fabs(high.first - 17.5) < 2.0 && std::fabs(high.second) < 0.5, "the high jump goes straight up");
            const auto back = apex(flip, 2);
            check(std::fabs(back.first - 37.0) < 3.0 && back.second < -8.0 && back.second > -16.0, "the backflip goes higher and backwards");
        }
        {
            Input fire;
            fire.release = true;
            Match match = field({Weapon::shotgun});
            hold(match, Weapon::shotgun);
            const int team = match.active_team(), before = match.ammo(Weapon::shotgun);
            match.step(fire);
            for (int t = 0; t < 90; ++t) match.step({});
            check(match.second_shot() && match.active_team() == team && match.phase() == Phase::aiming, "the turn waits for the second barrel");
            hold(match, Weapon::shotgun);
            Input change;
            change.change_weapon = true;
            match.step(change);
            check(match.weapon() == Weapon::shotgun, "the weapon stays in hand between the two shots");
            match.step(fire);
            check(!match.second_shot() && match.ammo(Weapon::shotgun) == before - 1, "one round pays for both shots");
            for (int t = 0; t < 600 && match.active_team() == team; ++t) match.step({});
            check(match.active_team() != team, "the second shot ends the turn");
        }
        std::cout << "parachute, bungee, girder, cavern roof, new weapons, allied gunners, the rope, the jumps and both barrels verified\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
