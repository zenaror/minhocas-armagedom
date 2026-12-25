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
constexpr std::uint16_t current_rules_version = 57;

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
    void set_indestructible(bool value) { indestructible_ = value; }  // blasts leave no craters
    const std::vector<std::uint8_t>& cells() const { return cells_; }
    // Bounding box of the cells cleared since the last clear_dirty(), for
    // renderers that keep a persistent image. Consumers that read a cell's
    // upper neighbour should grow it by one pixel. Not part of the state hash.
    Rect dirty_rect() const;
    void clear_dirty() const;
    void fill_rect(int x0, int y0, int x1, int y1);  // rules 18: girders add terrain
    // Rules 56: a cavern's roof is a strip nothing can cut; the rest of the ceiling is ordinary land.
    void set_ceiling(int rows) { ceiling_ = rows; fill_rect(0, 0, world_width - 1, rows - 1); }

private:
    std::vector<std::uint8_t> cells_;
    std::uint64_t revision_ = 0;
    bool indestructible_ = false;
    int ceiling_ = 0;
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
    bool buried = false;  // rules 55: a fallen unit has gone off and left its grave
    bool frozen = false;  // rules 56: nothing hurts it until its team's next turn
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
    suicidebomber, molebomb, flamethrower, gascanister, magicbullet,
    // Rules 56: the rest of the reference's weapons.
    madcow, mingvase, carpetbomb, sheepstrike, molesquadron, mbbomb, girderpack, freeze, doubledamage
};
constexpr int weapon_count = static_cast<int>(Weapon::doubledamage) + 1;
// How many weapon entries a match of these rules keeps and records.
constexpr int weapon_slots(std::uint16_t rules) { return rules >= 56 ? weapon_count : static_cast<int>(Weapon::magicbullet) + 1; }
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

// Rules 55: a designed match, as a reference mission file describes one. Positions are world cells.
struct ScenarioUnit {
    int x = 0, y = 0, energy = 100;
    bool vital = false;       // the mission depends on this unit
    bool stationary = false;  // may not walk or jump (the reference's artillery mode)
    int name = 0;             // for interfaces
    // Rules 56, computer units: the only weapon it may use (-1 = any), and how far (world cells, across plus down,
    // from where it fires) hurting an enemy still counts for it (0 = anywhere).
    int weapon = -1;
    int radius = 0;
};
struct ScenarioTeam {
    bool cpu = false;
    int alliance = 0;  // teams of one alliance win together
    int skill = 100;   // computer aim, 0..100
    int name = 0;
    std::vector<ScenarioUnit> units;
    WeaponTable ammo = weapon_table(unlimited_ammo), delay{};
};
// Things placed on the map, and disasters that strike between turns.
enum class ScenarioKind { weapon_crate, health_crate, mine, barrel, earthquake, nuclear, armageddon, flood, target };
struct ScenarioEvent {
    int turn = 0;  // happens when this many turns have been taken
    ScenarioKind kind = ScenarioKind::mine;
    int x = 0, y = 0;
    int weapon = 0;   // weapon crate content
    int amount = 1;   // ammunition or health in a crate, reference pixels of a flood
    bool on_ground = true;
    bool vital = false;  // the crate the mission is about
    int bonus = 0;       // seconds a training gains when this is taken
    int fall = 0;        // how fast a target in the air comes down
};
enum class Goal { eliminate, destroy_crate, survive, collect_crate };
struct Scenario {
    Goal goal = Goal::eliminate;
    bool indestructible_land = false;
    int wind_percent = 100;  // of the usual strength
    bool fixed_wind = false;
    int wind = 0;            // the fixed wind, -100..100 percent of the strongest
    std::vector<ScenarioTeam> teams;  // the first one is the player's
    std::vector<ScenarioEvent> events;
    // A training is one unbroken turn against the clock. Its targets and crates come in steps (`turn` of each
    // entry); a step appears when everything of the one before has been taken.
    int time_limit = 0;    // seconds, 0 = not a training
    bool scored = false;   // goes on until the time is out and counts what was taken
    bool repeats = false;  // the steps start over after the last one
    std::vector<ScenarioEvent> sequence;
    bool all_crates = false;  // rules 56: the crate goal is met only when no crate is left or still to come
};
inline bool operator==(const ScenarioUnit& a, const ScenarioUnit& b) {
    return a.x == b.x && a.y == b.y && a.energy == b.energy && a.vital == b.vital && a.stationary == b.stationary &&
           a.name == b.name && a.weapon == b.weapon && a.radius == b.radius;
}
inline bool operator==(const ScenarioTeam& a, const ScenarioTeam& b) {
    return a.cpu == b.cpu && a.alliance == b.alliance && a.skill == b.skill && a.name == b.name && a.units == b.units &&
           a.ammo == b.ammo && a.delay == b.delay;
}
inline bool operator==(const ScenarioEvent& a, const ScenarioEvent& b) {
    return a.turn == b.turn && a.kind == b.kind && a.x == b.x && a.y == b.y && a.weapon == b.weapon &&
           a.amount == b.amount && a.on_ground == b.on_ground && a.vital == b.vital && a.bonus == b.bonus && a.fall == b.fall;
}
inline bool operator==(const Scenario& a, const Scenario& b) {
    return a.all_crates == b.all_crates && a.goal == b.goal && a.indestructible_land == b.indestructible_land && a.wind_percent == b.wind_percent &&
           a.fixed_wind == b.fixed_wind && a.wind == b.wind && a.teams == b.teams && a.events == b.events &&
           a.time_limit == b.time_limit && a.scored == b.scored && a.repeats == b.repeats && a.sequence == b.sequence;
}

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
    int part = 0;           // rules 56: the stage a shot is in (jumping, digging, shard)
    int bounces = 0;        // rules 56: contacts left, or ticks of digging left
};

// Rules 31: explosive barrels stand on the terrain in skirmish matches; any blast that reaches one sets it off.
struct Barrel {
    Vec2 position;
    double fall = 0.0;  // rules 56: cells a tick while it has no ground
};

// Rules 32: map mines wait on the ground; a unit stepping close arms one, and it goes off a second later.
struct MapMine {
    Vec2 position;
    int fuse = -1;  // -1 idle, else ticks left
    double fall = 0.0;  // rules 56
};

// Rules 55: a crate parachutes in at the start of some turns; touching it takes what it holds.
enum class CrateKind { weapon, health, utility };
struct Crate {
    Vec2 position;
    CrateKind kind = CrateKind::weapon;
    Weapon content = Weapon::shell;  // weapon and utility crates
    bool landed = false;
    int amount = 0;      // 0 = one of the weapon, or the scheme's health
    bool vital = false;  // a mission is about this crate
    bool step = false;   // part of a training's current step
    int bonus = 0;
    bool settled = false;  // rules 56: it has been on the ground; from then on it falls like anything else
    double fall = 0.0;
};
struct Target {
    Vec2 position;
    double fall = 0.0;  // cells a tick
    int bonus = 0;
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
    bool high_jump = false;  // rules 57: straight up; a second press while the worm crouches turns it into a backflip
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
    std::shared_ptr<const Scenario> scenario;  // rules 55, with a drawn map
};

void validate_match_config(const Config& config);

inline bool operator==(const Config& a, const Config& b) {
    return a.seed == b.seed && a.teams == b.teams && a.units_per_team == b.units_per_team &&
           a.ai_opponents == b.ai_opponents && a.ai_first_team == b.ai_first_team && a.scheme == b.scheme &&
           (a.scenario == b.scenario || (a.scenario && b.scenario && *a.scenario == *b.scenario)) &&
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
    // Trainings: what is left to hit, how many have been taken and the ticks spent so far.
    const std::vector<Target>& targets() const { return targets_; }
    int taken() const { return taken_; }
    int elapsed_ticks() const { return elapsed_; }
    int turn_ticks() const { return remaining_; }
    int turns_taken() const { return turns_taken_; }
    int tick() const { return tick_; }
    double charge() const { return charge_; }
    double wind() const { return wind_; }
    Weapon weapon() const { return weapon_; }
    bool team_is_cpu(int team) const {
        if (config_.scenario) return config_.scenario->teams[static_cast<std::size_t>(team)].cpu;
        return team == 0 ? config_.ai_first_team : config_.ai_opponents;
    }
    bool is_ai_turn() const { return team_is_cpu(active_team_); }
    // Whether two teams win together.
    bool jetting() const { return jet_; }
    int jet_fuel() const { return jet_fuel_; }  // ticks of thrust left
    int jet_tank() const { return extended() ? 600 : 300; }
    // Rules 56: the girder in hand (turned with left and right) and whether it can go here; the canopy and the cord.
    static constexpr double girder_thickness = 10.0;
    double girder_angle() const;  // radians, screen coordinates: 0 is level, negative rises to the right
    double girder_length() const;
    bool girder_fits(int x, int y) const;
    bool parachuting() const { return chute_; }
    bool second_shot() const { return shots_fired_ > 0; }  // rules 57: one barrel is left
    bool doubled() const { return double_damage_; }  // rules 56: the active team's Damage x2
    int herd_left() const { return cows_left_; }
    bool on_bungee() const { return bungee_; }
    Vec2 bungee_anchor() const { return bungee_anchor_; }
    bool digging() const { return dig_left_ > 0; }
    Weapon digging_with() const { return dig_weapon_; }
    Vec2 dig_direction() const { return dig_dir_; }
    bool friendly(int a, int b) const {
        if (!config_.scenario) return a == b;
        return config_.scenario->teams[static_cast<std::size_t>(a)].alliance ==
               config_.scenario->teams[static_cast<std::size_t>(b)].alliance;
    }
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
    // Rules 57: the active worm hooked a rope and has not landed since; its next shots in the air cost nothing.
    bool roped_ = false;
    int shots_fired_ = 0;  // rules 57: the shotgun gives two shots a turn
    int second_wait_ = 0;  // ticks before a computer team fires its second one
    int crouch_left_ = 0;  // rules 57: ticks before the high jump leaves the ground, 0 = none pending
    void jump_keys(const Input& input);
    void leave_ground(double up, double forward);
    // Rules 55: the tools that work over time. A jet pack flies while it has fuel; a torch or drill digs for a while.
    bool jet_ = false;
    int jet_fuel_ = 0, dig_left_ = 0;
    Weapon dig_weapon_ = Weapon::drill;
    Vec2 dig_dir_{};
    std::uint64_t dig_hit_ = 0;                // units already hurt by this dig
    std::size_t turn_unit_ = 0;
    int turn_health_ = 0;                      // being hurt ends the turn
    void fly_jet(const Input& input);
    void dig(const Input& input);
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
    // Rules 56: the rest of the reference arsenal and the behaviour measured after version 55 was delivered.
    bool extended() const { return config_.rules_version >= 56; }
    int round_left_ = -1;
    bool sudden_ = false;
    double water_level_ = world_height;
    void advance_sudden_death();
    std::vector<Crate> crates_;
    Pickup pickup_;
    std::uint32_t crate_state_ = 0;
    std::array<WeaponTable, 6> delay_{};
    int vital_crate_taken_ = -1;  // team, or -1
    bool vital_crate_lost_ = false;
    void add_scenario_events();
    void apply_scenario_strikes();
    bool training() const;
    void update_training();
    void place_step();
    void take_item(int bonus);
    void finish_training(bool success);
    std::vector<Target> targets_;
    int step_ = 0, taken_ = 0, elapsed_ = 0;
    void raise_water(double cells);
    void bury_fallen();
    bool finish_scenario();
    bool ai_direct_attack();
    // Rules 56.
    int forced_weapon() const;
    bool within_radius(Vec2 target) const;
    bool clear_shot(const Unit& from, const Unit& target) const;
    bool ai_walk_to_shot();
    bool ai_fire_through();
    int next_team() const;
    void ai_shoot(const Unit& target, Weapon gun);
    bool walk_step(Unit& unit, int direction) const;
    Vec2 predicted_rest(const Unit& unit, double angle, int facing, double power, Weapon weapon) const;
    int girder_index_ = 12;  // 0..7 short, 8..15 long, in steps of 22.5 degrees from upright
    int girder_held_ = 0;    // the turning key of the previous tick
    bool chute_ = false, bungee_ = false;
    int hang_move_ = 0, hang_aim_ = 0;  // this tick's arrows while hanging
    Vec2 bungee_anchor_{};
    double bungee_rest_ = 0.0;
    void burst_at(Vec2 centre, int damage, Weapon weapon);
    bool use_extended(const Input& input);       // the weapons only rules 56 has
    bool own_flight(Weapon weapon) const;
    void fly_extended(Shot shot, std::vector<Shot>& next);
    void release_herd();
    int damage_factor() const { return double_damage_ ? 2 : 1; }
    int cows_left_ = 0, cow_wait_ = 0, girders_laid_ = 0;
    bool double_damage_ = false;
    void drop_object(Vec2& position, double& fall, double below);
    void hang(Unit& unit);
    void catch_on_bungee(Vec2 ledge);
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
