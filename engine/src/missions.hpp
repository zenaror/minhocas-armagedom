// SPDX-License-Identifier: MPL-2.0
// Reader for the player's own mission files (DATA/Mission/*.wam, with their land pictures). Nothing from those
// files is part of the engine; without them there are no missions.
#pragma once

#include "resources.hpp"
#include "world.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace artillery {

struct Mission {
    int number = 0;      // place in the campaign, 1 onward
    int title = 0;       // index of the game's own mission name and briefing strings
    int difficulty = 0;
    std::uint32_t seed = 0;
    Scheme scheme;
    std::shared_ptr<const Scenario> scenario;
    std::vector<int> ignored_events;  // event types of the file that this engine does not reproduce
    std::vector<std::pair<int, int>> story;  // messages of the story: turn and index of the game's EVENTTEXT string
};

// The game shows some entries (hints, easier supplies) only after that many failures of the mission.
constexpr int all_attempts = 999999;
// Throws std::runtime_error when the text is not a playable mission. `attempts` is how often it has been lost.
Mission parse_mission(std::string_view text, int attempts = 0);

// Where the reference takes a mission's land from: a picture of its Image folder for most titles, else
// Mission/mission<title>.img (the names are compared without case).
std::string mission_land_path(int title);

// The land picture of a mission (two pixels per cell, palette index 0 = air) as world cells, and whether it is
// closed overhead like a cavern.
std::vector<std::uint8_t> mission_cells(const Image& land, bool& cavern);

Config mission_config(const Mission& mission, bool cavern);

// The game's text file: KEY "value", where a value may continue over several quoted lines.
std::map<std::string, std::string> parse_strings(std::string_view text);

}
