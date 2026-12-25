// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace artillery {

constexpr int world_width = 960;
constexpr int world_height = 540;
constexpr double tick_seconds = 1.0 / 60.0;
constexpr std::uint16_t current_rules_version = 55;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

// custom and cavern are maps given as cells (a picture, or one drawn the reference's way); cavern (rules 54) is a
// drawn cave: closed overhead and without air strikes.
enum class Arena { rolling, basin, ridges, islands, caverns, custom, cavern };
inline bool given_map(Arena arena) { return arena == Arena::custom || arena == Arena::cavern; }
enum class MatchMode { skirmish, practice, challenge };
const char* arena_name(Arena arena);
const char* mode_name(MatchMode mode);

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool empty() const { return w <= 0 || h <= 0; }
};

class Terrain {
public:
    explicit Terrain(std::uint32_t seed, Arena arena = Arena::rolling);
    // Player-supplied map: world_width*world_height cells, non-zero = solid.
    explicit Terrain(std::vector<std::uint8_t> mask);
    bool solid(int x, int y) const;
    bool solid(Vec2 p) const;
    int surface(int x) const;
    void carve(Vec2 center, double radius);
    std::uint64_t revision() const { return revision_; }
    const std::vector<std::uint8_t>& cells() const { return cells_; }
    // Bounding box of the cells cleared since the last clear_dirty(), for
    // renderers that keep a persistent image. Consumers that read a cell's
    // upper neighbour should grow it by one pixel. Not part of the state hash.
    Rect dirty_rect() const;
    void clear_dirty() const;
    void fill_rect(int x0, int y0, int x1, int y1);  // rules 18: girders add terrain

private:
    std::vector<std::uint8_t> cells_;
    std::uint64_t revision_ = 0;
    mutable int dirty_x0_ = world_width, dirty_y0_ = world_height, dirty_x1_ = -1, dirty_y1_ = -1;
};

struct Unit {
    Vec2 position;
    double vertical_velocity = 0.0;
    double horizontal_velocity = 0.0;  // rules 41: forward jump speed, cleared on landing or a wall
    int team = 0;
    int health = 100;
    double angle = 50.0;
    int facing = 1;
    bool grounded = false;
    // Rules 51: rope (weapon id 37). The rope fields are inert below rules 51.
    bool rope_extending = false;   // the tip flies along rope_dir from the worm
    bool rope_hooked = false;      // the tip is fixed in terrain and the worm swings
    Vec2 rope_dir{0.0, 0.0};
    Vec2 rope_tip{0.0, 0.0};
    Vec2 rope_anchor{0.0, 0.0};
    double rope_length = 0.0;      // px
    double rope_angle = 0.0;       // radians from straight down, positive towards +x
    double rope_omega = 0.0;       // rad/s
};

// Rules 18 arsenal: ids after `cluster` are appended so every earlier id keeps its value.
// `flame` is internal (secondary shot), never selectable.
enum class Weapon {
    shell, mortar, charge, burst, fragment, dynamite, airstrike, missile, cluster,
    banana, holy, superbanana, mine, sheep, supersheep, molotov, oldwoman, donkey,
    longbow, pigeon, sheeplauncher,
    shotgun, handgun, uzi, minigun,
    firepunch, dragonball, kamikaze, prod, bat, axe,
    napalm, mailstrike, minestrike,
    girder, blowtorch, drill,
    teleport, jetpack, rope, bungee, parachute,
    earthquake, armageddon, nuclear, scales, sanctuary,
    skip, surrender, selectworm,
    lowgravity, fastwalk, laser, invisible,
    flame,
    // Rules 21: appended after the internal flame so earlier ids keep their values.
    suicidebomber, molebomb, flamethrower, gascanister, magicbullet
};
constexpr int weapon_count = static_cast<int>(Weapon::magicbullet) + 1;
constexpr std::uint8_t unlimited_ammo = 10;  // the reference's value for "no limit"
using WeaponTable = std::array<std::uint8_t, weapon_count>;
constexpr WeaponTable weapon_table(std::uint8_t value) {
    WeaponTable table{};
    for (auto& entry : table) entry = value;
    return table;
}

// Rules 55: what a reference scheme sets for a match. The defaults are the open rules of earlier versions (every
// weapon without limit, short turns, no retreat and no sudden death), which practice and challenges keep.
struct Scheme {
    int turn_seconds = 20;
    int retreat_seconds = 0;   // time to walk away after the shot
    int round_minutes = 0;     // then sudden death; 0 = never
    int sudden_death = 2;      // 0 the round ends in a draw, 1 nuclear strike, 2 every unit drops to 1, 3 water only
    int water_rise = 0;        // 0..3: the water climbs (value squared * 5) reference pixels per turn
    int energy = 100;
    int weapon_crates = 0, health_crates = 0, utility_crates = 0;  // percent chance per turn
    int crate_health = 25;
    int mine_delay = 1;        // seconds
    bool fall_damage = true;
    WeaponTable ammo = weapon_table(unlimited_ammo);
    WeaponTable delay{};       // the team's turns that must pass first
    WeaponTable crate_weight{};
};
inline bool operator==(const Scheme& a, const Scheme& b) {
    return a.turn_seconds == b.turn_seconds && a.retreat_seconds == b.retreat_seconds &&
           a.round_minutes == b.round_minutes && a.sudden_death == b.sudden_death && a.water_rise == b.water_rise &&
           a.energy == b.energy && a.weapon_crates == b.weapon_crates && a.health_crates == b.health_crates &&
           a.utility_crates == b.utility_crates && a.crate_health == b.crate_health && a.mine_delay == b.mine_delay &&
           a.fall_damage == b.fall_damage && a.ammo == b.ammo && a.delay == b.delay && a.crate_weight == b.crate_weight;
}
inline bool operator!=(const Scheme& a, const Scheme& b) { return !(a == b); }

enum class Behaviour { ballistic, fused, steered, gun, melee, strike, terrain, move, global, turn, toggle };
// Data for the arsenal weapons (rules 18). Radii are on the 1920-wide reference scale like the rest.
struct WeaponDef {
    const char* name;
    const char* note;
    Behaviour kind;
    double speed;
    double radius;
    int damage;
    int fuse;               // ticks, fused weapons
    int count;              // pellets, bombs or children
    double spread;          // gun spread, radians
    Weapon child;           // secondary shot (split, strike drop)
    bool walks, flies, impact, split_on_impact;
};
const WeaponDef& weapon_def(Weapon weapon);
bool weapon_needs_target(Weapon weapon);
bool weapon_steered(Weapon weapon);
const char* weapon_name(Weapon weapon);

// Read-only description for interfaces; the simulation owns the numbers.
struct WeaponInfo {
    const char* name;
    double speed;   // launch speed at full charge, px/s
    double radius;  // blast radius, px
    int damage;     // damage at the centre
    const char* note;
};
WeaponInfo weapon_info(Weapon weapon);
// Weapons the player can select under a rules version (the cycle used by change_weapon).
int selectable_weapons(std::uint16_t rules_version);
Weapon selectable_weapon(std::uint16_t rules_version, int slot);
int weapon_slot(Weapon weapon);
enum class Phase { aiming, projectile, settling, finished };

struct Shot {
    Vec2 position;
    Vec2 velocity;
    Weapon weapon = Weapon::shell;
    int age = 0;
    int fuse = 0;  // rules 7: fuse in ticks chosen at launch, 0 = the weapon's default
    bool airborne = false;  // rules 50: the super sheep took off after the second fire press
    double heading = 0.0;   // rules 50: flight heading in radians, 0 = straight up
    int walk_dir = 0;       // rules 52: walking direction of a dropped super sheep (-1, +1); 0 = follow velocity
};

// Rules 31: explosive barrels stand on the terrain in skirmish matches; any blast that reaches one sets it off.
struct Barrel {
    Vec2 position;
};

// Rules 32: map mines wait on the ground; a unit stepping close arms one, and it goes off a second later.
struct MapMine {
    Vec2 position;
    int fuse = -1;  // -1 idle, else ticks left
};

// Rules 55: a crate parachutes in at the start of some turns; touching it takes what it holds.
enum class CrateKind { weapon, health, utility };
struct Crate {
    Vec2 position;
    CrateKind kind = CrateKind::weapon;
    Weapon content = Weapon::shell;  // weapon and utility crates
    bool landed = false;
};
struct Pickup {  // the last crate taken, for the interface
    int tick = -1;
    Vec2 position;
    CrateKind kind = CrateKind::weapon;
    Weapon content = Weapon::shell;
    int team = -1;
};

struct Blast {
    Vec2 position;
    double radius = 0;
    int ticks = 0;
};

enum class EventKind { launch, bounce, split, explosion, damage, lost_unit, jump, turn_started, match_finished };

struct Event {
    EventKind kind;
    int tick;
    Vec2 position;
    Weapon weapon = Weapon::shell;
    int amount = 0;
    int team = -1;
};

struct Input {
    int move = 0;
    int aim = 0;
    bool jump = false;
    bool switch_unit = false;
    bool change_weapon = false;
    bool charging = false;
    bool release = false;
    // Rules 6: world point chosen with the target cursor; an air strike needs it to fire.
    // Rules 7: 1..5 sets the fuse of timed weapons, in seconds (0 keeps the current setting).
    int fuse_seconds = 0;
    bool has_target = false;
    int target_x = 0, target_y = 0;
};

struct Config {
    std::uint32_t seed = 1;
    int teams = 2;
    int units_per_team = 2;
    bool ai_opponents = true;
    bool ai_first_team = false;
    std::uint16_t rules_version = current_rules_version;
    Arena arena = Arena::rolling;
    MatchMode mode = MatchMode::skirmish;
    int turn_limit = 0;
    int objective = 0;    // rules 23, challenges only: 0 clear the targets, 1 keep your units unharmed, 2 (rules 26) keep your first unit alive
    int weapon_lock = 0;  // rules 22, challenges only: 0 free choice, else Weapon index + 1
    Scheme scheme{};      // rules 55
};

void validate_match_config(const Config& config);

inline bool operator==(const Config& a, const Config& b) {
    return a.seed == b.seed && a.teams == b.teams && a.units_per_team == b.units_per_team &&
           a.ai_opponents == b.ai_opponents && a.ai_first_team == b.ai_first_team && a.scheme == b.scheme &&
           a.rules_version == b.rules_version && a.arena == b.arena &&
           a.mode == b.mode && a.turn_limit == b.turn_limit && a.weapon_lock == b.weapon_lock && a.objective == b.objective;
}

class Match {
public:
    explicit Match(Config config = {});
    // Custom map (Arena::custom); tapes do not store the map, so replay needs the same mask.
    Match(Config config, std::vector<std::uint8_t> map_mask);
    void step(const Input& input = {});
    const Config& config() const { return config_; }
    const Terrain& terrain() const { return terrain_; }
    // The map as the match started (presentation only: textures are laid on it once). Shared between copies.
    const std::shared_ptr<const std::vector<std::uint8_t>>& initial_cells() const { return initial_cells_; }
    const std::vector<Unit>& units() const { return units_; }
    const std::vector<Shot>& projectiles() const { return projectiles_; }
    const std::vector<Blast>& blasts() const { return blasts_; }
    const std::vector<Barrel>& barrels() const { return barrels_; }
    const std::vector<MapMine>& map_mines() const { return map_mines_; }
    const std::vector<Event>& events() const { return events_; }
    Phase phase() const { return phase_; }
    std::size_t active_unit() const { return active_; }
    // Rules 55: the active team's ammunition and whether a weapon can be used now (always true before).
    bool available(Weapon weapon) const;
    int ammo(Weapon weapon) const;       // unlimited_ammo = no limit
    int delay_left(Weapon weapon) const; // own turns still to pass
    int retreat_ticks() const { return retreat_left_; }
    // Rules 55: sudden death once the round time is over, and the height the water has climbed to.
    bool sudden_death() const { return sudden_; }
    int round_ticks() const { return round_left_; }  // -1 without a round time
    double water_level() const { return water_level_; }  // world y; units under it are lost
    const std::vector<Crate>& crates() const { return crates_; }
    const Pickup& last_pickup() const { return pickup_; }
    int fuse_choice() const { return fuse_setting_; }   // seconds chosen with the fuse keys, 0 = the weapon's default
    int active_team() const { return active_team_; }
    int winner() const { return winner_; } // -1 is a draw or no winner yet.
    int turn_ticks() const { return remaining_; }
    int turns_taken() const { return turns_taken_; }
    int tick() const { return tick_; }
    double charge() const { return charge_; }
    double wind() const { return wind_; }
    Weapon weapon() const { return weapon_; }
    bool is_ai_turn() const { return active_team_ == 0 ? config_.ai_first_team : config_.ai_opponents; }
    std::uint64_t state_hash() const;

private:
    Match(Config config, Terrain terrain);
    void start_turn(int team);
    void end_turn();
    void update_units();
    void update_rope(const Input& input);  // rules 51: rope flight, hook, swing, reel and release
    void update_barrels();
    void update_map_mines();
    void detonate_barrels(Vec2 position, double radius);
    void fire(double power);
    void detonate(Vec2 position, Weapon weapon);
    void update_projectiles();
    void split(const Shot& carrier, std::vector<Shot>& next);
    void emit(EventKind kind, Vec2 position, Weapon weapon = Weapon::shell,
              int amount = 0, int team = -1);
    void update_ai();
    void update_ai_sliced();  // rules 5: weapon choice, walking, search spread over ticks
    void walk_active(int direction);
    void call_airstrike(int x);
    void use_arsenal(const Input& input);  // rules 18: guns, melee, strikes, tools, global effects
    void scatter(const Shot& carrier, std::vector<Shot>& next, Weapon child, int count);
    void damage_unit(Unit& unit, Weapon weapon, int amount, double push);
    void shoot(const WeaponDef& def, Weapon weapon);
    void shoot_pellets(const WeaponDef& def, Weapon weapon, int pellets);
    void update_volley();
    std::uint32_t random();
    double arsenal_radius(Weapon weapon, const WeaponDef& def) const;
    void reset_ai_search();
    Vec2 predicted_impact(const Unit& unit, double angle, int facing, double power) const;
    Vec2 predicted_impact(const Unit& unit, double angle, int facing, double power, Weapon weapon) const;
    bool body_clear(Vec2 position) const;
    void spawn_on_land();  // rules 54: units, barrels and mines on drawn maps start on random standing places

    Config config_;
    Terrain terrain_;
    std::shared_ptr<const std::vector<std::uint8_t>> initial_cells_;
    std::vector<Unit> units_;
    std::vector<std::size_t> next_unit_;
    std::size_t active_ = 0;
    int active_team_ = 0;
    int winner_ = -1;
    Phase phase_ = Phase::aiming;
    Weapon weapon_ = Weapon::shell;
    std::vector<Shot> projectiles_;
    std::vector<Shot> next_projectiles_;
    std::vector<Blast> blasts_;
    std::vector<Barrel> barrels_;
    std::vector<MapMine> map_mines_;
    std::vector<Event> events_;
    int tick_ = 0;
    int remaining_ = 0;
    int settle_ticks_ = 0;
    int volley_left_ = 0;   // rules 44: pellets still to fire
    int volley_wait_ = 0;   // rules 44: ticks until the next pellet
    int volley_gap_ = 0;
    int turn_age_ = 0;
    int turns_taken_ = 0;
    double charge_ = 0;
    double wind_ = 0;
    bool switched_allowed_ = true;
    std::uint32_t rng_ = 0;
    bool low_gravity_ = false, fast_walk_ = false, laser_ = false, invisible_ = false, slow_fall_ = false;
    // Rules 5 AI search state (part of the state hash).
    bool guide_valid_ = false;  // rules 8: a missile in flight steers toward this point
    double guide_x_ = 0, guide_y_ = 0;
    int steer_ = 0;  // rules 50: left/right input of the current tick, steers the flying super sheep
    int fuse_setting_ = 0;  // rules 7: seconds, 0 = default
    std::array<WeaponTable, 6> stock_{};     // rules 55
    std::array<int, 6> team_turns_{};
    std::array<Weapon, 6> kept_weapon_{};    // the weapon each team last held
    int retreat_left_ = 0, retreat_health_ = 0;  // being hurt ends the retreat
    bool schemed() const { return config_.rules_version >= 55; }
    int round_left_ = -1;
    bool sudden_ = false;
    double water_level_ = world_height;
    void advance_sudden_death();
    std::vector<Crate> crates_;
    Pickup pickup_;
    std::uint32_t crate_state_ = 0;
    void drop_crate();
    void update_crates();
    void detonate_crates(Vec2 position, double radius);
    void consume(Weapon weapon);
    void begin_retreat();
    void hold_available_weapon(Weapon preferred);
    void jump_active();
    int ai_cursor_ = 0, ai_walk_ = 0, ai_walk_dir_ = 1, ai_walks_ = 0;
    std::array<int, 6> ai_strikes_{};  // rules 54: air strikes each CPU team has called
    int ai_best_weapon_ = 0, ai_best_facing_ = 1, ai_best_angle_ = 50;
    double ai_best_score_ = 0, ai_best_power_ = 0.5;
    bool ai_best_hits_ = false;
};

} // namespace artillery
