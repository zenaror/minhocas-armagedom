// SPDX-License-Identifier: MPL-2.0
#include "replay_file.hpp"

#include <random>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

// Builds a tape of `ticks` idle ticks, so each file has a distinct length.
Replay idle_tape(Config config, int ticks, Match& match) {
    Replay tape(config);
    for (int tick = 0; tick < ticks; ++tick) tape.advance(match, {});
    return tape;
}
}

int main() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("artillery_replay_file_" + std::to_string(std::random_device{}()));
    fs::create_directories(dir);
    const std::string path = (dir / "session.artr").string();

    Config config;
    Match first(config);
    Replay short_tape = idle_tape(config, 30, first);
    save_replay_file(path, short_tape, first);
    check(load_replay_file(path).ticks() == 30, "first save not written");

    // A new file must not replace an existing one.
    Match second(config);
    Replay longer_tape = idle_tape(config, 90, second);
    bool refused = false;
    try { save_replay_file(path, longer_tape, second); }
    catch (const std::exception&) { refused = true; }
    check(refused, "existing file replaced without permission");
    check(load_replay_file(path).ticks() == 30, "refused save changed the file");

    // A resumed session replaces its own file.
    save_replay_file(path, longer_tape, second, true);
    check(load_replay_file(path).ticks() == 90, "resumed session did not replace its file");

    std::error_code ignored;
    fs::remove_all(dir, ignored);
    std::cout << "replay file tests passed\n";
    return 0;
}
