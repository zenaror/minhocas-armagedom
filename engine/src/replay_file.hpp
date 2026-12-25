// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "replay.hpp"
#include "resources.hpp"
#include <string>

namespace artillery {

// File handling belongs to the PC adapter. The core needs only streams.
Replay load_replay_file(const std::string& path);
// replace: overwrite the file (a resumed session keeps its own file); otherwise an existing file is kept.
void save_replay_file(const std::string& path, const Replay& replay, const Match& match, bool replace = false);
void export_replay_audio(const std::string& path, const Replay& replay, ResourcePack resources = {});

}
