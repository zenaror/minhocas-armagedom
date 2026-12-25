// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"

#include <optional>
#include <string>
#include <vector>

namespace artillery {

struct NamedScheme {
    std::string name;
    Scheme scheme;
};

// Our own settings for a normal match, used when the player's schemes are not available.
Scheme standard_scheme();

// Reads a reference scheme file (.wsc): "SCHM", a version byte, 36 settings, then four bytes for each of its 45
// (version 1) or 64 (version 2 and later) weapons. Returns nothing when the data is not such a file. Weapons the
// engine does not have are ignored.
std::optional<Scheme> parse_scheme(const std::vector<std::uint8_t>& data);

// A team as the player's team file (User/Teams/WG.WGT) keeps it.
struct TeamRoster {
    std::string name;
    std::vector<std::string> worms;  // eight names
    std::string speech_bank;         // may name a bank that is not installed
    int cpu_level = 0;               // 0 for a team the player plays
};

// Reads a reference team file: "WGT", a header of 11 bytes and records of 2032 bytes whose first fields are the
// team name, eight worm names (17 bytes each, zero ended), the CPU level and the speech bank. Empty when the
// data is not such a file.
// The weapon with this number in the game's own order (1 = bazooka), or the bazooka when there is none here.
Weapon scheme_weapon(int number);

std::vector<TeamRoster> parse_teams(const std::vector<std::uint8_t>& data);

}
