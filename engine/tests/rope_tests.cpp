// SPDX-License-Identifier: MPL-2.0
// Rope checks (rules 51): the tip flies along the aim and hooks into a wall, the up key reels at 200 px/s down to a
// 10 px minimum, left/right swings the worm at a fixed length, jump releases it. Rules 50 keeps the old straight move.
#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

// Floor from y = 400 down, and (when wall_x > 0) a wall 20 px wide at x = wall_x, from y = 200 to the floor.
std::vector<std::uint8_t> arena_mask(double wall_x) {
    std::vector<std::uint8_t> mask(world_width * world_height, 0);
    std::fill(mask.begin() + world_width * 400, mask.end(), 1);
    if (wall_x > 0.0)
        for (int y = 200; y < 400; ++y)
            for (int x = static_cast<int>(wall_x); x < static_cast<int>(wall_x) + 20; ++x)
                mask[y * world_width + x] = 1;
    return mask;
}

Config rope_config(std::uint16_t rules) {
    Config c;
    c.ai_opponents = false;
    c.mode = MatchMode::practice;
    c.arena = Arena::custom;
    c.rules_version = rules;
    return c;
}

const Unit& worm(const Match& m) { return m.units()[m.active_unit()]; }

// Cycles the keyboard to the rope (weapon id 37); fails the check if it is not reachable.
void select_rope(Match& m) {
    for (int i = 0; i < 80 && m.weapon() != Weapon::rope; ++i) {
        Input in;
        in.change_weapon = true;
        m.step(in);
    }
    check(m.weapon() == Weapon::rope, "rope reachable from the keyboard cycle");
}
}  // namespace

int main() {
    try {
        // The worm's spawn does not depend on the wall, so probe it on the plain floor first.
        Match probe(rope_config(51), arena_mask(0.0));
        const Vec2 spawn = worm(probe).position;
        const double wall_x = spawn.x + 20.0;

        // Rules 51: fire at the default 50 degree aim; the tip hits the wall and the rope hooks.
        Match m(rope_config(51), arena_mask(wall_x));
        check(worm(m).position.x == spawn.x, "spawn is independent of the wall");
        select_rope(m);
        check(worm(m).facing == 1, "test assumes the worm faces right");
        Input fire;
        fire.release = true;
        m.step(fire);
        check(worm(m).rope_extending, "rope fire starts the tip");
        for (int i = 0; i < 600 && !worm(m).rope_hooked; ++i) m.step();
        check(worm(m).rope_hooked, "rope hooks into the wall");
        check(std::abs(worm(m).rope_anchor.x - wall_x) < 25.0, "anchor is in the wall");
        const double hooked_length = worm(m).rope_length;
        check(hooked_length > 10.0 && hooked_length < 200.0, "hooked length is the distance to the wall");

        // Up key (aim > 0) reels at 200 px/s: one tick is 200/60 px, the length never goes under 10 px.
        Input up;
        up.aim = 1;
        m.step(up);
        check(std::abs((hooked_length - worm(m).rope_length) - 200.0 / 60.0) < 1e-9, "reel rate 200 px/s");
        for (int i = 0; i < 600; ++i) m.step(up);
        check(worm(m).rope_hooked, "terrain pins the worm, the rope stays");
        check(std::abs(worm(m).rope_length - 10.0) < 1e-9, "reel stops at the 10 px minimum");

        // Swing: a fresh hook at the same wall, then left for 20 ticks: the length stays fixed and the worm moves.
        Match s(rope_config(51), arena_mask(wall_x));
        select_rope(s);
        Input s_fire;
        s_fire.release = true;
        s.step(s_fire);
        for (int i = 0; i < 600 && !worm(s).rope_hooked; ++i) s.step();
        check(worm(s).rope_hooked, "second hook");
        const double swing_length = worm(s).rope_length;
        const Vec2 before = worm(s).position;
        Input left;
        left.move = -1;
        for (int i = 0; i < 20 && worm(s).rope_hooked; ++i) s.step(left);
        check(worm(s).rope_hooked, "the rope holds the swing for 20 ticks");
        check(std::abs(worm(s).rope_length - swing_length) < 1e-9, "length is fixed while swinging");
        check(std::hypot(worm(s).position.x - before.x, worm(s).position.y - before.y) > 1.0, "the worm swings");

        // Jump releases the rope.
        Input jump;
        jump.jump = true;
        s.step(jump);
        check(!worm(s).rope_hooked, "jump releases the rope");

        // Rules 50: the old placeholder move stays, no rope state is created.
        Match old(rope_config(50), arena_mask(wall_x));
        select_rope(old);
        old.step(s_fire);
        check(!worm(old).rope_extending && !worm(old).rope_hooked, "rules 50 keeps the placeholder move");
    } catch (const std::exception& e) {
        std::cerr << "rope tests FAILED: " << e.what() << '\n';
        return 1;
    }
    std::cout << "rope tests passed\n";
    return 0;
}
