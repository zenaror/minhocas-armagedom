// SPDX-License-Identifier: MPL-2.0
#include "replay.hpp"

#include <algorithm>
#include <array>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>

namespace artillery {
namespace {
constexpr std::array<std::uint8_t, 4> magic{'A', 'R', 'T', 'R'};
constexpr std::uint16_t legacy_format = 1;
constexpr std::uint16_t format_version = 2;
constexpr std::uint16_t targeted_format = 3;  // rules >= 6: runs also carry the target point
constexpr std::uint16_t action_mask = 0x3fffu;
constexpr std::uint16_t fused_mask = 0x1fffu;  // rules 7 adds the 3-bit fuse; rules 57 the high jump above it
constexpr std::uint16_t targeted_mask = 0x3ffu;
constexpr std::uint16_t legacy_action_mask = 0x1ffu;

std::uint16_t format_for(std::uint16_t rules) {
    return rules < 3 ? legacy_format : (rules < 6 ? format_version : targeted_format);
}

std::uint16_t pack_axis(int axis) {
    switch (axis) {
    case 0: return 0;
    case 1: return 1;
    case -1: return 2;
    default: throw std::invalid_argument("invalid replay input axis");
    }
}

int unpack_axis(std::uint16_t axis) {
    if (axis == 3) throw std::runtime_error("invalid encoded replay axis");
    return axis == 2 ? -1 : static_cast<int>(axis);
}

std::uint16_t pack(const Input& input) {
    return pack_axis(input.move) | (pack_axis(input.aim) << 2) |
           (input.jump ? 1u << 4 : 0u) | (input.switch_unit ? 1u << 5 : 0u) |
           (input.change_weapon ? 1u << 6 : 0u) | (input.charging ? 1u << 7 : 0u) |
           (input.release ? 1u << 8 : 0u) | (input.has_target ? 1u << 9 : 0u) |
           (static_cast<unsigned>(std::clamp(input.fuse_seconds, 0, 5)) << 10) |
           (input.high_jump ? 1u << 13 : 0u);
}

Input unpack(std::uint16_t bits) {
    if (bits & ~action_mask) throw std::runtime_error("unknown replay input bits");
    Input input;
    input.move = unpack_axis(bits & 3u);
    input.aim = unpack_axis((bits >> 2) & 3u);
    input.jump = (bits & (1u << 4)) != 0;
    input.switch_unit = (bits & (1u << 5)) != 0;
    input.change_weapon = (bits & (1u << 6)) != 0;
    input.charging = (bits & (1u << 7)) != 0;
    input.release = (bits & (1u << 8)) != 0;
    input.has_target = (bits & (1u << 9)) != 0;
    input.fuse_seconds = (bits >> 10) & 7u;
    input.high_jump = (bits & (1u << 13)) != 0;
    if (input.fuse_seconds > 5) throw std::runtime_error("invalid replay fuse");
    return input;
}

// Explicit little-endian encoding, independent of structure layout or host ABI.
// The payload checksum detects file corruption, including input ignored by a turn.
class Writer {
public:
    explicit Writer(std::ostream& output) : output_(output) {}
    void put(std::uint64_t value, unsigned bytes, bool checksum = true) {
        for (unsigned i = 0; i < bytes; ++i) {
            auto byte = static_cast<std::uint8_t>(value >> (8 * i));
            if (checksum) update(byte);
            output_.put(static_cast<char>(byte));
        }
        if (!output_) throw std::runtime_error("failed to write replay");
    }
    std::uint64_t hash() const { return hash_; }

private:
    void update(std::uint8_t byte) { hash_ = (hash_ ^ byte) * 1099511628211ull; }
    std::ostream& output_;
    std::uint64_t hash_ = 14695981039346656037ull;
};

class Reader {
public:
    explicit Reader(std::istream& input) : input_(input) {}
    std::uint64_t get(unsigned bytes, bool checksum = true) {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < bytes; ++i) {
            const int c = input_.get();
            if (c == std::char_traits<char>::eof())
                throw std::runtime_error("truncated replay");
            const auto byte = static_cast<std::uint8_t>(c);
            if (checksum) hash_ = (hash_ ^ byte) * 1099511628211ull;
            value |= static_cast<std::uint64_t>(byte) << (8 * i);
        }
        return value;
    }
    std::uint64_t hash() const { return hash_; }

private:
    std::istream& input_;
    std::uint64_t hash_ = 14695981039346656037ull;
};

void verify_state(const Match& match, std::uint64_t expected) {
    if (match.state_hash() != expected)
        throw std::runtime_error("replay state mismatch at tick " + std::to_string(match.tick()));
}
}

Replay::Replay(Config config) : config_(config) {
    validate_match_config(config_);
}

void Replay::advance(Match& match, const Input& input) {
    if (!(match.config() == config_) || match.tick() != static_cast<int>(ticks_))
        throw std::invalid_argument("replay and live match are out of sync");
    if (match.phase() == Phase::finished) return;
    if (ticks_ == replay_tick_limit)
        throw std::runtime_error("replay has reached its maximum duration");
    auto action = pack(input);
    if (config_.rules_version < 7) action &= targeted_mask;  // older rules ignore the fuse
    else if (config_.rules_version < 57) action &= fused_mask;
    // Reserve storage before changing the simulation so a failed allocation
    // cannot lose an input from an otherwise advanced match.
    if ((ticks_ + 1) % replay_checkpoint_interval == 0 &&
        checkpoints_.size() == checkpoints_.capacity())
        checkpoints_.reserve(checkpoints_.size() * 2 + 1);
    const std::uint16_t tx = input.has_target ? static_cast<std::uint16_t>(std::clamp(input.target_x, 0, 65535)) : 0;
    const std::uint16_t ty = input.has_target ? static_cast<std::uint16_t>(std::clamp(input.target_y, 0, 65535)) : 0;
    if (runs_.empty() || runs_.back().action != action || runs_.back().target_x != tx ||
        runs_.back().target_y != ty)
        runs_.push_back({0, action, tx, ty});
    match.step(input);
    ++runs_.back().count;
    ++ticks_;
    if (ticks_ % replay_checkpoint_interval == 0)
        checkpoints_.push_back({ticks_, match.state_hash()});
    final_hash_.reset();
}

void Replay::write(std::ostream& output, const Match& end) const {
    if (!(end.config() == config_) || end.tick() != static_cast<int>(ticks_))
        throw std::invalid_argument("replay and end state are out of sync");
    Writer writer(output);
    for (auto byte : magic) writer.put(byte, 1);
    writer.put(format_for(config_.rules_version), 2);
    writer.put(config_.rules_version, 2);
    writer.put(config_.seed, 4);
    writer.put(config_.teams, 1);
    writer.put(config_.units_per_team, 1);
    writer.put((config_.ai_opponents ? 1u : 0u) | (config_.ai_first_team ? 2u : 0u), 1);
    if (config_.rules_version >= 3) {
        writer.put(static_cast<unsigned>(config_.arena), 1);
        writer.put(static_cast<unsigned>(config_.mode), 1);
        writer.put(config_.turn_limit, 1);
    }
    if (config_.rules_version >= 22) writer.put(static_cast<unsigned>(config_.weapon_lock), 1);
    if (config_.rules_version >= 23) writer.put(static_cast<unsigned>(config_.objective), 1);
    if (config_.rules_version >= 55) {
        const Scheme& s = config_.scheme;
        for (const int value : {s.turn_seconds, s.retreat_seconds, s.round_minutes, s.sudden_death, s.water_rise, s.energy,
                                s.weapon_crates, s.health_crates, s.utility_crates, s.crate_health, s.mine_delay,
                                static_cast<int>(s.fall_damage)})
            writer.put(static_cast<unsigned>(value), 1);
        const auto slots = static_cast<std::size_t>(weapon_slots(config_.rules_version));
        for (const auto* table : {&s.ammo, &s.delay, &s.crate_weight})
            for (std::size_t i = 0; i < slots; ++i) writer.put((*table)[i], 1);
        writer.put(config_.scenario ? 1 : 0, 1);
        if (const Scenario* scenario = config_.scenario.get()) {
            writer.put(static_cast<unsigned>(scenario->goal), 1);
            writer.put(scenario->indestructible_land ? 1 : 0, 1);
            writer.put(static_cast<unsigned>(scenario->wind_percent), 1);
            writer.put(scenario->fixed_wind ? 1 : 0, 1);
            writer.put(static_cast<std::uint16_t>(scenario->wind), 2);
            writer.put(scenario->teams.size(), 1);
            for (const auto& team : scenario->teams) {
                writer.put(team.cpu ? 1 : 0, 1);
                writer.put(static_cast<unsigned>(team.alliance), 1);
                writer.put(static_cast<unsigned>(team.skill), 1);
                writer.put(static_cast<unsigned>(team.name), 1);
                writer.put(team.units.size(), 1);
                for (const auto& unit : team.units) {
                    writer.put(static_cast<std::uint16_t>(unit.x), 2);
                    writer.put(static_cast<std::uint16_t>(unit.y), 2);
                    writer.put(static_cast<unsigned>(unit.energy), 2);
                    writer.put((unit.vital ? 1u : 0u) | (unit.stationary ? 2u : 0u), 1);
                    writer.put(static_cast<unsigned>(unit.name), 1);
                    if (config_.rules_version >= 56) {
                        writer.put(static_cast<unsigned>(unit.weapon + 1), 1);
                        writer.put(static_cast<std::uint16_t>(unit.radius), 2);
                    }
                }
                for (std::size_t i = 0; i < slots; ++i) writer.put(team.ammo[i], 1);
                for (std::size_t i = 0; i < slots; ++i) writer.put(team.delay[i], 1);
            }
            writer.put(static_cast<unsigned>(scenario->time_limit), 2);
            writer.put((scenario->scored ? 1u : 0u) | (scenario->repeats ? 2u : 0u) |
                       (config_.rules_version >= 56 && scenario->all_crates ? 4u : 0u), 1);
            writer.put(scenario->events.size(), 2);
            writer.put(scenario->sequence.size(), 2);
            const auto put_event = [&](const ScenarioEvent& event) {
                writer.put(static_cast<unsigned>(event.turn), 2);
                writer.put(static_cast<unsigned>(event.kind), 1);
                writer.put(static_cast<std::uint16_t>(event.x), 2);
                writer.put(static_cast<std::uint16_t>(event.y), 2);
                writer.put(static_cast<unsigned>(event.weapon), 1);
                writer.put(static_cast<unsigned>(event.amount), 2);
                writer.put((event.on_ground ? 1u : 0u) | (event.vital ? 2u : 0u), 1);
                writer.put(static_cast<unsigned>(event.bonus), 1);
                writer.put(static_cast<unsigned>(event.fall), 1);
            };
            for (const auto& event : scenario->events) put_event(event);
            for (const auto& event : scenario->sequence) put_event(event);
        }
    }
    if (given_map(config_.arena)) {
        std::vector<std::uint32_t> lengths;  // alternating empty/solid runs, starting with empty
        bool solid = false;
        std::uint32_t length = 0;
        for (auto cell : map_) {
            if ((cell != 0) != solid) { lengths.push_back(length); length = 0; solid = !solid; }
            ++length;
        }
        lengths.push_back(length);
        writer.put(lengths.size(), 4);
        for (auto value : lengths) writer.put(value, 4);
    }
    writer.put(ticks_, 4);
    writer.put(runs_.size(), 4);
    writer.put(checkpoints_.size(), 4);
    for (const Run& run : runs_) {
        writer.put(run.count, 4);
        writer.put(run.action, 2);
        if (config_.rules_version >= 6) {
            writer.put(run.target_x, 2);
            writer.put(run.target_y, 2);
        }
    }
    for (const Checkpoint& checkpoint : checkpoints_) {
        writer.put(checkpoint.tick, 4);
        writer.put(checkpoint.hash, 8);
    }
    writer.put(end.state_hash(), 8);
    writer.put(writer.hash(), 8, false);
}

Replay Replay::read(std::istream& input) {
    Reader reader(input);
    for (auto byte : magic)
        if (reader.get(1) != byte) throw std::runtime_error("not an artillery replay");
    const auto format = reader.get(2);
    if (format != legacy_format && format != format_version && format != targeted_format)
        throw std::runtime_error("unsupported replay format");
    Config config;
    config.rules_version = static_cast<std::uint16_t>(reader.get(2));
    if (format != format_for(config.rules_version))
        throw std::runtime_error("incompatible replay format and rules");
    config.seed = static_cast<std::uint32_t>(reader.get(4));
    config.teams = static_cast<int>(reader.get(1));
    config.units_per_team = static_cast<int>(reader.get(1));
    const auto flags = reader.get(1);
    if (flags & ~3ull) throw std::runtime_error("unknown replay configuration flags");
    config.ai_opponents = (flags & 1) != 0;
    config.ai_first_team = (flags & 2) != 0;
    if (format != legacy_format) {
        config.arena = static_cast<Arena>(reader.get(1));
        config.mode = static_cast<MatchMode>(reader.get(1));
        config.turn_limit = static_cast<int>(reader.get(1));
    }
    if (config.rules_version >= 22) config.weapon_lock = static_cast<int>(reader.get(1));
    if (config.rules_version >= 23) config.objective = static_cast<int>(reader.get(1));
    if (config.rules_version >= 55) {
        Scheme& s = config.scheme;
        for (int* value : {&s.turn_seconds, &s.retreat_seconds, &s.round_minutes, &s.sudden_death, &s.water_rise, &s.energy,
                           &s.weapon_crates, &s.health_crates, &s.utility_crates, &s.crate_health, &s.mine_delay})
            *value = static_cast<int>(reader.get(1));
        s.fall_damage = reader.get(1) != 0;
        const auto slots = static_cast<std::size_t>(weapon_slots(config.rules_version));
        for (auto* table : {&s.ammo, &s.delay, &s.crate_weight})
            for (std::size_t i = 0; i < slots; ++i) (*table)[i] = static_cast<std::uint8_t>(reader.get(1));
        if (reader.get(1)) {
            auto scenario = std::make_shared<Scenario>();
            const auto number = [&](int bytes) { return static_cast<int>(reader.get(bytes)); };
            const auto coordinate = [&] { return static_cast<int>(static_cast<std::int16_t>(reader.get(2))); };
            const int goal = number(1);
            if (goal > static_cast<int>(Goal::collect_crate)) throw std::runtime_error("invalid replay scenario");
            scenario->goal = static_cast<Goal>(goal);
            scenario->indestructible_land = number(1) != 0;
            scenario->wind_percent = number(1);
            scenario->fixed_wind = number(1) != 0;
            scenario->wind = coordinate();
            const int teams = number(1);
            if (teams > 6) throw std::runtime_error("invalid replay scenario");
            for (int t = 0; t < teams; ++t) {
                ScenarioTeam team;
                team.cpu = number(1) != 0;
                team.alliance = number(1);
                team.skill = number(1);
                team.name = number(1);
                const int units = number(1);
                if (units > 8) throw std::runtime_error("invalid replay scenario");
                for (int n = 0; n < units; ++n) {
                    ScenarioUnit unit;
                    unit.x = coordinate();
                    unit.y = coordinate();
                    unit.energy = number(2);
                    const int flags = number(1);
                    unit.vital = (flags & 1) != 0;
                    unit.stationary = (flags & 2) != 0;
                    unit.name = number(1);
                    if (config.rules_version >= 56) {
                        unit.weapon = number(1) - 1;
                        unit.radius = number(2);
                        if (unit.weapon >= weapon_count) throw std::runtime_error("invalid replay scenario");
                    }
                    team.units.push_back(unit);
                }
                for (std::size_t i = 0; i < slots; ++i) team.ammo[i] = static_cast<std::uint8_t>(number(1));
                for (std::size_t i = 0; i < slots; ++i) team.delay[i] = static_cast<std::uint8_t>(number(1));
                scenario->teams.push_back(std::move(team));
            }
            scenario->time_limit = number(2);
            const int drill = number(1);
            scenario->scored = (drill & 1) != 0;
            scenario->repeats = (drill & 2) != 0;
            scenario->all_crates = (drill & 4) != 0;
            const int events = number(2), steps = number(2);
            if (events > 512 || steps > 512) throw std::runtime_error("invalid replay scenario");
            for (int n = 0; n < events + steps; ++n) {
                ScenarioEvent event;
                event.turn = number(2);
                const int kind = number(1);
                if (kind > static_cast<int>(ScenarioKind::target)) throw std::runtime_error("invalid replay scenario");
                event.kind = static_cast<ScenarioKind>(kind);
                event.x = coordinate();
                event.y = coordinate();
                event.weapon = number(1);
                if (event.weapon >= weapon_count) throw std::runtime_error("invalid replay scenario");
                event.amount = number(2);
                const int flags = number(1);
                event.on_ground = (flags & 1) != 0;
                event.vital = (flags & 2) != 0;
                event.bonus = number(1);
                event.fall = number(1);
                (n < events ? scenario->events : scenario->sequence).push_back(event);
            }
            config.scenario = std::move(scenario);
        }
    }
    std::vector<std::uint8_t> map;
    if (given_map(config.arena)) {
        const auto total = static_cast<std::size_t>(world_width) * world_height;
        const auto count = reader.get(4);
        if (count == 0 || count > total + 1) throw std::runtime_error("invalid replay map");
        bool solid = false;
        for (std::uint64_t i = 0; i < count; ++i) {
            const auto length = reader.get(4);
            if (length > total - map.size()) throw std::runtime_error("invalid replay map run");
            map.insert(map.end(), static_cast<std::size_t>(length), solid ? 1 : 0);
            solid = !solid;
        }
        if (map.size() != total) throw std::runtime_error("incomplete replay map");
    }
    Replay replay(config);
    replay.map_ = std::move(map);
    replay.ticks_ = static_cast<std::uint32_t>(reader.get(4));
    const auto run_count = reader.get(4);
    const auto checkpoint_count = reader.get(4);
    if (replay.ticks_ > replay_tick_limit || run_count > replay.ticks_ ||
        checkpoint_count != replay.ticks_ / replay_checkpoint_interval)
        throw std::runtime_error("invalid replay sizes");

    std::uint32_t total = 0;
    for (std::uint64_t i = 0; i < run_count; ++i) {
        const auto count = static_cast<std::uint32_t>(reader.get(4));
        const auto action = static_cast<std::uint16_t>(reader.get(2));
        std::uint16_t tx = 0, ty = 0;
        if (config.rules_version >= 6) {
            tx = static_cast<std::uint16_t>(reader.get(2));
            ty = static_cast<std::uint16_t>(reader.get(2));
        }
        if (action & ~(config.rules_version >= 57 ? action_mask : config.rules_version >= 7 ? fused_mask : config.rules_version >= 6 ? targeted_mask : legacy_action_mask))
            throw std::runtime_error("unknown replay input bits");
        const Input decoded = unpack(action);
        if (!decoded.has_target && (tx || ty)) throw std::runtime_error("target without flag");
        if (!count || count > replay.ticks_ - total)
            throw std::runtime_error("invalid replay run length");
        total += count;
        replay.runs_.push_back({count, action, tx, ty});
    }
    if (total != replay.ticks_) throw std::runtime_error("incomplete replay timeline");
    for (std::uint64_t i = 0; i < checkpoint_count; ++i) {
        const auto tick = static_cast<std::uint32_t>(reader.get(4));
        if (tick != (i + 1) * replay_checkpoint_interval)
            throw std::runtime_error("invalid replay checkpoint order");
        replay.checkpoints_.push_back({tick, reader.get(8)});
    }
    replay.final_hash_ = reader.get(8);
    if (reader.get(8, false) != reader.hash())
        throw std::runtime_error("replay payload checksum mismatch");
    if (input.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("unexpected bytes after replay");
    if (input.bad()) throw std::runtime_error("replay read error");
    return replay;
}

Match Replay::restore() const {
    ReplayPlayer player(*this);
    while (player.advance()) {}
    return player.match();
}

ReplayPlayer::ReplayPlayer(const Replay& replay)
    : replay_(replay), match_(replay.map_.empty() ? Match(replay.config_) : Match(replay.config_, replay.map_)) {
    if (!replay_.ticks_ && replay_.final_hash_) verify_state(match_, *replay_.final_hash_);
}

bool ReplayPlayer::advance() {
    if (finished()) return false;
    const auto& run = replay_.runs_.at(run_index_);
    Input input = unpack(run.action);
    input.target_x = run.target_x;
    input.target_y = run.target_y;
    match_.step(input);
    ++cursor_;
    if (match_.tick() != static_cast<int>(cursor_))
        throw std::runtime_error("replay has inputs after the match ended");
    if (++run_offset_ == run.count) {
        ++run_index_;
        run_offset_ = 0;
    }
    if (checkpoint_index_ < replay_.checkpoints_.size()) {
        const auto& checkpoint = replay_.checkpoints_[checkpoint_index_];
        if (cursor_ == checkpoint.tick) {
            verify_state(match_, checkpoint.hash);
            ++checkpoint_index_;
        }
    }
    if (finished() && replay_.final_hash_) verify_state(match_, *replay_.final_hash_);
    return true;
}

} // namespace artillery
