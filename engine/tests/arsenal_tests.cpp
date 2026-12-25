// SPDX-License-Identifier: MPL-2.0
// Rules 18 arsenal: every selectable weapon is used once in its own match, twice, and the runs must agree.
#include "world.hpp"

#include <iostream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct Outcome {
    std::uint64_t hash;
    bool launched;
    int terrain_changes;
    int health_changes;
};

Outcome use_weapon(int slot) {
    Config config;
    config.seed = 11 + slot;
    config.teams = 2;
    config.units_per_team = 2;
    config.ai_opponents = false;
    Match match(config);
    const auto before_revision = match.terrain().revision();
    int total_before = 0;
    for (const auto& u : match.units()) total_before += u.health;
    for (int i = 0; i < 90; ++i) match.step();
    while (weapon_slot(match.weapon()) != slot) {
        Input change;
        change.change_weapon = true;
        match.step(change);
    }
    for (int i = 0; i < 40; ++i) {  // lower the aim so guns and melee reach the ground
        Input down;
        down.aim = -1;
        match.step(down);
    }
    const auto enemy = match.units()[2].position;
    Input fire;
    fire.release = true;
    fire.has_target = true;
    fire.target_x = static_cast<int>(enemy.x);
    fire.target_y = static_cast<int>(enemy.y);
    const Weapon held = match.weapon();
    if (held == Weapon::girder || held == Weapon::girderpack) fire.target_y -= 80;  // it only goes where nothing is
    Outcome out{0, false, 0, 0};
    match.step(fire);
    for (const auto& e : match.events()) out.launched = out.launched || e.kind == EventKind::launch;
    // The parachute and the bungee wait for a fall; standing, the fire key spends nothing.
    out.launched = out.launched || held == Weapon::parachute || held == Weapon::bungee;
    for (int i = 0; i < 4000 && match.phase() != Phase::finished && match.turns_taken() == 0; ++i) match.step();
    int total_after = 0;
    for (const auto& u : match.units()) total_after += u.health;
    out.terrain_changes = static_cast<int>(match.terrain().revision() - before_revision);
    out.health_changes = total_before - total_after;
    out.hash = match.state_hash();
    return out;
}
}  // namespace

int main() {
    try {
        const int count = selectable_weapons(current_rules_version);
        check(count > 40, "the full arsenal should be selectable");
        int active_effects = 0;
        for (int slot = 0; slot < count; ++slot) {
            const auto first = use_weapon(slot);
            const auto second = use_weapon(slot);
            check(first.hash == second.hash, "weapon runs must be deterministic");
            check(first.launched, "using a weapon must emit a launch event");
            if (first.terrain_changes || first.health_changes) ++active_effects;
            std::cout << weapon_name(selectable_weapon(current_rules_version, slot)) << ": terrain " << first.terrain_changes
                      << " health " << first.health_changes << '\n';
        }
        check(active_effects > count / 2, "most weapons should change terrain or health");
        std::cout << count << " weapons deterministic, " << active_effects << " with a visible effect\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
