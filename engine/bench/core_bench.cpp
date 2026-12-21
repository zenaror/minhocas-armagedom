// SPDX-License-Identifier: MPL-2.0
// Per-tick cost of the portable core, split by phase. 16.67 ms is the capacity
// reference for one 60 Hz tick, not an acceptance threshold. Host numbers say
// nothing about the Vita; run the same tool on the target before comparing.
#include "world.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace artillery;
using Clock = std::chrono::steady_clock;

namespace {
struct Series {
    std::vector<double> us;
    void add(double v) { us.push_back(v); }
    void report(const char* label) {
        if (us.empty()) { std::printf("  %-14s %8s\n", label, "-"); return; }
        std::sort(us.begin(), us.end());
        double sum = 0;
        for (double v : us) sum += v;
        auto pct = [&](double p) { return us[std::min(us.size() - 1, static_cast<std::size_t>(p * us.size()))]; };
        std::printf("  %-14s n=%-7zu mean=%9.1f p50=%9.1f p99=%9.1f p999=%9.1f max=%10.1f us\n", label,
                    us.size(), sum / us.size(), pct(0.5), pct(0.99), pct(0.999), us.back());
    }
};

struct Case { const char* name; Config config; bool ai_both; };

Input human(const Match& m) {
    Input in;
    if (m.phase() != Phase::aiming || m.is_ai_turn()) return in;
    const int age = 1200 - m.turn_ticks();
    if (age >= 30 && age < 60) in.charging = true;
    if (age == 60) in.release = true;
    return in;
}

void run_case(const Case& c, int seeds) {
    Series aiming, ai_turn, projectile, settling, hash;
    int ticks = 0, matches = 0;
    for (int s = 0; s < seeds; ++s) {
        Config cfg = c.config;
        cfg.seed = 1 + 11 * static_cast<std::uint32_t>(s);
        Match m(cfg);
        while (m.phase() != Phase::finished && m.tick() < 60000) {
            const Phase before = m.phase();
            const bool ai = m.is_ai_turn();
            const auto t0 = Clock::now();
            m.step(c.ai_both || ai ? Input{} : human(m));
            const double us = std::chrono::duration<double, std::micro>(Clock::now() - t0).count();
            bool launched = false;
            for (const auto& e : m.events()) launched |= e.kind == EventKind::launch;
            if (before == Phase::projectile) projectile.add(us);
            else if (before == Phase::settling) settling.add(us);
            else if (ai && launched) ai_turn.add(us);
            else aiming.add(us);
            ++ticks;
        }
        const auto t0 = Clock::now();
        volatile std::uint64_t h = m.state_hash();
        (void)h;
        hash.add(std::chrono::duration<double, std::micro>(Clock::now() - t0).count());
        ++matches;
    }
    std::printf("%s: %d matches, %d ticks (rules %u, %dx%d)\n", c.name, matches, ticks,
                static_cast<unsigned>(c.config.rules_version), c.config.teams, c.config.units_per_team);
    aiming.report("aiming/idle");
    ai_turn.report("ai decision");
    projectile.report("projectile");
    settling.report("settling");
    hash.report("state_hash");
}
}

int main(int argc, char** argv) {
    int seeds = 6;
    if (argc == 3 && std::strcmp(argv[1], "--seeds") == 0) seeds = std::atoi(argv[2]);
    auto cfg = [](int teams, int units, Arena a) {
        Config c; c.teams = teams; c.units_per_team = units; c.arena = a;
        c.ai_opponents = true; c.ai_first_team = true;
        return c;
    };
    auto vs = [&](int teams, int units, Arena a) { Config c = cfg(teams, units, a); c.ai_first_team = false; return c; };
    std::printf("Terrain %zu bytes, Match object %zu bytes, tick reference 16666.7 us\n",
                Terrain(1).cells().size(), sizeof(Match));
    const std::vector<Case> cases = {
        {"2x1 AI duel", cfg(2, 1, Arena::rolling), true},
        {"2x2 AI vs AI", cfg(2, 2, Arena::rolling), true},
        {"2x4 AI vs AI ridges", cfg(2, 4, Arena::ridges), true},
        {"4x3 AI vs AI basin", cfg(4, 3, Arena::basin), true},
        {"6x4 AI vs AI rolling", cfg(6, 4, Arena::rolling), true},
        {"6x4 AI vs AI ridges", cfg(6, 4, Arena::ridges), true},
        {"6x4 human+AI", vs(6, 4, Arena::rolling), false},
    };
    for (const auto& c : cases) run_case(c, seeds);
}
