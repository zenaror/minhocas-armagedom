// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace artillery {

constexpr int world_width = 960;
constexpr int world_height = 540;
constexpr double tick_seconds = 1.0 / 60.0;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

class Terrain {
public:
    explicit Terrain(std::uint32_t seed);
    bool solid(int x, int y) const;
    bool solid(Vec2 p) const;
    int surface(int x) const;
    void carve(Vec2 center, double radius);
    std::uint64_t revision() const { return revision_; }
    const std::vector<std::uint8_t>& cells() const { return cells_; }

private:
    std::vector<std::uint8_t> cells_;
    std::uint64_t revision_ = 0;
};

struct Unit {
    Vec2 position;
    double vertical_velocity = 0.0;
    int team = 0;
    int health = 100;
    double angle = 50.0;
    int facing = 1;
    bool grounded = false;
};

enum class Weapon { shell, mortar };
enum class Phase { aiming, projectile, settling, finished };

struct Shot {
    Vec2 position;
    Vec2 velocity;
    Weapon weapon = Weapon::shell;
    int age = 0;
};

struct Blast {
    Vec2 position;
    double radius = 0;
    int ticks = 0;
};

struct Input {
    int move = 0;
    int aim = 0;
    bool jump = false;
    bool switch_unit = false;
    bool change_weapon = false;
    bool charging = false;
    bool release = false;
};

struct Config {
    std::uint32_t seed = 1;
    int teams = 2;
    int units_per_team = 2;
    bool ai_opponents = true;
    bool ai_first_team = false;
};

inline bool operator==(const Config& a, const Config& b) {
    return a.seed == b.seed && a.teams == b.teams && a.units_per_team == b.units_per_team &&
           a.ai_opponents == b.ai_opponents && a.ai_first_team == b.ai_first_team;
}

class Match {
public:
    explicit Match(Config config = {});
    void step(const Input& input = {});
    const Config& config() const { return config_; }
    const Terrain& terrain() const { return terrain_; }
    const std::vector<Unit>& units() const { return units_; }
    const std::optional<Shot>& projectile() const { return projectile_; }
    const std::optional<Blast>& blast() const { return blast_; }
    Phase phase() const { return phase_; }
    std::size_t active_unit() const { return active_; }
    int active_team() const { return active_team_; }
    int winner() const { return winner_; } // -1 is a draw or no winner yet.
    int turn_ticks() const { return remaining_; }
    int tick() const { return tick_; }
    double charge() const { return charge_; }
    double wind() const { return wind_; }
    Weapon weapon() const { return weapon_; }
    bool is_ai_turn() const { return active_team_ == 0 ? config_.ai_first_team : config_.ai_opponents; }
    std::uint64_t state_hash() const;

private:
    void start_turn(int team);
    void end_turn();
    void update_units();
    void fire(double power);
    void detonate(Vec2 position, Weapon weapon);
    void update_projectile();
    void update_ai();
    Vec2 predicted_impact(const Unit& unit, double angle, int facing, double power) const;
    bool body_clear(Vec2 position) const;

    Config config_;
    Terrain terrain_;
    std::vector<Unit> units_;
    std::vector<std::size_t> next_unit_;
    std::size_t active_ = 0;
    int active_team_ = 0;
    int winner_ = -1;
    Phase phase_ = Phase::aiming;
    Weapon weapon_ = Weapon::shell;
    std::optional<Shot> projectile_;
    std::optional<Blast> blast_;
    int tick_ = 0;
    int remaining_ = 0;
    int settle_ticks_ = 0;
    int turn_age_ = 0;
    double charge_ = 0;
    double wind_ = 0;
    bool switched_allowed_ = true;
};

} // namespace artillery
