// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "replay.hpp"
#include "resources.hpp"
#include <string>

namespace artillery {

// File handling belongs to the PC adapter. The core needs only streams.
Replay load_replay_file(const std::string& path);
void save_replay_file(const std::string& path, const Replay& replay, const Match& match);
void export_replay_audio(const std::string& path, const Replay& replay, ResourcePack resources = {});

}
