// SPDX-License-Identifier: MPL-2.0
// Rules 55: ammunition, delays, retreat and energy in a match, the scheme file reader and the replay.
#include "replay.hpp"
#include "scheme.hpp"

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

Config two_players(const Scheme& scheme) {
    Config config;
    config.seed = 3;
    config.ai_opponents = false;
    config.units_per_team = 2;
    config.scheme = scheme;
    return config;
}

// Runs until the next turn begins (or the match ends).
void finish_turn(Match& match, const Input& input = {}) {
    const int team = match.active_team();
    for (int t = 0; t < 60 * 120 && match.phase() != Phase::finished &&
                    (match.active_team() == team || match.phase() != Phase::aiming); ++t)
        match.step(input);
}

void fire(Match& match) {
    Input input;
    input.charging = true;
    match.step(input);
    input = {};
    input.release = true;
    match.step(input);
}
}

int main() {
    try {
        Scheme scheme = standard_scheme();
        scheme.energy = 150;
        scheme.weapon_crates = scheme.health_crates = scheme.utility_crates = 0;
        scheme.ammo[static_cast<std::size_t>(Weapon::shell)] = 1;
        scheme.delay[static_cast<std::size_t>(Weapon::mortar)] = 1;
        {
            Match match(two_players(scheme));
            for (const auto& unit : match.units()) check(unit.health == 150, "starting energy");
            check(match.turn_ticks() == 45 * 60, "turn time from the scheme");
            check(match.weapon() == Weapon::shell && match.ammo(Weapon::shell) == 1, "first weapon");
            check(!match.available(Weapon::mortar) && match.delay_left(Weapon::mortar) == 1, "delayed weapon");
            check(!match.available(Weapon::banana), "no ammunition");
            fire(match);
            check(match.phase() == Phase::projectile && match.retreat_ticks() == 3 * 60, "retreat starts with the shot");
            const std::size_t shooter = match.active_unit();
            const double before = match.units()[shooter].position.x;
            Input walk;
            walk.move = 1;
            for (int t = 0; t < 20; ++t) match.step(walk);
            check(match.units()[shooter].position.x != before || match.units()[shooter].health < 150,
                  "the unit walks while retreating");
            finish_turn(match);
            check(match.active_team() == 1 && match.ammo(Weapon::shell) == 1, "each team has its own stock");
            fire(match);
            finish_turn(match);
            check(match.active_team() == 0 && match.ammo(Weapon::shell) == 0 && !match.available(Weapon::shell),
                  "ammunition is spent");
            check(match.weapon() != Weapon::shell && match.available(match.weapon()), "another weapon is held");
            check(match.available(Weapon::mortar) && match.delay_left(Weapon::mortar) == 0, "delay over");
            for (int n = 0; n < 80; ++n) {
                Input next;
                next.change_weapon = true;
                match.step(next);
                check(match.available(match.weapon()), "the cycle only offers what can be used");
            }
        }
        {   // Sudden death: after the round time every unit drops to one point and the water climbs each turn.
            Scheme quick = scheme;
            quick.round_minutes = 1;
            quick.water_rise = 3;
            Match match(two_players(quick));
            check(!match.sudden_death() && match.round_ticks() == 3600 && match.water_level() == world_height, "round clock");
            for (int turn = 0; turn < 4 && !match.sudden_death(); ++turn) finish_turn(match);
            check(match.sudden_death(), "sudden death after the round time");
            for (const auto& unit : match.units()) check(unit.health <= 1, "one point of energy");
            const double level = match.water_level();
            check(level == world_height - 22.5, "the water climbs");
            for (int turn = 0; turn < 40 && match.phase() != Phase::finished; ++turn) finish_turn(match);
            check(match.phase() == Phase::finished, "the water ends the match");
            quick.sudden_death = 0;
            Match draw(two_players(quick));
            for (int turn = 0; turn < 4 && draw.phase() != Phase::finished; ++turn) finish_turn(draw);
            check(draw.phase() == Phase::finished && draw.winner() == -1, "a round that simply ends is a draw");
        }
        {   // Crates: they drop at turn starts, land, and walking into one takes what it holds.
            for (const bool health : {false, true}) {
                Scheme crates = scheme;
                crates.weapon_crates = health ? 0 : 100;
                crates.health_crates = health ? 100 : 0;
                crates.crate_weight = weapon_table(0);
                crates.crate_weight[static_cast<std::size_t>(Weapon::banana)] = 3;
                std::vector<std::uint8_t> floor(static_cast<std::size_t>(world_width) * world_height, 0);
                std::fill(floor.begin() + 400 * world_width, floor.end(), std::uint8_t{1});
                Match match(two_players(crates), floor);
                check(match.crates().empty(), "no crate in the first turn");
                fire(match);
                finish_turn(match);
                check(match.crates().size() == 1 && !match.crates().front().landed, "a crate drops");
                check(match.crates().front().kind == (health ? CrateKind::health : CrateKind::weapon), "crate kind");
                const Crate crate = match.crates().front();
                const std::size_t walker = match.active_unit();
                const int energy = match.units()[walker].health;
                for (int t = 0; t < 40 * 60 && match.last_pickup().tick < 0 && match.active_unit() == walker; ++t) {
                    Input walk;
                    const double dx = crate.position.x - match.units()[walker].position.x;
                    walk.move = dx > 2 ? 1 : (dx < -2 ? -1 : 0);
                    match.step(walk);
                }
                if (match.last_pickup().tick < 0) std::cerr << "crate " << crate.position.x << " walker " << match.units()[walker].position.x << "," << match.units()[walker].position.y << " active " << match.active_unit() << "/" << walker << " crates " << match.crates().size() << (match.crates().empty() ? 0.0 : match.crates()[0].position.y) << " ticks " << match.turn_ticks() << "\n";
                // The falling crate may land on someone else first; whoever touched it has it.
                check(match.last_pickup().tick >= 0 && match.crates().empty(), "walking takes the crate");
                int gained = 0;
                for (const auto& unit : match.units()) gained += unit.health > energy ? unit.health - energy : 0;
                if (health) check(gained == crates.crate_health, "health added");
                else {
                    check(match.last_pickup().content == Weapon::banana, "the crate's weapon");
                    if (match.last_pickup().team == match.active_team())
                        check(match.ammo(Weapon::banana) == 1 && match.available(Weapon::banana), "weapon added");
                }
            }
        }
        {   // Replays carry the scheme.
            const Config config = two_players(scheme);
            Match match(config);
            Replay replay(config);
            Input input;
            input.charging = true;
            replay.advance(match, input);
            input = {};
            input.release = true;
            replay.advance(match, input);
            for (int t = 0; t < 600; ++t) replay.advance(match, {});
            std::ostringstream saved;
            replay.write(saved, match);
            std::istringstream stored(saved.str());
            const Replay read = Replay::read(stored);
            check(read.config().scheme == scheme, "scheme in the replay");
        }
        {   // A synthetic team file with two records.
            std::vector<std::uint8_t> data(11 + 2 * 2032, 0);
            data[0] = 'W'; data[1] = 'G'; data[2] = 'T'; data[5] = 2;
            const auto put = [&](std::size_t at, const std::string& value) { std::copy(value.begin(), value.end(), data.begin() + at); };
            put(11, "1-UP"); put(11 + 17, "Ada"); put(11 + 17 * 8, "Zed"); put(11 + 154, "English");
            put(11 + 2032, "CPU 1");
            const auto teams = parse_teams(data);
            check(teams.size() == 2 && teams[0].name == "1-UP" && teams[0].worms.size() == 8 && teams[0].worms[0] == "Ada" &&
                  teams[0].worms[7] == "Zed" && teams[0].speech_bank == "English" && teams[1].name == "CPU 1", "team file");
            data.resize(100);
            check(parse_teams(data).empty(), "truncated team file");
        }
        {   // A synthetic version 2 file.
            std::vector<std::uint8_t> data(41 + 64 * 4, 0);
            data[0] = 'S'; data[1] = 'C'; data[2] = 'H'; data[3] = 'M'; data[4] = 2;
            data[6] = 5; data[10] = 1; data[15] = 2; data[16] = 3; data[17] = 40; data[20] = 30;
            data[23] = 2; data[26] = 200; data[27] = 60; data[28] = 20;
            data[41] = 10; data[41 + 3 * 4] = 4; data[41 + 3 * 4 + 2] = 2; data[41 + 3 * 4 + 3] = 7;
            const auto parsed = parse_scheme(data);
            check(parsed && parsed->retreat_seconds == 5 && parsed->turn_seconds == 60 && parsed->round_minutes == 20 &&
                  parsed->energy == 200 && parsed->water_rise == 3 && parsed->weapon_crates == 40 &&
                  parsed->crate_health == 30 && parsed->mine_delay == 2, "settings read");
            const auto grenade = static_cast<std::size_t>(Weapon::charge);
            check(parsed->ammo[static_cast<std::size_t>(Weapon::shell)] == unlimited_ammo && parsed->ammo[grenade] == 4 &&
                  parsed->delay[grenade] == 2 && parsed->crate_weight[grenade] == 7 &&
                  parsed->ammo[static_cast<std::size_t>(Weapon::burst)] == 0, "weapons read");
            Config config = two_players(*parsed);
            validate_match_config(config);
            data.resize(data.size() - 1);
            check(!parse_scheme(data), "truncated file refused");
            data[0] = 'X';
            check(!parse_scheme(data), "other data refused");
        }
    } catch (const std::exception& error) {
        std::cerr << "scheme tests: " << error.what() << "\n";
        return 1;
    }
    std::cout << "scheme tests passed\n";
    return 0;
}
