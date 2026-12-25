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

}
