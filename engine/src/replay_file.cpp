// SPDX-License-Identifier: MPL-2.0
#include "replay_file.hpp"
#include "audio.hpp"
#include <array>
#include <algorithm>
#include <limits>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <utility>
#include <unistd.h>

namespace artillery {

Replay load_replay_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open replay: " + path);
    return Replay::read(input);
}

namespace {
template<typename Write>
void publish_file(const std::string& path, bool replace, Write write) {
    // Keep the old destination untouched. Publish only a fully written file.
    const std::string pattern = path + ".part.XXXXXX";
    std::vector<char> tmp(pattern.begin(), pattern.end());
    tmp.push_back('\0');
    const int fd = mkstemp(tmp.data());
    if (fd < 0) throw std::runtime_error("cannot create replay temporary file: " + std::string(std::strerror(errno)));
    close(fd);
    try {
        std::ofstream output(tmp.data(), std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("cannot open replay temporary file");
        write(output);
        output.close();
        if (!output) throw std::runtime_error("failed to close replay file");
        // A new file must not replace an existing one; a resumed session replaces its own file.
        const int published = replace ? rename(tmp.data(), path.c_str()) : link(tmp.data(), path.c_str());
        if (published != 0)
            throw std::runtime_error("cannot publish replay: " + std::string(std::strerror(errno)));
    } catch (...) {
        unlink(tmp.data());
        throw;
    }
    unlink(tmp.data());
}

void put_le(std::ostream& output, std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) output.put(static_cast<char>(value >> (8 * i)));
}
}

void save_replay_file(const std::string& path, const Replay& replay, const Match& match, bool replace) {
    publish_file(path, replace, [&](std::ostream& output) { replay.write(output, match); });
}

void export_replay_audio(const std::string& path, const Replay& replay, ResourcePack resources) {
    // Include the complete tail of either the procedural bank or longer
    // external samples, even if the last event occurs on the last tick.
    std::size_t tail_frames = audio_sample_rate / 2;
    for (const auto& samples : resources.sounds)
        tail_frames = std::max(tail_frames, samples.size());
    const auto tail_ticks = (tail_frames + audio_frames_per_tick - 1) / audio_frames_per_tick + 1;
    const auto data_size = (static_cast<std::uint64_t>(replay.ticks()) + tail_ticks) *
                           audio_frames_per_tick * 4;
    if (data_size > std::numeric_limits<std::uint32_t>::max() - 36)
        throw std::runtime_error("recording exceeds the WAV size limit");
    publish_file(path, false, [&](std::ostream& output) {
        output.write("RIFF", 4);
        put_le(output, static_cast<std::uint32_t>(data_size + 36), 4);
        output.write("WAVEfmt ", 8);
        put_le(output, 16, 4);
        put_le(output, 1, 2); // PCM
        put_le(output, 2, 2);
        put_le(output, audio_sample_rate, 4);
        put_le(output, audio_sample_rate * 4, 4);
        put_le(output, 4, 2);
        put_le(output, 16, 2);
        output.write("data", 4);
        put_le(output, static_cast<std::uint32_t>(data_size), 4);
        ReplayPlayer player(replay);
        AudioMixer mixer;
        for (std::size_t i = 0; i < resources.sounds.size(); ++i)
            if (!resources.sounds[i].empty())
                mixer.replace_effect(static_cast<EventKind>(i), std::move(resources.sounds[i]));
        std::array<std::int16_t, audio_frames_per_tick * 2> pcm{};
        auto render = [&] {
            mixer.render(pcm.data(), audio_frames_per_tick);
            for (auto sample : pcm) put_le(output, static_cast<std::uint16_t>(sample), 2);
            if (!output) throw std::runtime_error("failed to write audio data");
        };
        while (player.advance()) {
            mixer.consume(player.match().events());
            render();
        }
        for (std::size_t i = 0; i < tail_ticks; ++i) render();
    });
}

}
