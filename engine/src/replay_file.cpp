// SPDX-License-Identifier: MPL-2.0
#include "replay_file.hpp"

#include <cerrno>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <unistd.h>

namespace artillery {

Replay load_replay_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open replay: " + path);
    return Replay::read(input);
}

void save_replay_file(const std::string& path, const Replay& replay, const Match& match) {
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
        replay.write(output, match);
        output.close();
        if (!output) throw std::runtime_error("failed to close replay file");
        if (link(tmp.data(), path.c_str()) != 0)
            throw std::runtime_error("cannot publish replay: " + std::string(std::strerror(errno)));
    } catch (...) {
        unlink(tmp.data());
        throw;
    }
    unlink(tmp.data());
}

}
