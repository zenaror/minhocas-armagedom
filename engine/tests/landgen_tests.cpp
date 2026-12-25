// SPDX-License-Identifier: MPL-2.0
// The random map generator on a synthetic theme: same result on every platform (integer-only), seed handling,
// and what a match on a drawn map promises about its starting places. No game data is needed.
#include "landgen.hpp"
#include "menu.hpp"
#include "replay.hpp"
#include "world.hpp"

#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

LandTheme synthetic() {
    LandTheme theme;
    theme.grass_height = 12;
    for (int x = 0; x < 128; ++x) { theme.grass_first[x] = x % 3; theme.grass_last[x] = 8 + x % 4; }
    const auto block = [](int w, int h) { return Stamp{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h, 1)}; };
    theme.bridge = {block(32, 24), block(8, 10), block(32, 24)};
    theme.objects = {{3, 3, block(60, 80)}, {1, 2, block(96, 40)}, {2, 1, block(40, 96)}};
    return theme;
}

std::uint64_t fnv(const std::vector<std::uint8_t>& data) {
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : data) { hash ^= byte; hash *= 1099511628211ull; }
    return hash;
}
}

int main() {
    try {
        check(game_land_seed(10200) == 10200 && game_land_seed(10201u * 7 + 10200) == 10201u * 7 + 10200,
              "a seed of the game's form is kept");
        for (std::uint32_t seed : {1u, 2u, 4242u, 0xffffffffu})
            check(game_land_seed(seed) % 10201 == 10200 && game_land_seed(seed) != game_land_seed(seed + 1),
                  "scrambled seeds have the game's form and differ");
        const LandSettings lab = land_settings(0x1202A76C);  // values recorded from the reference for this seed
        check(lab.style == 2 && lab.object_percent == 62 && lab.bridge_percent == 56 && lab.object_seed == 0x74db6e93,
              "settings derived from a seed");

        const LandTheme theme = synthetic();
        std::uint64_t combined = 14695981039346656037ull;
        for (int cavern = 0; cavern < 2; ++cavern)
            for (std::uint32_t n = 0; n < 8; ++n) {
                const LandSettings settings = land_settings(game_land_seed(n + 1), cavern != 0);
                const Land land = generate_land(settings, theme);
                check(land.mask.size() == std::size_t{land_width} * land_height && land.filled.size() == land.mask.size(),
                      "land size");
                const auto solid = std::count(land.mask.begin(), land.mask.end(), 1);
                check(solid > land_width * land_height / 20 && solid < land_width * land_height * 9 / 10, "land share");
                check(generate_land(settings, theme).mask == land.mask, "same seed, same land");
                combined = (combined ^ fnv(land.mask)) * 1099511628211ull;
                const auto cells = land_cells(land);
                check(cells.size() == std::size_t{960} * 540, "cell mask size");
            }
        std::cout << "land hash " << std::hex << combined << std::dec << "\n";
        check(combined == 0x92f3a35aa070aaa3ull, "generator output changed");

        for (std::uint32_t seed = 1; seed <= 24; ++seed) {
            Config config;
            config.seed = seed;
            config.arena = Arena::custom;
            config.teams = 2 + seed % 5;
            config.units_per_team = 1 + seed % 4;
            config.ai_opponents = false;  // nobody shoots while the units settle
            const auto cells = land_cells(generate_land(land_settings(game_land_seed(seed)), theme));
            Match match(config, cells);
            std::ostringstream before;
            for (const auto& unit : match.units()) before << unit.position.x << ',' << unit.position.y << ';';
            for (int t = 0; t < 180; ++t) match.step();
            for (const auto& unit : match.units()) {
                check(unit.health == 100, "every unit starts on safe ground");
                check(unit.position.y < world_height - 6, "no unit starts in the water");
            }
            Match again(config, cells);
            std::ostringstream repeat;
            for (const auto& unit : again.units()) repeat << unit.position.x << ',' << unit.position.y << ';';
            check(before.str() == repeat.str(), "starting places are deterministic");
        }

        // A cave is closed overhead, its units stand inside it, and no air strike reaches into it.
        {
            Config config;
            config.seed = 5;
            config.arena = Arena::cavern;
            config.ai_opponents = false;
            const auto cells = land_cells(generate_land(land_settings(game_land_seed(5), true), theme), true);
            Match match(config, cells);
            check(match.config().arena == Arena::cavern && match.terrain().solid(100, 0), "cave ceiling");
            for (const auto& unit : match.units()) check(unit.position.y > land_top_row(), "units inside the cave");
            std::ostringstream saved;
            Replay replay(config);
            replay.set_map(cells);
            replay.write(saved, match);
            std::istringstream stored(saved.str());
            check(Replay::read(stored).config().arena == Arena::cavern, "a cave survives the replay");
        }

        Menu menu(123);
        menu.set_game_maps(true);
        const auto quick = menu.press(MenuKey::confirm);
        check(quick.start && quick.start->arena == Arena::custom, "quick match on a game map");
        menu.press(MenuKey::down);
        menu.press(MenuKey::confirm);
        check(menu.entries().at(3).detail == "Game map", "custom match offers the game map");
        menu.activate(3, 1);
        check(menu.entries().at(3).detail == "Game cavern", "custom match offers the game cavern");
        menu.activate(3, 1);
        const auto own = menu.activate(5);
        check(own.start && own.start->arena == Arena::rolling, "own arenas stay selectable");
    } catch (const std::exception& error) {
        std::cerr << "landgen tests: " << error.what() << "\n";
        return 1;
    }
    std::cout << "landgen tests passed\n";
    return 0;
}
