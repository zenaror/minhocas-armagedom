// SPDX-License-Identifier: MPL-2.0
#include "menu.hpp"
#include "menu_layout.hpp"
#include "replay.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace artillery;
void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

// The rectangles the screen is drawn from are the ones clicks are tested against.
void layout_checks() {
    const auto inside = [](const MenuLayout& layout) {
        for (std::size_t i = 0; i < layout.boxes.size(); ++i) {
            const MenuRect& a = layout.boxes[i].rect;
            check(a.x >= 0 && a.y >= 0 && a.x + a.w <= 960 && a.y + a.h <= 540, "box on screen");
            for (std::size_t j = i + 1; j < layout.boxes.size(); ++j) {
                const MenuRect& b = layout.boxes[j].rect;
                check(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y, "boxes apart");
            }
        }
    };
    const auto centre = [](const MenuLayout& layout, std::size_t index) {
        const MenuRect& r = layout.box_of(index)->rect;
        return menu_hit(layout, r.x + r.w / 2, r.y + r.h / 2);
    };
    Menu menu(7);
    std::vector<MenuEntry> missions, trainings;
    for (int i = 0; i < 33; ++i) missions.push_back({"mission " + std::to_string(i), "difficulty 1"});
    for (int i = 0; i < 14; ++i) trainings.push_back({"training " + std::to_string(i), "Not completed"});
    menu.set_missions(missions, 0);
    menu.set_trainings(trainings);
    MenuLayout home = menu_layout(menu, 0);
    inside(home);
    check(home.grid && home.boxes.size() == menu.entries().size() && home.list.empty(), "everything on the home page at once");
    for (std::size_t i = 0; i < menu.entries().size(); ++i) check(centre(home, i).found && centre(home, i).index == i, "home click");
    // Arrows reach every entry of the home page from the first one.
    std::vector<bool> seen(menu.entries().size(), false);
    std::vector<std::size_t> open{0};
    while (!open.empty()) {
        const std::size_t at = open.back();
        open.pop_back();
        if (seen[at]) continue;
        seen[at] = true;
        for (const MenuKey key : {MenuKey::up, MenuKey::down, MenuKey::left, MenuKey::right}) open.push_back(menu_step(home, at, key));
    }
    for (const bool reached : seen) check(reached, "arrows reach every home entry");

    menu.activate(2);  // missions
    check(menu.page() == MenuPage::missions, "missions page");
    MenuLayout list = menu_layout(menu, 0);
    inside(list);
    check(list.first == 0 && list.shown == 10 && list.total == 33 && !list.scrollbar.empty(), "long list scrolls");
    check(centre(list, 33).index == 33, "back is always on screen");
    menu.focus(20);
    list = menu_layout(menu, list.first);
    check(list.first == 11 && list.box_of(20), "the focus is kept in view");
    menu.focus(15);  // moving within what is shown does not move the list
    list = menu_layout(menu, list.first);
    check(list.first == 11, "the list stays put under the pointer");
    menu.focus(33);
    check(menu_layout(menu, list.first).first == 11, "back keeps the place");
    menu.focus(0);
    menu.press(MenuKey::confirm);
    check(menu.page() == MenuPage::briefing, "briefing opens");
    const MenuLayout briefing = menu_layout(menu, 0);
    inside(briefing);
    check(!menu_hit(briefing, 476, 155).found && !menu_hit(briefing, 700, 300).found, "clicking the text does nothing");
    const auto start = centre(briefing, 0), back = centre(briefing, 1);
    check(start.found && start.index == 0 && back.found && back.index == 1, "briefing buttons");
    for (const std::size_t index : {0u, 1u}) {  // every pixel of a button, edges included
        const MenuRect r = briefing.box_of(index)->rect;
        check(menu_hit(briefing, r.x, r.y).index == index && menu_hit(briefing, r.x + r.w - 1, r.y + r.h - 1).index == index &&
              !menu_hit(briefing, r.x - 1, r.y).found && !menu_hit(briefing, r.x, r.y + r.h).found, "button edges");
    }
    check(menu_step(briefing, 0, MenuKey::left) == 1 && menu_step(briefing, 1, MenuKey::right) == 0, "briefing arrows");
    check(menu.activate(start.index).mission.has_value(), "start by click");
    menu.activate(back.index);
    check(menu.page() == MenuPage::missions, "back by click");

    menu.home();
    menu.activate(1);
    check(menu.page() == MenuPage::custom, "custom page");
    const MenuLayout custom = menu_layout(menu, 0);
    inside(custom);
    const MenuBox& teams = *custom.box_of(0);
    check(menu_hit(custom, teams.less.x + 2, teams.less.y + 2).adjustment == -1 &&
          menu_hit(custom, teams.more.x + 2, teams.more.y + 2).adjustment == 1 &&
          menu_hit(custom, teams.rect.x + 4, teams.rect.y + 4).adjustment == 0, "arrows of an adjustable row");
    menu.set_options(55, false);
    check(menu.music_volume() == 55 && !menu.effects_enabled(), "stored options apply");
}

int main() {
    try {
        Menu menu(123);
        auto quick = menu.press(MenuKey::confirm);
        check(quick.start && quick.start->teams == 2 && quick.start->ai_opponents &&
              quick.start->mode == MatchMode::skirmish, "quick match");
        const auto next = menu.press(MenuKey::confirm);
        check(next.start && next.start->seed != quick.start->seed, "quick seed changes");
        menu.press(MenuKey::down);
        menu.press(MenuKey::confirm);
        check(menu.page() == MenuPage::custom && menu.entries().size() == 7, "custom menu");
        menu.press(MenuKey::left); // wraps 2 -> 6
        menu.activate(1, 1); // 2 -> 3 units
        menu.activate(2, 1); // local players
        menu.activate(3, 1); // basin
        const auto custom = menu.activate(5);
        check(custom.start && custom.start->teams == 6 && custom.start->units_per_team == 3 &&
              !custom.start->ai_opponents && custom.start->arena == Arena::basin, "custom settings propagate");
        Match multiplayer(*custom.start);
        check(multiplayer.units().size() == 18, "selected teams in simulation");
        Terrain original(123), basin(123, Arena::basin), ridges(123, Arena::ridges);
        check(original.cells() != basin.cells() && original.cells() != ridges.cells() &&
              basin.cells() != ridges.cells(), "arena styles differ");
        Terrain islands(123, Arena::islands), caverns(123, Arena::caverns);
        check(islands.cells() != original.cells() && caverns.cells() != original.cells() &&
              islands.cells() != caverns.cells(), "new arena styles differ");
        for (Arena style : {Arena::islands, Arena::caverns}) {
            Config config;
            config.seed = 9; config.teams = 2; config.units_per_team = 2; config.arena = style;
            Match first(config), second(config);
            for (int i = 0; i < 900; ++i) { first.step(Input{}); second.step(Input{}); }
            check(first.state_hash() == second.state_hash(), "new arena deterministic");
            for (const auto& unit : first.units())
                check(unit.position.y >= 0 && unit.position.y < world_height + 200, "units stay in world");
        }
        menu.press(MenuKey::back);
        check(menu.page() == MenuPage::home, "back returns home");
        {
            Menu missions(5);
            missions.activate(3);
            check(missions.entries().size() == 13, "twelve challenges plus back");
            for (std::size_t i = 0; i < 12; ++i) {
                const auto picked = missions.activate(i);
                check(picked.start && picked.start->mode == MatchMode::challenge, "challenge starts");
                Match match(*picked.start);
                for (int tick = 0; tick < 300; ++tick) match.step(Input{});
            }
        }
        {
            Menu ffa(5);
            const auto big = ffa.activate(5);
            check(big.start && big.start->teams == 4 && big.start->ai_opponents, "free-for-all quick match");
            Match match(*big.start);
            check(match.units().size() == 8, "four teams deployed");
        }
        {
            Menu campaign(5);
            campaign.activate(7);
            check(campaign.page() == MenuPage::campaign && campaign.entries().size() == Menu::campaign_size() + 1, "campaign page");
            check(campaign.entries()[0].detail.rfind("Next", 0) == 0 && campaign.entries()[1].detail.rfind("Locked", 0) == 0,
                  "first mission open, second locked");
            check(!campaign.activate(1).start, "locked mission does not start");
            const auto first = campaign.activate(0);
            check(first.start && first.campaign_mission && *first.campaign_mission == 0 && first.start->mode == MatchMode::challenge,
                  "mission 1 starts as a challenge");
            campaign.set_campaign_progress(3);
            check(campaign.entries()[2].detail.rfind("Cleared", 0) == 0 && campaign.entries()[3].detail.rfind("Next", 0) == 0,
                  "progress marks cleared and next");
            std::size_t objectives = 0, locks = 0;
            for (std::size_t i = 0; i < Menu::campaign_size(); ++i) {
                campaign.set_campaign_progress(Menu::campaign_size());
                const auto mission = campaign.activate(i);
                check(mission.start.has_value(), "every mission playable when unlocked");
                Match match(*mission.start);
                for (int t = 0; t < 120; ++t) match.step({});
                objectives += mission.start->objective != 0;
                locks += mission.start->weapon_lock != 0;
            }
            check(objectives == 4 && locks == 2, "campaign mixes objectives and weapon locks");
            campaign.press(MenuKey::back);
            Menu home(5);
            home.set_campaign_progress(5);
            check(home.entries()[7].detail == "5 of 12 missions cleared", "home shows campaign progress");
            check(home.entries()[8].label == "Exit", "exit follows campaign");
        }
        {
            Menu options(5);
            options.activate(6);
            check(options.page() == MenuPage::options && options.entries().size() == 3, "options page");
            options.activate(0, 1);
            options.activate(0, 1);
            check(options.music_volume() == 45, "music volume steps");
            options.activate(1, 1);
            check(!options.effects_enabled(), "effects toggle");
            options.activate(2);
            check(options.page() == MenuPage::home, "options back");
        }
        const auto training = menu.activate(2);
        check(training.start && training.start->mode == MatchMode::practice, "practice configuration");
        Match practice(*training.start);
        for (int i = 0; i < 1300; ++i) practice.step();
        check(practice.active_team() == 0 && practice.turn_ticks() == 1200, "unlimited practice timer");
        Input launch; launch.release = true; practice.step(launch);
        for (int i = 0; i < 800 && practice.phase() != Phase::aiming && practice.phase() != Phase::finished; ++i)
            practice.step();
        check(practice.phase() == Phase::aiming && practice.active_team() == 0 && practice.turns_taken() == 1,
              "practice targets do not take turns");

        menu.activate(3);
        check(menu.page() == MenuPage::challenges, "challenge selection");
        const auto selected = menu.activate(0);
        check(selected.start && selected.start->mode == MatchMode::challenge &&
              selected.start->arena == Arena::ridges && selected.start->turn_limit == 4, "challenge configuration");
        // The scripted shot below was tuned under rules 8; the menu itself builds current rules.
        check(selected.start->rules_version == current_rules_version, "menu builds current rules");
        Config scripted = *selected.start;
        scripted.rules_version = 8;
        Match precision(scripted);
        Replay successful(scripted);
        Input aim;
        aim.aim = -1;
        for (int i = 0; i < 5; ++i) successful.advance(precision, aim);
        Input charge;
        charge.charging = true;
        for (int i = 0; i < 46; ++i) successful.advance(precision, charge);
        Input fire;
        fire.release = true;
        successful.advance(precision, fire);
        while (precision.turns_taken() == 0 && precision.phase() != Phase::finished && precision.tick() < 1000)
            successful.advance(precision, {});
        check(precision.phase() == Phase::finished && precision.winner() == 0 && precision.turns_taken() == 1,
              "challenge can be won through a valid launch");
        std::ostringstream success_output(std::ios::binary);
        successful.write(success_output, precision);
        std::istringstream success_input(success_output.str(), std::ios::binary);
        check(Replay::read(success_input).restore().state_hash() == precision.state_hash(),
              "winning scenario replays");
        Config short_round = scripted;
        short_round.turn_limit = 2;
        Match challenge(short_round);
        Replay tape(short_round);
        while (challenge.phase() != Phase::finished && challenge.tick() < 3000) tape.advance(challenge, {});
        check(challenge.phase() == Phase::finished && challenge.winner() == 1 &&
              challenge.turns_taken() == 2, "challenge fails at turn limit");
        std::ostringstream output(std::ios::binary);
        tape.write(output, challenge);
        std::istringstream input(output.str(), std::ios::binary);
        auto restored = Replay::read(input).restore();
        check(restored.state_hash() == challenge.state_hash() && restored.config() == challenge.config(),
              "challenge replay retains scenario and outcome");
        menu.press(MenuKey::back);
        check(menu.page() == MenuPage::home, "back from challenges");
        check(menu.entries()[4].label == "Replays" && menu.entries()[4].detail == "None recorded yet",
              "replay library starts empty");
        menu.activate(4);
        check(menu.page() == MenuPage::home, "empty library does not open");
        menu.set_replays({{"first", "2 teams"}, {"second", "3 teams"}});
        check(menu.entries()[4].detail == "2 recorded", "library count shown");
        menu.activate(4);
        check(menu.page() == MenuPage::replays && menu.entries().size() == 3, "library page lists items plus back");
        const auto picked = menu.activate(1);
        check(picked.play_replay && *picked.play_replay == 1 && !picked.start, "picking a replay returns its index");
        menu.activate(2);
        check(menu.page() == MenuPage::home, "library back");
        check(menu.press(MenuKey::back).quit, "home exit");
        layout_checks();
        std::cout << "Quick / custom 6x3 / practice unlimited / challenge limit and replay verified\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
