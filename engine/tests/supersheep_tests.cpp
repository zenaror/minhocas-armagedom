// SPDX-License-Identifier: MPL-2.0
// Super sheep second press in flight (rules 52, reference routine 0x50b020): the sheep drops with a third of its
// speed and walks in the half the heading points to. The first press takes off, as in rules 50.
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

// Floor from y = 400 down.
std::vector<std::uint8_t> floor_mask() {
    std::vector<std::uint8_t> mask(world_width * world_height, 0);
    std::fill(mask.begin() + world_width * 400, mask.end(), 1);
    return mask;
}

Config sheep_config(std::uint16_t rules) {
    Config c;
    c.ai_opponents = false;
    c.mode = MatchMode::practice;
    c.arena = Arena::custom;
    c.rules_version = rules;
    return c;
}

const Shot* super_sheep(const Match& m) {
    for (const auto& s : m.projectiles())
        if (s.weapon == Weapon::supersheep) return &s;
    return nullptr;
}
}  // namespace

int main() {
    try {
        Match m(sheep_config(52), floor_mask());
        for (int i = 0; i < 90; ++i) m.step();
        for (int i = 0; i < 80 && m.weapon() != Weapon::supersheep; ++i) {
            Input in;
            in.change_weapon = true;
            m.step(in);
        }
        check(m.weapon() == Weapon::supersheep, "super sheep reachable from the keyboard cycle");

        Input fire;
        fire.release = true;
        m.step(fire);  // first press: the sheep starts walking
        for (int i = 0; i < 90; ++i) m.step();
        check(super_sheep(m) && !super_sheep(m)->airborne, "the sheep walks before the second press");

        m.step(fire);  // second press: take off straight up (rules 50 behaviour)
        check(super_sheep(m) && super_sheep(m)->airborne, "the second press takes off");

        Input left;
        left.move = -1;
        for (int i = 0; i < 20; ++i) m.step(left);  // turn left: heading moves past 180 degrees
        check(super_sheep(m) && super_sheep(m)->airborne, "still flying before the drop");
        const double x_before_drop = super_sheep(m)->position.x;

        m.step(fire);  // second press in flight (rules 52): drop and walk to the left
        check(super_sheep(m) && !super_sheep(m)->airborne, "the second press in flight drops the sheep");
        check(super_sheep(m)->velocity.x < 0.0, "the drop walks to the heading's half (left)");

        for (int i = 0; i < 60; ++i) m.step();
        check(super_sheep(m) != nullptr, "the sheep is still alive after the drop");
        check(super_sheep(m)->position.x < x_before_drop - 3.0, "the dropped sheep walks left");

        // Rules 51 keeps the old behaviour: a second press in flight is only a takeoff check, the sheep keeps flying.
        Match old(sheep_config(51), floor_mask());
        for (int i = 0; i < 90; ++i) old.step();
        for (int i = 0; i < 80 && old.weapon() != Weapon::supersheep; ++i) {
            Input in;
            in.change_weapon = true;
            old.step(in);
        }
        old.step(fire);
        for (int i = 0; i < 90; ++i) old.step();
        old.step(fire);
        old.step(left);
        old.step(fire);
        check(super_sheep(old) && super_sheep(old)->airborne, "rules 51 keeps the sheep flying");
    } catch (const std::exception& e) {
        std::cerr << "super sheep tests FAILED: " << e.what() << '\n';
        return 1;
    }
    std::cout << "super sheep tests passed\n";
    return 0;
}
