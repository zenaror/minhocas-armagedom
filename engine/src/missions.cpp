// SPDX-License-Identifier: MPL-2.0
#include "missions.hpp"

#include "landgen.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace artillery {
namespace {
std::string lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return result;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

using Section = std::map<std::string, std::string>;  // keys in lower case

int number(const Section& section, const std::string& key, int missing = 0) {
    const auto found = section.find(key);
    if (found == section.end()) return missing;
    int sign = 1, value = 0;
    std::size_t i = 0;
    const std::string& text = found->second;
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) sign = text[i++] == '-' ? -1 : 1;
    if (i >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i]))) return missing;
    for (; i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) && value < 100000000; ++i)
        value = value * 10 + (text[i] - '0');
    return sign * value;
}

// Mission files call the weapons by these names, with whatever capitals.
struct Named {
    const char* name;
    Weapon weapon;
};
constexpr Named weapon_names[] = {
    {"bazooka", Weapon::shell}, {"homingmissile", Weapon::missile}, {"mortar", Weapon::mortar},
    {"grenade", Weapon::charge}, {"clusterbomb", Weapon::cluster}, {"skunk", Weapon::gascanister},
    {"petrolbomb", Weapon::molotov}, {"bananabomb", Weapon::banana}, {"handgun", Weapon::handgun},
    {"shotgun", Weapon::shotgun}, {"uzi", Weapon::uzi}, {"minigun", Weapon::minigun}, {"longbow", Weapon::longbow},
    {"airstrike", Weapon::airstrike}, {"napalmstrike", Weapon::napalm}, {"nalpalmstrike", Weapon::napalm},
    {"mine", Weapon::mine}, {"firepunch", Weapon::firepunch}, {"dragonball", Weapon::dragonball},
    {"kamikaze", Weapon::kamikaze}, {"prod", Weapon::prod}, {"battleaxe", Weapon::axe},
    {"blowtorch", Weapon::blowtorch}, {"blowtroch", Weapon::blowtorch}, {"drill", Weapon::drill},
    {"pneumaticdrill", Weapon::drill}, {"girder", Weapon::girder}, {"bridgekit", Weapon::girder},
    {"batrope", Weapon::rope}, {"ninjarope", Weapon::rope}, {"parachute", Weapon::parachute},
    {"bungee", Weapon::bungee}, {"teleport", Weapon::teleport}, {"dynamite", Weapon::dynamite},
    {"sheep", Weapon::sheep}, {"baseballbat", Weapon::bat}, {"flamethrower", Weapon::flamethrower},
    {"homingpigeon", Weapon::pigeon}, {"holyhandgrenade", Weapon::holy}, {"oldwoman", Weapon::oldwoman},
    {"sheeplauncher", Weapon::sheeplauncher}, {"supersheep", Weapon::supersheep}, {"molebomb", Weapon::molebomb},
    {"jetpack", Weapon::jetpack}, {"lowgravity", Weapon::lowgravity}, {"lasersight", Weapon::laser},
    {"fastwalk", Weapon::fastwalk}, {"invisibility", Weapon::invisible}, {"superbananabomb", Weapon::superbanana},
    {"minestrike", Weapon::minestrike}, {"earthquake", Weapon::earthquake}, {"scalesofjustice", Weapon::scales},
    {"magicbullet", Weapon::magicbullet}, {"nucleartest", Weapon::nuclear}, {"selectworm", Weapon::selectworm},
    {"salvationarmy", Weapon::sanctuary}, {"donkey", Weapon::donkey}, {"suicidebomber", Weapon::suicidebomber},
    {"mailstrike", Weapon::mailstrike}, {"armageddon", Weapon::armageddon},
    {"madcow", Weapon::madcow}, {"mingvase", Weapon::mingvase}, {"carpetbomb", Weapon::carpetbomb},
    {"sheepstrike", Weapon::sheepstrike}, {"molesquadron", Weapon::molesquadron}, {"mbbomb", Weapon::mbbomb},
    {"bridgekit", Weapon::girderpack}, {"freeze", Weapon::freeze}, {"damagex2", Weapon::doubledamage},
};

// A weapon crate's "Contents" number (also a computer unit's FixedWeapon) to the game's internal weapon id, as
// the table of the reference's mission loader has it.
constexpr int crate_contents[] = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  26, 11, 12, 13, 14, 15, 16, 17, 18, 20, 9,  21, 22, 23,
    24, 25, 10, 27, 28, 29, 30, 56, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 45, 46, 44,
    47, 48, 49, 50, 51, 52, 53, 31, 54, 55, 59, 60, 61, 64, 65, 67, 66, 63, 68, 19, 62, 69, 70};

// Internal ids (the order the reference's loader reads ammunition in), which is not the scheme files' order.
// Weapons this engine does not have are -1.
int weapon_of_contents(int content) {
    constexpr int none = -1;
    const auto w = [](Weapon weapon) { return static_cast<int>(weapon); };
    static const int internal[] = {
        none, w(Weapon::shell), w(Weapon::missile), w(Weapon::mortar), w(Weapon::pigeon), w(Weapon::sheeplauncher),
        w(Weapon::charge), w(Weapon::cluster), w(Weapon::banana), w(Weapon::axe), w(Weapon::earthquake),
        w(Weapon::shotgun), w(Weapon::handgun), w(Weapon::uzi), w(Weapon::minigun), w(Weapon::longbow),
        w(Weapon::firepunch), w(Weapon::dragonball), w(Weapon::kamikaze), w(Weapon::suicidebomber), w(Weapon::prod),
        w(Weapon::dynamite), w(Weapon::mine), w(Weapon::sheep), w(Weapon::supersheep), w(Weapon::supersheep),
        w(Weapon::molebomb), w(Weapon::airstrike), w(Weapon::napalm), w(Weapon::mailstrike), w(Weapon::minestrike),
        w(Weapon::molesquadron), w(Weapon::blowtorch), w(Weapon::drill), w(Weapon::girder), w(Weapon::bat),
        w(Weapon::girderpack), w(Weapon::rope),
        w(Weapon::bungee), w(Weapon::parachute), w(Weapon::teleport), w(Weapon::scales), w(Weapon::superbanana),
        w(Weapon::holy), w(Weapon::flamethrower), w(Weapon::sanctuary), w(Weapon::mbbomb), w(Weapon::molotov),
        w(Weapon::gascanister), w(Weapon::mingvase), w(Weapon::sheepstrike), w(Weapon::carpetbomb), w(Weapon::madcow),
        w(Weapon::oldwoman), w(Weapon::donkey), w(Weapon::nuclear), w(Weapon::armageddon), none, none,
        w(Weapon::selectworm), w(Weapon::freeze), w(Weapon::magicbullet), w(Weapon::jetpack), w(Weapon::lowgravity),
        w(Weapon::fastwalk), w(Weapon::laser), w(Weapon::invisible), w(Weapon::doubledamage)};
    if (content <= 0 || content >= static_cast<int>(std::size(crate_contents))) return none;
    const int id = crate_contents[content];
    return id < static_cast<int>(std::size(internal)) ? internal[id] : none;
}

void read_ammo(const Section& section, ScenarioTeam& team) {
    team.ammo = weapon_table(0);
    team.ammo[static_cast<std::size_t>(Weapon::skip)] = unlimited_ammo;
    team.ammo[static_cast<std::size_t>(Weapon::surrender)] = unlimited_ammo;
    for (const auto& [key, value] : section) {
        const bool ammo = key.rfind("ammo_", 0) == 0, delay = key.rfind("delay_", 0) == 0;
        if (!ammo && !delay) continue;
        const std::string name = key.substr(ammo ? 5 : 6);
        for (const auto& entry : weapon_names)
            if (name == entry.name) {
                const int n = number(section, key);
                if (ammo)
                    team.ammo[static_cast<std::size_t>(entry.weapon)] =
                        n < 0 || n >= unlimited_ammo ? unlimited_ammo : static_cast<std::uint8_t>(n);
                else
                    team.delay[static_cast<std::size_t>(entry.weapon)] = static_cast<std::uint8_t>(std::clamp(n, 0, 255));
            }
    }
}

int world_x(int pixel) { return std::clamp(pixel / 2, -100, world_width + 100); }
int world_y(int pixel) { return std::clamp(land_top_row() + pixel / 2, -100, world_height); }

ScenarioTeam read_team(const Section& section, bool cpu) {
    ScenarioTeam team;
    team.cpu = cpu;
    team.alliance = cpu ? std::clamp(number(section, "alliedgroup", 1), 0, 5) : 0;
    team.skill = cpu ? std::clamp(number(section, "teamskill", 50), 0, 100) : 100;
    team.name = std::clamp(number(section, "teamnamenumber"), 0, 255);
    read_ammo(section, team);
    const bool vital_team = number(section, "missionvital") != 0;
    const int count = std::clamp(number(section, "numberofworms"), 0, 8);
    for (int n = 1; n <= count; ++n) {
        const std::string prefix = "worm" + std::to_string(n) + "_";
        if (number(section, prefix + "placeworm", 1) == 0 || !section.count(prefix + "xposition")) continue;
        ScenarioUnit unit;
        unit.x = world_x(number(section, prefix + "xposition"));
        unit.y = world_y(number(section, prefix + "yposition"));
        unit.energy = std::clamp(number(section, prefix + "energy", 100), 1, 999);
        unit.vital = vital_team || number(section, prefix + "vital") != 0;
        unit.stationary = number(section, prefix + "artilerymode") != 0;
        unit.name = std::clamp(number(section, prefix + "namenumber"), 0, 255);
        if (cpu) {
            unit.weapon = weapon_of_contents(number(section, prefix + "fixedweapon"));
            unit.radius = std::clamp(number(section, prefix + "actionradius"), 0, 4000) / 2;
        }
        team.units.push_back(unit);
    }
    return team;
}
}

std::string mission_land_path(int title) {
    // The loader of the reference pairs these titles with the pictures that also serve as its drawn levels.
    static constexpr const char* pictures[] = {
        nullptr, "Chateau", "Books", "Flowers", "Chemist", "City", nullptr, "Desert", "Dino", "Droids", "Kermit",
        "Farmyard", "Fruity2", "Horny", "MadCows", "Mars", "Wormore", "MPSLogo", "Rocky", "Paris", "Plumbing", "Snow",
        "Pumpkins", "Woods", "Sub", "Shoes", nullptr, "T17Space", "Toys", "Mushroom", "Polar", "Train"};
    if (title > 0 && title < static_cast<int>(std::size(pictures)) && pictures[title] && title != 17 && title != 27)
        return std::string("Image/") + pictures[title] + ".img";
    return "Mission/mission" + std::to_string(title) + ".img";
}

Mission parse_mission(std::string_view text, int attempts) {
    std::vector<std::pair<std::string, Section>> sections;
    while (!text.empty()) {
        const auto end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        line = trim(line.substr(0, line.find(';')));
        if (line.empty()) continue;
        if (line.front() == '[') {
            const auto close = line.find(']');
            if (close != std::string_view::npos) sections.emplace_back(lower(line.substr(1, close - 1)), Section{});
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string_view::npos || sections.empty()) continue;
        sections.back().second.emplace(lower(trim(line.substr(0, equals))), std::string(trim(line.substr(equals + 1))));
    }
    const auto section = [&](const std::string& name) -> Section {
        for (const auto& [key, value] : sections)
            if (key == name) return value;
        return {};
    };

    const Section mission = section("mission"), options = section("options"), land = section("enviroment");
    if (mission.empty() || section("humanteam").empty()) throw std::runtime_error("not a mission file");
    Mission result;
    result.title = number(section("description"), "name");
    result.difficulty = number(section("description"), "difficulty");
    result.seed = static_cast<std::uint32_t>(number(land, "logicrandomseed"));

    Scheme& scheme = result.scheme;
    scheme.turn_seconds = std::clamp(number(options, "turntime", 45), 1, 255);
    scheme.retreat_seconds = std::clamp(number(options, "landretreattime", 3), 0, 60);
    const int round = number(options, "roundtime");  // minutes; a negative value is in seconds
    scheme.round_minutes = std::clamp(round < 0 ? (-round + 59) / 60 : round, 0, 255);
    scheme.sudden_death = std::clamp(number(options, "suddendeathtype", 3), 0, 3);
    const int rise = std::max(0, number(options, "suddendeathwaterrise"));  // pixels a turn
    scheme.water_rise = std::clamp(static_cast<int>(std::lround(std::sqrt(rise / 5.0))), rise ? 1 : 0, 3);
    scheme.fall_damage = number(options, "falldamage", 1) != 0;
    scheme.mine_delay = std::clamp(number(options, "minefuse", 3), 0, 10);
    scheme.weapon_crates = std::clamp(number(options, "weaponcratedrops"), 0, 100);
    scheme.health_crates = std::clamp(number(options, "healthcratedrops"), 0, 100);
    scheme.utility_crates = std::clamp(number(options, "utilitycratedrops"), 0, 100);
    const int crate = number(options, "healthcrateenergy");
    scheme.crate_health = crate > 0 ? std::min(crate, 255) : 25;
    scheme.ammo = weapon_table(0);
    scheme.ammo[static_cast<std::size_t>(Weapon::skip)] = unlimited_ammo;

    auto scenario = std::make_shared<Scenario>();
    scenario->indestructible_land = number(land, "indestructablelandscape") != 0;
    const int wind = number(land, "wind", 100);
    scenario->wind_percent = wind < 0 ? 100 : std::min(wind, 200);
    scenario->fixed_wind = land.count("fixedwind") != 0;
    scenario->wind = std::clamp(number(land, "fixedwind"), -100, 100);
    scenario->teams.push_back(read_team(section("humanteam"), false));
    for (int n = 1; n <= 5; ++n) {
        const Section team = section("cputeam" + std::to_string(n));
        if (!team.empty()) scenario->teams.push_back(read_team(team, true));
    }
    scenario->teams.erase(std::remove_if(scenario->teams.begin() + 1, scenario->teams.end(),
                                         [](const ScenarioTeam& team) { return team.units.empty(); }),
                          scenario->teams.end());
    // A training file has only the player and a list of steps to clear against the clock.
    bool drill = scenario->teams.size() == 1;
    if (scenario->teams.front().units.empty() || (!drill && scenario->teams.size() < 2))
        throw std::runtime_error("mission without teams to play");
    if (drill) {
        const int seconds = round < 0 ? -round : round * 60;
        scenario->time_limit = seconds > 0 ? std::min(seconds, 3600) : 60;
        scenario->scored = number(options, "score") != 0;
    }

    int step = 0, latest = 0;
    bool waits_for_crates = false;
    for (const auto& [name, event] : sections) {
        const bool sequence = name.rfind("sequence", 0) == 0;
        if (!sequence && (name.rfind("event", 0) != 0 || name == "events")) continue;
        // A training loads everything.
        if (!drill && number(event, "retries") > attempts) continue;
        const int type = number(event, "typeofevent");
        if (type == 0) continue;  // the closing entry of a list
        if (sequence && !drill) {  // a mission's step list: "wait until the crates are gone, then success"
            if (type == 8) waits_for_crates = true;
            continue;
        }
        if (!drill) {  // the reference walks the events in order: one for an earlier turn than a previous one is lost
            const int turn = number(event, "turn");
            if (turn < latest) continue;
            latest = turn;
        }
        const auto place = [&](const char* kind, ScenarioKind what) {
            const std::string prefix = std::string("place") + kind + "_";
            if (!event.count(prefix + "xposition") || scenario->events.size() >= 512) return;
            ScenarioEvent added;
            added.turn = std::clamp(number(event, "turn"), 0, 65535);
            added.kind = what;
            added.x = world_x(number(event, prefix + "xposition"));
            added.y = world_y(number(event, prefix + "yposition"));
            added.on_ground = number(event, prefix + "onground") != 0;
            added.vital = number(event, prefix + "vital") != 0;
            added.bonus = std::clamp(number(event, prefix + "bonus_turnextension"), 0, 255);
            added.fall = std::clamp(number(event, prefix + "fallspeed"), 0, 255);
            if (what == ScenarioKind::weapon_crate) {
                const int weapon = weapon_of_contents(number(event, prefix + "contents", 1));
                added.weapon = weapon < 0 ? static_cast<int>(Weapon::shell) : weapon;
                added.amount = std::clamp(number(event, prefix + "ammo", 1), 1, 200);
            } else if (what == ScenarioKind::health_crate) {
                added.amount = std::clamp(number(event, prefix + "health", 15), 1, 999);
            }
            if (drill && (what == ScenarioKind::target || what == ScenarioKind::weapon_crate ||
                          what == ScenarioKind::health_crate)) {
                added.turn = step;  // the events of a training are its first step
                scenario->sequence.push_back(added);
            } else {
                scenario->events.push_back(added);
            }
        };
        const auto strike = [&](ScenarioKind what, int amount) {
            if (scenario->events.size() >= 512) return;
            ScenarioEvent added;
            added.turn = std::clamp(number(event, "turn"), 0, 65535);
            added.kind = what;
            added.amount = amount;
            scenario->events.push_back(added);
        };
        // In a step list: 8 and 9 wait until what was placed is gone, 15 starts the list again, 16 ends it.
        if (drill && (type == 3 || type == 8 || type == 9 || type == 15 || type == 16)) {
            if (type == 3) place("target", ScenarioKind::target);
            else if (type == 15) scenario->repeats = true;
            else if (type != 16) ++step;
            continue;
        }
        switch (type) {
        case 1: place("weapon", ScenarioKind::weapon_crate); break;
        case 2: place("health", ScenarioKind::health_crate); break;
        // What the briefings announce for these: a nuclear test, an earthquake, armageddon and the sea coming in.
        case 4: strike(ScenarioKind::nuclear, 0); break;
        case 5: strike(ScenarioKind::earthquake, 0); break;
        case 6: strike(ScenarioKind::armageddon, 0); break;
        case 7: strike(ScenarioKind::flood, rise > 0 ? rise : 20); break;
        case 13: place("mine", ScenarioKind::mine); break;
        case 14: place("drum", ScenarioKind::barrel); break;
        case 10:
            if (result.story.size() < 128) result.story.emplace_back(number(event, "turn"), number(event, "text_string_index"));
            break;
        // The reference itself drops these as timed events (8, 9, 15 and 16 only mean something in a step list,
        // 11 nowhere), and 17 and 18 only pause the list that waits for the crates.
        case 8: case 9: case 11: case 15: case 16: case 17: case 18: break;
        default: result.ignored_events.push_back(type); break;
        }
    }

    const int condition = number(mission, "winningcondition");
    scenario->goal = condition >= 0 && condition <= 3 ? static_cast<Goal>(condition) : Goal::eliminate;
    const bool has_vital_crate = std::any_of(scenario->events.begin(), scenario->events.end(), [](const ScenarioEvent& e) {
        return e.vital && (e.kind == ScenarioKind::weapon_crate || e.kind == ScenarioKind::health_crate);
    });
    if ((scenario->goal == Goal::destroy_crate || scenario->goal == Goal::collect_crate) && !has_vital_crate)
        scenario->goal = Goal::eliminate;
    scenario->all_crates = !drill && waits_for_crates && scenario->goal == Goal::collect_crate;
    if (drill && scenario->sequence.empty()) throw std::runtime_error("training without anything to do");
    result.scenario = std::move(scenario);
    return result;
}

std::vector<std::uint8_t> mission_cells(const Image& land, bool& cavern) {
    if (land.width != static_cast<unsigned>(2 * world_width) || land.height > 2u * world_height ||
        land.pixels.size() != static_cast<std::size_t>(land.width) * land.height)
        throw std::runtime_error("unexpected mission land size");
    std::vector<std::uint8_t> cells(static_cast<std::size_t>(world_width) * world_height, 0);
    const int top = land_top_row();
    std::size_t roof = 0;
    for (unsigned y = 0; y < land.height; ++y)
        for (unsigned x = 0; x < land.width; ++x)
            if (land.pixels[static_cast<std::size_t>(y) * land.width + x].alpha) {
                const int row = top + static_cast<int>(y / 2);
                if (row < world_height) cells[static_cast<std::size_t>(row) * world_width + x / 2] = 1;
                if (y == 0) ++roof;
            }
    cavern = roof > land.width / 2;
    if (cavern) std::fill_n(cells.begin(), static_cast<std::size_t>(top) * world_width, std::uint8_t{1});
    return cells;
}

Config mission_config(const Mission& mission, bool cavern) {
    if (!mission.scenario) throw std::invalid_argument("mission without a scenario");
    Config config;
    config.seed = mission.seed;
    config.arena = cavern ? Arena::cavern : Arena::custom;
    config.teams = static_cast<int>(mission.scenario->teams.size());
    std::size_t largest = 1;
    for (const auto& team : mission.scenario->teams) largest = std::max(largest, team.units.size());
    config.units_per_team = static_cast<int>(largest);
    config.scheme = mission.scheme;
    config.scenario = mission.scenario;
    return config;
}

std::map<std::string, std::string> parse_strings(std::string_view text) {
    std::map<std::string, std::string> strings;
    std::string key;
    while (!text.empty()) {
        const auto end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (!line.empty() && line.front() == '#') { key.clear(); continue; }
        std::size_t i = 0;
        while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) ++i;
        if (i > 0) key = std::string(line.substr(0, i));  // a key starts in the first column
        if (key.empty()) continue;
        const auto quote = line.find('"', i);
        if (quote == std::string_view::npos) continue;
        std::string& value = strings[key];
        for (std::size_t p = quote + 1; p < line.size() && line[p] != '"'; ++p) {
            if (line[p] == '\\' && p + 1 < line.size()) {
                const char next = line[++p];
                value += next == 'n' ? '\n' : next;
            } else {
                value += line[p];
            }
        }
    }
    return strings;
}

}
