// SPDX-License-Identifier: MPL-2.0
// Full-action timing checks: weapon chosen, released, and the age of the explosion counted in ticks.
// The cases fail on a core that cuts long fuses short and pass on the corrected rules.
#include "world.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

// Ticks from the release to the first explosion of `weapon`; -1 when the observation ended without one.
int explosion_age(Weapon weapon, std::uint16_t rules, int fuse_setting) {
    Config c;
    c.ai_opponents = false;
    c.mode = MatchMode::practice;
    c.arena = Arena::custom;
    c.rules_version = rules;
    std::vector<std::uint8_t> mask(world_width * world_height);
    std::fill(mask.begin() + world_width * 400, mask.end(), 1);
    Match m(c, mask);
    for (int i = 0; i < 90; ++i) m.step();
    for (int i = 0; i < 80 && m.weapon() != weapon; ++i) { Input in; in.change_weapon = true; m.step(in); }
    check(m.weapon() == weapon, "weapon reachable from the keyboard cycle");
    Input fire;
    fire.release = true;
    fire.fuse_seconds = fuse_setting;
    m.step(fire);
    const int start = m.tick();
    for (int i = 0; i < 4000 && m.phase() == Phase::projectile; ++i) {
        m.step();
        for (const auto& e : m.events())
            if (e.kind == EventKind::explosion && e.weapon == weapon) return m.tick() - start;
    }
    return -1;
}
}  // namespace

int main() {
    try {
        // Reference (50 ticks/s): sheep 997, mole bomb 701 ticks -> 1196 and 841 at 60 ticks/s.
        check(explosion_age(Weapon::sheep, 49, 0) == 1196, "sheep default fuse lasts 1196 ticks");
        check(explosion_age(Weapon::molebomb, 49, 0) == 841, "mole bomb default fuse lasts 841 ticks");
        // Old rules keep the historic 600-tick guard so older recordings replay the same.
        check(explosion_age(Weapon::sheep, 48, 0) == 600, "rules 48 keep the historic guard");
        check(explosion_age(Weapon::molebomb, 48, 0) == 600, "rules 48 keep the historic guard (mole)");
        // Reference keys 1..5: the grenade, cluster bomb and banana follow them; sheep, mole bomb and mine do not.
        check(explosion_age(Weapon::charge, 49, 1) == 60 && explosion_age(Weapon::charge, 49, 5) == 300, "grenade follows the fuse keys");
        check(explosion_age(Weapon::banana, 49, 1) == 60, "banana follows the fuse keys");
        check(explosion_age(Weapon::sheep, 49, 1) == 1196 && explosion_age(Weapon::sheep, 49, 5) == 1196, "sheep ignores the fuse keys");
        check(explosion_age(Weapon::molebomb, 49, 5) == 841, "mole bomb ignores the fuse keys");
        check(explosion_age(Weapon::mine, 49, 1) == 425, "planted mine ignores the fuse keys");
        check(explosion_age(Weapon::sheep, 48, 1) == 60, "rules 48 keep the old fuse-key behaviour");
        // A second fire press detonates the sheep at once (reference), the first press only releases it.
        {
            Config c;
            c.ai_opponents = false; c.mode = MatchMode::practice; c.arena = Arena::custom; c.rules_version = 49;
            std::vector<std::uint8_t> mask(world_width * world_height);
            std::fill(mask.begin() + world_width * 400, mask.end(), 1);
            Match m(c, mask);
            for (int i = 0; i < 90; ++i) m.step();
            for (int i = 0; i < 80 && m.weapon() != Weapon::sheep; ++i) { Input in; in.change_weapon = true; m.step(in); }
            Input fire; fire.release = true;
            m.step(fire);
            for (int i = 0; i < 100; ++i) m.step();
            check(m.phase() == Phase::projectile, "sheep still walking after 100 ticks");
            m.step(fire);
            bool exploded = false;
            for (const auto& e : m.events()) if (e.kind == EventKind::explosion && e.weapon == Weapon::sheep) exploded = true;
            check(exploded, "second fire press detonates the sheep immediately");
        }
        // Untouched weapons keep their fuses.
        check(explosion_age(Weapon::mine, 49, 0) == 425, "planted mine fuse");
        check(explosion_age(Weapon::dynamite, 49, 0) == 300, "dynamite fuse");
        std::cout << "timing tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << "timing test failed: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
