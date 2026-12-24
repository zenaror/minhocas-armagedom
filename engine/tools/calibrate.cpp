// SPDX-License-Identifier: MPL-2.0
// Prints the engine's ballistic fingerprint as CSV so it can be compared with
// measurements from another implementation (for example frames captured from a
// reference game) and tuned. Terrain-independent: it follows a shot only while
// it is in flight, relative to the muzzle, and stops at its first explosion.
#include "world.hpp"

#include <cstdio>
#include <cstdlib>

using namespace artillery;

int main(int argc, char** argv) {
    const unsigned rules = argc > 1 ? static_cast<unsigned>(std::atoi(argv[1])) : current_rules_version;
    std::printf("# rules=%u tick_seconds=1/60 world=%dx%d\n", rules, world_width, world_height);
    std::printf("weapon,angle_deg,power,wind,vx0,vy0,apex_dy,t30_dx,t30_dy,t60_dx,t60_dy,t90_dx,t90_dy,t120_dx,t120_dy,flight_ticks\n");
    Config config;
    config.rules_version = static_cast<std::uint16_t>(rules);
    config.mode = MatchMode::practice;
    config.ai_opponents = false;
    config.seed = 7;
    const int slots = selectable_weapons(config.rules_version);
    for (int slot = 0; slot < slots; ++slot) {
        const Weapon weapon = selectable_weapon(config.rules_version, slot);
        if (weapon == Weapon::airstrike) continue;  // needs a target, not a launch angle
        for (int angle : {15, 30, 45, 60, 75}) {
            for (int charge_ticks : {42, 84}) {  // 0.012 per tick: power ~0.5 and ~1.0
                Match match(config);
                Input idle;
                while (match.phase() != Phase::aiming) match.step(idle);
                while (weapon_slot(match.weapon()) != slot) { Input c; c.change_weapon = true; match.step(c); }
                const double start_angle = match.units()[match.active_unit()].angle;
                const int presses = static_cast<int>((angle - start_angle) / 1.2 + (angle > start_angle ? 0.5 : -0.5));
                for (int i = 0; i < std::abs(presses); ++i) { Input a; a.aim = presses > 0 ? 1 : -1; match.step(a); }
                for (int i = 0; i < charge_ticks; ++i) { Input c; c.charging = true; match.step(c); }
                const auto& unit = match.units()[match.active_unit()];
                const double real_angle = unit.angle;
                const double power = match.charge();
                Input fire; fire.release = true;
                match.step(fire);
                if (match.projectiles().empty()) continue;
                const Vec2 origin = match.projectiles().front().position;
                const Vec2 v0 = match.projectiles().front().velocity;
                double apex = 0, at[4][2] = {};
                int flight = 0;
                bool done = false;
                const int limit = rules >= 49 ? 1500 : 600;   // rules 49: long enough for the sheep (1196) and the mole bomb (841)
                for (int t = 1; t <= limit && !done; ++t) {
                    match.step(idle);
                    ++flight;
                    for (const auto& e : match.events())
                        if (e.kind == EventKind::explosion) done = true;
                    if (match.projectiles().empty()) break;
                    const Vec2 p = match.projectiles().front().position;
                    apex = std::min(apex, p.y - origin.y);
                    if (t % 30 == 0 && t <= 120) { at[t / 30 - 1][0] = p.x - origin.x; at[t / 30 - 1][1] = p.y - origin.y; }
                }
                std::printf("%s,%.1f,%.3f,%.0f,%.2f,%.2f,%.2f", weapon_name(weapon), real_angle, power, match.wind(),
                            v0.x, v0.y, apex);
                for (auto& pair : at) std::printf(",%.2f,%.2f", pair[0], pair[1]);
                std::printf(",%d\n", rules >= 49 && !done ? -flight : flight);   // rules 49: a negative value marks an observation that ended without an explosion
            }
        }
    }
}
