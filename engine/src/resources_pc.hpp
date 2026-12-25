// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "missions.hpp"
#include "resources.hpp"
#include <map>
#include <string>
#include <vector>

namespace artillery {
ResourcePack load_pc_resources(const std::string& root, const std::string& manifest_path);

struct MissionEntry {
    Mission mission;
    std::vector<std::uint8_t> cells;  // the world's solid cells
    bool cavern = false;
    std::string land_file;            // its picture, decoded when needed
    std::string name, briefing;
    std::string success;                              // what the game says when it is won
    bool training = false;
    std::string source;                               // the file's text, read again for the hints of a later attempt
    std::vector<std::string> team_names;               // by scenario team
    std::vector<std::vector<std::string>> unit_names;  // by scenario team and unit
};
// The installation's missions in campaign order, then its trainings; those that cannot be read are left out.
std::vector<MissionEntry> load_pc_missions(const std::string& root);
Image load_pc_picture(const std::string& file);
// The strings of the installation's English text file, by key; empty without one.
std::map<std::string, std::string> load_pc_strings(const std::string& data_root);
// The lines of a team's speech bank (DATA/User/Speech/<bank>, English when there is none), by name in capitals.
std::map<std::string, std::vector<std::int16_t>> load_pc_speech(const std::string& data_root, const std::string& bank);
}
