// SPDX-License-Identifier: MPL-2.0
#include "scheme.hpp"

#include <algorithm>

namespace artillery {
namespace {
// Engine weapon for each entry of a scheme's weapon list, in the file's order; flame marks one we do not have.
constexpr Weapon none = Weapon::flame;
constexpr Weapon file_order[] = {
    Weapon::shell, Weapon::missile, Weapon::mortar, Weapon::charge, Weapon::cluster, Weapon::gascanister,
    Weapon::molotov, Weapon::banana, Weapon::handgun, Weapon::shotgun, Weapon::uzi, Weapon::minigun, Weapon::longbow,
    Weapon::airstrike, Weapon::napalm, Weapon::mine, Weapon::firepunch, Weapon::dragonball, Weapon::kamikaze,
    Weapon::prod, Weapon::axe, Weapon::blowtorch, Weapon::drill, Weapon::girder, Weapon::rope, Weapon::parachute,
    Weapon::bungee, Weapon::teleport, Weapon::dynamite, Weapon::sheep, Weapon::bat, Weapon::flamethrower,
    Weapon::pigeon, Weapon::madcow, Weapon::holy, Weapon::oldwoman, Weapon::sheeplauncher, Weapon::supersheep,
    Weapon::molebomb, Weapon::jetpack, Weapon::lowgravity, Weapon::laser, Weapon::fastwalk, Weapon::invisible,
    Weapon::doubledamage, Weapon::freeze, Weapon::superbanana, Weapon::minestrike, Weapon::girderpack,
    Weapon::earthquake, Weapon::scales, Weapon::mingvase, Weapon::carpetbomb, Weapon::magicbullet,
    Weapon::nuclear, Weapon::selectworm, Weapon::sanctuary, Weapon::molesquadron, Weapon::mbbomb,
    Weapon::donkey, Weapon::suicidebomber, Weapon::sheepstrike, Weapon::mailstrike, Weapon::armageddon};
constexpr std::size_t header = 41, listed = sizeof(file_order) / sizeof(file_order[0]);
static_assert(listed == 64, "the reference lists 64 weapons");

int bounded(int value, int low, int high) { return std::clamp(value, low, high); }
}

Scheme standard_scheme() {
    Scheme s;
    s.turn_seconds = 45;
    s.retreat_seconds = 3;
    s.round_minutes = 15;
    s.sudden_death = 2;
    s.water_rise = 2;
    s.weapon_crates = 20;
    s.health_crates = 10;
    s.utility_crates = 10;
    s.mine_delay = 3;
    s.ammo = weapon_table(0);
    const auto give = [&](Weapon weapon, int count, int delay = 0, int weight = 1) {
        const auto i = static_cast<std::size_t>(weapon);
        s.ammo[i] = static_cast<std::uint8_t>(count);
        s.delay[i] = static_cast<std::uint8_t>(delay);
        s.crate_weight[i] = static_cast<std::uint8_t>(weight);
    };
    for (const auto weapon : {Weapon::shell, Weapon::charge, Weapon::shotgun, Weapon::handgun, Weapon::uzi,
                              Weapon::firepunch, Weapon::dragonball, Weapon::prod})
        give(weapon, unlimited_ammo, 0, 0);
    give(Weapon::mortar, 5); give(Weapon::cluster, 4); give(Weapon::missile, 2, 1); give(Weapon::longbow, 2);
    give(Weapon::molotov, 2); give(Weapon::gascanister, 1, 1); give(Weapon::airstrike, 1, 4); give(Weapon::napalm, 1, 6);
    give(Weapon::mine, 2); give(Weapon::dynamite, 1); give(Weapon::sheep, 1); give(Weapon::bat, 1);
    give(Weapon::kamikaze, 1); give(Weapon::axe, 2); give(Weapon::blowtorch, 3); give(Weapon::drill, 3);
    give(Weapon::girder, 3); give(Weapon::rope, 5); give(Weapon::parachute, 2); give(Weapon::bungee, 2);
    give(Weapon::teleport, 2); give(Weapon::selectworm, 2);
    // Only from crates, as in most of the game's schemes.
    for (const auto weapon : {Weapon::madcow, Weapon::mingvase, Weapon::carpetbomb, Weapon::sheepstrike,
                              Weapon::molesquadron, Weapon::girderpack, Weapon::freeze})
        give(weapon, 0);
    // Only from crates.
    for (const auto weapon : {Weapon::banana, Weapon::holy, Weapon::pigeon, Weapon::supersheep, Weapon::flamethrower,
                              Weapon::sheeplauncher, Weapon::jetpack, Weapon::lowgravity, Weapon::laser})
        give(weapon, 0);
    return s;
}

std::optional<Scheme> parse_scheme(const std::vector<std::uint8_t>& data) {
    if (data.size() < header || data[0] != 'S' || data[1] != 'C' || data[2] != 'H' || data[3] != 'M' || data[4] < 1)
        return std::nullopt;
    const std::size_t count = data[4] == 1 ? 45 : listed;
    if (data.size() < header + count * 4) return std::nullopt;
    Scheme s;
    s.retreat_seconds = bounded(data[6], 0, 60);
    s.fall_damage = data[10] != 0;
    s.sudden_death = bounded(data[15], 0, 3);
    s.water_rise = bounded(data[16], 0, 3);
    s.weapon_crates = bounded(data[17], 0, 100);
    s.health_crates = bounded(data[19], 0, 100);
    s.crate_health = data[20];
    s.utility_crates = bounded(data[21], 0, 100);
    s.mine_delay = bounded(data[23], 0, 10);
    s.energy = bounded(data[26], 1, 255);
    s.turn_seconds = data[27] == 0 || data[27] > 127 ? 255 : data[27];  // high values mean no limit
    s.round_minutes = data[28] > 127 ? 1 : data[28];                    // high values count seconds there
    s.ammo = weapon_table(0);
    for (std::size_t i = 0; i < count; ++i) {
        if (file_order[i] == none) continue;
        const auto weapon = static_cast<std::size_t>(file_order[i]);
        const std::uint8_t* entry = data.data() + header + i * 4;  // ammunition, power, delay, crate weight
        s.ammo[weapon] = static_cast<std::uint8_t>(std::min<int>(entry[0], unlimited_ammo));
        s.delay[weapon] = entry[2];
        s.crate_weight[weapon] = entry[3];
    }
    return s;
}

Weapon scheme_weapon(int number) {
    if (number < 1 || number > static_cast<int>(listed) || file_order[number - 1] == none) return Weapon::shell;
    return file_order[number - 1];
}

std::vector<TeamRoster> parse_teams(const std::vector<std::uint8_t>& data) {
    constexpr std::size_t first = 11, record = 2032, field = 17, worms = 8, bank_at = field * (worms + 1) + 1;
    std::vector<TeamRoster> teams;
    if (data.size() < first || data[0] != 'W' || data[1] != 'G' || data[2] != 'T') return teams;
    const auto text = [&](std::size_t at, std::size_t length) {
        std::string value;  // the file is in the Windows code page; only printable ASCII is kept
        for (std::size_t i = 0; i < length && data[at + i]; ++i)
            value += data[at + i] >= 32 && data[at + i] < 127 ? static_cast<char>(data[at + i]) : '?';
        return value;
    };
    const std::size_t count = std::min<std::size_t>(data[5], (data.size() - first) / record);
    for (std::size_t n = 0; n < count; ++n) {
        const std::size_t at = first + n * record;
        TeamRoster team;
        team.name = text(at, field);
        for (std::size_t w = 0; w < worms; ++w) team.worms.push_back(text(at + field * (w + 1), field));
        team.cpu_level = data[at + bank_at - 1];
        team.speech_bank = text(at + bank_at, 32);
        teams.push_back(std::move(team));
    }
    return teams;
}

}
