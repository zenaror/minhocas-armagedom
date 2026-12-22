// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"

#include <cstdint>
#include <iosfwd>
#include <vector>

namespace artillery {

constexpr std::uint32_t replay_checkpoint_interval = 600;
constexpr std::uint32_t replay_tick_limit = 2'000'000;

// Own versioned replay format. Each recorded input is interpreted by the same
// native simulation that ran the original session.
class Replay {
public:
    explicit Replay(Config config = {});

    const Config& config() const { return config_; }
    // Custom maps (Arena::custom) travel inside the tape as a run-length mask.
    void set_map(std::vector<std::uint8_t> mask) { map_ = std::move(mask); }
    const std::vector<std::uint8_t>& map() const { return map_; }
    std::uint32_t ticks() const { return ticks_; }

    // Advance the live match and record only actual simulation ticks.
    void advance(Match& match, const Input& input);
    void write(std::ostream& output, const Match& end) const;
    static Replay read(std::istream& input);

    // Restore a complete or partial match, checking all saved checkpoints.
    Match restore() const;

private:
    struct Run {
        std::uint32_t count;
        std::uint16_t action;
        std::uint16_t target_x = 0, target_y = 0;  // format 3 (rules 6), 0 without a target
    };
    struct Checkpoint {
        std::uint32_t tick;
        std::uint64_t hash;
    };

    Config config_;
    std::vector<std::uint8_t> map_;
    std::vector<Run> runs_;
    std::vector<Checkpoint> checkpoints_;
    std::uint32_t ticks_ = 0;
    std::optional<std::uint64_t> final_hash_;
    friend class ReplayPlayer;
};

class ReplayPlayer {
public:
    explicit ReplayPlayer(const Replay& replay);
    bool advance();
    const Match& match() const { return match_; }
    bool finished() const { return cursor_ == replay_.ticks_; }

private:
    const Replay& replay_;
    Match match_;
    std::size_t run_index_ = 0;
    std::size_t checkpoint_index_ = 0;
    std::uint32_t run_offset_ = 0;
    std::uint32_t cursor_ = 0;
};

} // namespace artillery
