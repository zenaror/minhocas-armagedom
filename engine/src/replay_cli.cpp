// SPDX-License-Identifier: MPL-2.0
#include "replay_file.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

using namespace artillery;

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "verify") {
            const auto tape = load_replay_file(argv[2]);
            const auto match = tape.restore();
            std::cout << "verified ticks=" << match.tick() << " state=" << std::hex << match.state_hash()
                      << std::dec << " phase=" << static_cast<int>(match.phase())
                      << " winner=" << match.winner() << '\n';
            return 0;
        }
        if (argc == 4 && std::string(argv[1]) == "audio") {
            const auto tape = load_replay_file(argv[2]);
            export_replay_audio(argv[3], tape);
            std::cout << "verified and exported audio: " << argv[3] << '\n';
            return 0;
        }
        if (argc == 4 && std::string(argv[1]) == "demo") {
            Config config;
            config.seed = static_cast<std::uint32_t>(std::stoul(argv[2]));
            config.ai_first_team = true;
            Match match(config);
            Replay tape(config);
            while (match.phase() != Phase::finished && match.tick() < 60000)
                tape.advance(match, {});
            if (match.phase() != Phase::finished) throw std::runtime_error("demo did not complete");
            save_replay_file(argv[3], tape, match);
            std::cout << "recorded ticks=" << match.tick() << " state=" << std::hex << match.state_hash()
                      << std::dec << " winner=" << match.winner() << '\n';
            return 0;
        }
        std::cerr << "Usage: artillery_replay verify FILE | demo SEED FILE | audio INPUT OUTPUT.wav\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
