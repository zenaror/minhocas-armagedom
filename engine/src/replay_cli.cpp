// SPDX-License-Identifier: MPL-2.0
#include "replay_file.hpp"
#include "resources_pc.hpp"
#include "sprites.hpp"
#include <utility>

#include <fstream>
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
                      << " winner=" << match.winner() << " mode=" << mode_name(match.config().mode)
                      << " arena=" << arena_name(match.config().arena) << " teams=" << match.config().teams << '\n';
            return 0;
        }
        if ((argc == 4 || argc == 6) && std::string(argv[1]) == "audio") {
            const auto tape = load_replay_file(argv[2]);
            ResourcePack resources;
            if (argc == 6) resources = load_pc_resources(argv[4], argv[5]);
            export_replay_audio(argv[3], tape, std::move(resources));
            std::cout << "verified and exported audio: " << argv[3] << '\n';
            return 0;
        }
        if (argc == 3 && std::string(argv[1]) == "atlas") {  // export the built-in sprites for repainting
            std::ofstream file(argv[2], std::ios::binary);
            write_bitmap(file, SpriteSet::builtin().to_atlas());
            std::cout << "wrote " << argv[2] << " (192x48)\n";
            return 0;
        }
        if (argc == 4 && std::string(argv[1]) == "resources") {
            const auto resources = load_pc_resources(argv[2], argv[3]);
            if (resources.background)
                std::cout << "background=" << resources.background->width << 'x' << resources.background->height << '\n';
            if (resources.music)
                std::cout << "music_rate=" << resources.music->source_rate() << " music_seconds="
                          << resources.music->duration_seconds() << '\n';
            for (std::size_t i = 0; i < resources.sounds.size(); ++i)
                if (!resources.sounds[i].empty())
                    std::cout << "sound_slot=" << i << " frames_48000=" << resources.sounds[i].size() << '\n';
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
        std::cerr << "Usage: artillery_replay verify FILE | demo SEED FILE | audio INPUT OUTPUT.wav [ROOT MANIFEST] | resources ROOT MANIFEST\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
