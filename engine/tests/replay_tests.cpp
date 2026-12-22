// SPDX-License-Identifier: MPL-2.0
#include "replay.hpp"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

template<class Function>
void expect_failure(Function function, const char* reason) {
    try { function(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error(reason);
}

std::string encode(const Replay& replay, const Match& match) {
    std::ostringstream output(std::ios::binary);
    replay.write(output, match);
    return output.str();
}

Replay decode(const std::string& bytes) {
    std::istringstream input(bytes, std::ios::binary);
    return Replay::read(input);
}

Input scripted_input(int tick) {
    Input action;
    if (tick == 0) action.switch_unit = true;
    if (tick >= 10 && tick < 40) action.move = 1;
    if (tick == 30) action.jump = true;
    if (tick >= 50 && tick < 64) action.aim = 1;
    if (tick == 70) action.change_weapon = true;
    if (tick >= 680 && tick < 745) action.charging = true;
    if (tick == 745) action.release = true;
    return action;
}
}

int main() {
    try {
        {   // a custom map travels inside the tape and the recording verifies
            std::vector<std::uint8_t> mask(static_cast<std::size_t>(world_width) * world_height, 0);
            for (int y = 330; y < world_height - 12; ++y)
                for (int x = 0; x < world_width; ++x) mask[y * world_width + x] = (x / 90 + y / 40) % 7 != 0;
            Config config; config.seed = 12; config.teams = 2; config.units_per_team = 2;
            config.ai_first_team = true;
            Match match(config, mask);
            Replay tape(match.config());
            tape.set_map(mask);
            for (int i = 0; i < 900; ++i) tape.advance(match, Input{});
            const auto bytes = encode(tape, match);
            const Replay loaded = decode(bytes);
            check(loaded.map() == mask, "custom map restored from tape");
            check(loaded.restore().state_hash() == match.state_hash(), "custom map replay verifies");
        }
        // Rules-1 fixtures: recordings made by the previous native build,
        // including a complete AI match and a real keyboard-controlled shot.
        const std::string legacy[] = {
            "415254520100010004000000020203c90300000100000001000000c9030000000058020000290a25b6edd1a83d41085ae71099b4a58804e9835ace86e1",
            "41525452010001000d0000000202008b0000000a000000000000002400000000000100000020001000000001000100000000000d00000004000100000000000100000040003000000080000100000000011500000000001d6ad6d6a9e9f0a9537db03188a874d4"
        };
        const std::uint64_t expected[] = {0xa5b49910e75a0841ull, 0xa9f0e9a9d6d66a1dull};
        for (std::size_t index = 0; index < 2; ++index) {
            std::string bytes;
            for (std::size_t i = 0; i < legacy[index].size(); i += 2)
                bytes.push_back(static_cast<char>(std::stoul(legacy[index].substr(i, 2), nullptr, 16)));
            auto old = decode(bytes);
            check(old.config().rules_version == 1, "legacy rules preserved");
            check(old.restore().state_hash() == expected[index], "legacy replay compatibility");
        }
        Config config;
        config.seed = 13;
        config.ai_opponents = false;
        Replay empty(config);
        Match match(config);
        auto zero = decode(encode(empty, match));
        check(zero.restore().state_hash() == match.state_hash(), "zero-tick replay");
        Input invalid;
        invalid.move = 3;
        expect_failure([&] { empty.advance(match, invalid); }, "invalid input accepted");
        check(match.tick() == 0, "invalid input advanced simulation");

        Replay tape(config);
        for (int tick = 0; tick < 760; ++tick) tape.advance(match, scripted_input(tick));
        check(match.phase() == Phase::projectile, "partial save fixture should contain an in-flight shot");
        const std::string saved = encode(tape, match);
        Replay loaded = decode(saved);
        Match resumed = loaded.restore();
        check(resumed.state_hash() == match.state_hash(), "resume failed mid-flight");
        check(loaded.ticks() == 760, "resume tick differed");
        check(encode(loaded, resumed) == saved, "round-trip file was not byte identical");
        for (int tick = 760; tick < 1300; ++tick) {
            tape.advance(match, {});
            loaded.advance(resumed, {});
            if (tick % 30 == 0)
                check(match.state_hash() == resumed.state_hash(), "continuation diverged");
        }
        check(encode(tape, match) == encode(loaded, resumed), "continued recording differs after resume");
        check(decode(encode(tape, match)).restore().state_hash() == match.state_hash(),
              "continued recording could not be restored");

        expect_failure([&] { decode(saved.substr(0, saved.size() - 1)); }, "truncated replay accepted");
        expect_failure([&] { decode(saved + "x"); }, "trailing bytes accepted");
        auto tampered = saved;
        tampered[12] ^= 1;
        expect_failure([&] { decode(tampered); }, "tampered header accepted");
        tampered = saved;
        tampered[15] = static_cast<char>(0xff);
        tampered[16] = static_cast<char>(0xff);
        tampered[17] = static_cast<char>(0xff);
        tampered[18] = static_cast<char>(0xff);
        expect_failure([&] { decode(tampered); }, "oversized timeline accepted");
        Match wrong(config);
        for (int i = 0; i < 760; ++i) wrong.step();
        const auto inconsistent = decode(encode(decode(saved), wrong));
        expect_failure([&] { inconsistent.restore(); }, "incorrect final state accepted");

        Config ai;
        ai.seed = 4;
        ai.units_per_team = 2;
        ai.ai_first_team = true;
        Match duel(ai);
        Replay complete(ai);
        while (duel.phase() != Phase::finished && duel.tick() < 18000) complete.advance(duel, {});
        check(duel.phase() == Phase::finished, "complete AI replay fixture did not end");
        const auto encoded = encode(complete, duel);
        Match replayed = decode(encoded).restore();
        check(replayed.state_hash() == duel.state_hash(), "complete replay diverged");
        check(replayed.winner() == duel.winner(), "winner differs after replay");
        complete.advance(duel, {});
        check(complete.ticks() == static_cast<std::uint32_t>(duel.tick()), "post-game input recorded");
        std::cout << "Saved/resumed 760 ticks, extended to " << match.tick()
                  << "; complete AI replay " << duel.tick() << " ticks, " << encoded.size()
                  << " bytes; deterministic hashes and rejection checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
