// SPDX-License-Identifier: MPL-2.0
// Mission and training files (written for these tests), their rules in a match and their replay.
#include "landgen.hpp"
#include "missions.hpp"
#include "replay.hpp"

#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

// A flat floor 100 picture pixels high across the whole land picture.
Image floor_picture() {
    Image land;
    land.width = 1920;
    land.height = 696;
    land.pixels.assign(static_cast<std::size_t>(land.width) * land.height, Pixel{0, 0, 0, 0});
    for (unsigned y = 500; y < 600; ++y)
        for (unsigned x = 0; x < land.width; ++x) land.pixels[static_cast<std::size_t>(y) * land.width + x] = {9, 9, 9, 255};
    return land;
}

const char* const mission_text = R"(
; a mission of our own
[Mission]
	WinningCondition=3
[Description]
	Name=1
[Options]
	TurnTime=30
	LandRetreatTime=2
	SuddenDeathWaterRise=20
[Enviroment]
	Wind=0
	LogicRandomSeed=77
[HumanTeam]
	NumberOfWorms=2
	Ammo_Bazooka=-1
	Ammo_Shotgun=2
	Delay_Shotgun=1
	Worm1_Energy=120
	Worm1_XPosition=200
	Worm1_YPosition=470
	Worm2_XPosition=300
	Worm2_YPosition=470
[CPUTeam1]
	TeamNameNumber=4
	TeamSkill=10
	NumberOfWorms=1
	AlliedGroup=1
	Ammo_Uzi=-1
	Worm1_Energy=40
	Worm1_ArtileryMode=1
	Worm1_NameNumber=2
	Worm1_XPosition=1600
	Worm1_YPosition=470
[Event0010]
	TypeOfEvent=1
	Turn=0
	PlaceWeapon_XPosition=1000
	PlaceWeapon_YPosition=470
	PlaceWeapon_OnGround=1
	PlaceWeapon_Vital=1
	PlaceWeapon_Contents=8
[Event0020]
	TypeOfEvent=13
	Turn=0
	PlaceMine_XPosition=1200
	PlaceMine_YPosition=470
	PlaceMine_OnGround=1
[Event0030]
	TypeOfEvent=7
	Turn=1
[Event0040]
	EventEnd=1
)";

const char* const training_text = R"(
[Mission]
	WinningCondition=0
[Options]
	RoundTime=-30
	WeaponsDontEndTurn=1
[HumanTeam]
	NumberOfWorms=1
	Ammo_Shotgun=-1
	Worm1_ArtileryMode=1
	Worm1_XPosition=200
	Worm1_YPosition=470
[Sequence0010]
	TypeOfEvent=3
	PlaceTarget_XPosition=600
	PlaceTarget_YPosition=488
[Sequence0020]
	TypeOfEvent=9
[Sequence0030]
	TypeOfEvent=3
	PlaceTarget_XPosition=800
	PlaceTarget_YPosition=488
[Sequence0040]
	TypeOfEvent=16
)";

void fire_flat(Match& match) {
    Input input;
    input.aim = -1;
    for (int t = 0; t < 42; ++t) match.step(input);  // level the gun
    input = {};
    input.charging = true;
    match.step(input);
    input = {};
    input.release = true;
    match.step(input);
}
}

int main() {
    try {
        bool cavern = true;
        const auto cells = mission_cells(floor_picture(), cavern);
        check(!cavern, "open sky");
        const int top = land_top_row();
        check(cells[static_cast<std::size_t>(top + 250) * world_width] && !cells[static_cast<std::size_t>(top + 249) * world_width],
              "picture cells");

        Mission mission = parse_mission(mission_text);
        const Scenario& scenario = *mission.scenario;
        check(mission.title == 1 && mission.seed == 77 && mission.scheme.turn_seconds == 30, "options");
        check(scenario.goal == Goal::collect_crate && scenario.teams.size() == 2 && scenario.teams[1].cpu, "teams");
        check(scenario.teams[0].units[0].energy == 120 && scenario.teams[1].units[0].stationary, "units");
        check(scenario.teams[0].units[0].x == 100 && scenario.teams[0].units[0].y == top + 235, "positions");
        check(scenario.teams[0].ammo[static_cast<std::size_t>(Weapon::shotgun)] == 2 &&
                  scenario.teams[0].ammo[static_cast<std::size_t>(Weapon::uzi)] == 0, "ammunition");
        check(scenario.events.size() == 3 && scenario.events[2].kind == ScenarioKind::flood &&
                  scenario.events[2].amount == 20 && mission.ignored_events.empty(), "events");

        {
            Match match(mission_config(mission, cavern), cells);
            check(match.units().size() == 4 && match.units()[1].health == 100 && match.units()[3].health == 0, "uneven teams");
            check(match.units()[0].position.y >= top + 250 - 9 && match.units()[0].position.y <= top + 250 - 6, "a unit drops to the ground");
            check(match.crates().size() == 1 && match.crates()[0].vital, "crate");
            check(!match.available(Weapon::shotgun) && match.ammo(Weapon::shotgun) == 2, "delayed");
            check(match.friendly(0, 0) && !match.friendly(0, 1) && match.team_is_cpu(1), "sides");
            const double water = match.water_level();
            for (int t = 0; t < 60 * 40 && match.turns_taken() == 0; ++t) match.step({});
            check(match.water_level() == water - 10.0, "the flood of turn one");

            Replay tape(match.config());
            tape.set_map(cells);
            Match recorded(tape.config(), cells);
            for (int t = 0; t < 600; ++t) {
                Input input;
                input.move = t < 100 ? 1 : 0;
                tape.advance(recorded, input);
            }
            std::stringstream file;
            tape.write(file, recorded);
            const Match restored = Replay::read(file).restore();
            check(restored.state_hash() == recorded.state_hash() && restored.config() == recorded.config(), "replay");
        }
        {   // Walking over the crate wins.
            auto near = std::make_shared<Scenario>(scenario);
            near->teams[0].units[0].x = 485;
            Mission close = mission;
            close.scenario = near;
            Match match(mission_config(close, cavern), cells);
            Input walk;
            walk.move = 1;
            for (int t = 0; t < 600 && !match.crates().empty(); ++t) match.step(walk);
            for (int t = 0; t < 60 * 60 && match.phase() != Phase::finished; ++t) match.step({});
            check(match.phase() == Phase::finished && match.winner() == 0, "mission won with the crate");
        }

        {   // The tools that work over time, on the flat floor.
            auto tools = std::make_shared<Scenario>(scenario);
            tools->events.clear();
            tools->goal = Goal::eliminate;
            for (const Weapon w : {Weapon::jetpack, Weapon::drill, Weapon::blowtorch})
                tools->teams[0].ammo[static_cast<std::size_t>(w)] = 3;
            Mission work = mission;
            work.scenario = tools;
            const auto ready = [&](Weapon weapon) {
                Match match(mission_config(work, cavern), cells);
                Input next;
                next.change_weapon = true;
                for (int t = 0; t < 120 && match.weapon() != weapon; ++t) match.step(next);
                check(match.weapon() == weapon, "tool selected");
                return match;
            };
            Input use;
            use.release = true;
            {
                Match match = ready(Weapon::jetpack);
                const double ground = match.units()[0].position.y;
                match.step(use);
                check(match.jetting() && match.ammo(Weapon::jetpack) == 2, "pack lit");
                Input up;
                up.aim = 1;
                for (int t = 0; t < 90; ++t) match.step(up);
                check(match.units()[0].position.y < ground - 40 && match.jet_fuel() == 510 && match.units()[0].angle == 50.0, "it flies");
                match.step(use);
                check(!match.jetting() && match.ammo(Weapon::jetpack) == 2, "switched off");
                match.step(use);
                check(match.jetting() && match.ammo(Weapon::jetpack) == 2, "lit again for free");
                for (int t = 0; t < 200; ++t) match.step(up);
                check(match.jet_fuel() == 310 && match.jet_tank() == 600, "fuel burns by thrust");
            }
            {
                Match match = ready(Weapon::drill);
                const double ground = match.units()[0].position.y;
                match.step(use);
                check(match.digging() && match.ammo(Weapon::drill) == 2, "drill started");
                for (int t = 0; t < 90; ++t) match.step({});
                match.step(use);  // fire again stops it
                const double depth = match.units()[0].position.y - ground;
                check(!match.digging() && depth > 10 && depth < 45 && match.units()[0].health == 120, "it bores down");
                check(match.phase() != Phase::aiming, "drilling ends the turn");
            }
            {
                Match match = ready(Weapon::blowtorch);
                Input level;
                level.aim = -1;
                for (int t = 0; t < 42; ++t) match.step(level);
                const Vec2 from = match.units()[0].position;
                match.step(use);
                for (int t = 0; t < 400 && match.digging(); ++t) match.step({});
                const Vec2 to = match.units()[0].position;
                check(to.x > from.x + 55 && to.x < from.x + 75 && std::fabs(to.y - from.y) < 4.0, "level tunnel");  // the reference cuts 135 of its px
            }
        }

        const Mission drill = parse_mission(training_text);
        check(drill.scenario->time_limit == 30 && drill.scenario->sequence.size() == 2 && !drill.scenario->scored, "training");
        {
            Match match(mission_config(drill, cavern), cells);
            check(match.targets().size() == 1, "first step");
            fire_flat(match);
            for (int t = 0; t < 240 && match.taken() == 0; ++t) match.step({});
            check(match.taken() == 1 && match.phase() != Phase::finished, "target taken, same turn goes on");
            for (int t = 0; t < 240 && match.phase() != Phase::aiming; ++t) match.step({});
            check(match.turns_taken() == 0 && match.targets().size() == 1 && match.targets()[0].position.x == 400, "next step");
            for (int t = 0; t < 60 * 40 && match.phase() != Phase::finished; ++t) match.step({});
            check(match.phase() == Phase::finished && match.winner() == 1 && match.elapsed_ticks() <= 30 * 60, "time runs out");
        }

        const auto strings = parse_strings("# note\nMISSION_NAME_1   \"One\"\nMISSION_DETAIL_1\n\t\"first \\\"line\\\"\\n\"\n\t\"second\"\nX \"y\"\n");
        check(strings.at("MISSION_NAME_1") == "One" && strings.at("MISSION_DETAIL_1") == "first \"line\"\nsecond" &&
                  strings.at("X") == "y", "strings");
        check(mission_land_path(1) == "Image/Chateau.img" && mission_land_path(6) == "Mission/mission6.img" &&
                  mission_land_path(17) == "Mission/mission17.img", "land paths");
        std::cout << "missions: ok\n";
    } catch (const std::exception& error) {
        std::cerr << "missions: " << error.what() << '\n';
        return 1;
    }
}
