// SPDX-License-Identifier: MPL-2.0
#include "resources_pc.hpp"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <map>
#include <system_error>
#include <fstream>
#include <stdexcept>

namespace artillery {

namespace {
// The schemes the game installs are named "{{02}} Intermediate.wsc"; the number is their order on its list. Player
// schemes have no number and follow. Unreadable files are left out.
std::vector<NamedScheme> load_schemes(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::map<std::pair<std::string, std::string>, Scheme> found;
    std::error_code ignored;
    for (fs::directory_iterator it(root / "User" / "Schemes", ignored), end; !ignored && it != end; it.increment(ignored)) {
        std::string extension = it->path().extension().string();
        for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (extension != ".wsc" || !it->is_regular_file(ignored) || it->file_size(ignored) > 4096) continue;
        std::ifstream file(it->path(), std::ios::binary);
        const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const auto scheme = parse_scheme(data);
        if (!scheme) continue;
        std::string name = it->path().stem().string(), order = "~";
        const auto close = name.rfind("} ");
        if (!name.empty() && name.front() == '{' && close != std::string::npos) {
            order.clear();
            for (const char c : name.substr(0, close))
                if (c >= '0' && c <= '9') order += c;
            name = name.substr(close + 2);
        }
        found.emplace(std::make_pair(order, name), *scheme);
    }
    std::vector<NamedScheme> schemes;
    for (const auto& [key, scheme] : found)
        if (schemes.empty() || schemes.back().name != key.second) schemes.push_back({key.second, scheme});
    return schemes;
}

std::string lower_case(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// The game's files are named without regard to case; finds `name` in `directory` that way.
std::filesystem::path find_file(const std::filesystem::path& directory, const std::string& name) {
    namespace fs = std::filesystem;
    std::error_code ignored;
    const std::string wanted = lower_case(name);
    for (fs::directory_iterator it(directory, ignored), end; !ignored && it != end; it.increment(ignored))
        if (lower_case(it->path().filename().string()) == wanted) return it->path();
    return {};
}

std::string read_text(const std::filesystem::path& file, std::uintmax_t limit) {
    std::error_code ignored;
    if (file.empty() || !std::filesystem::is_regular_file(file, ignored) || std::filesystem::file_size(file, ignored) > limit)
        return {};
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
}

std::map<std::string, std::vector<std::int16_t>> load_pc_speech(const std::string& data_root, const std::string& bank) {
    namespace fs = std::filesystem;
    const fs::path banks = find_file(find_file(fs::path(data_root), "User"), "Speech");
    fs::path directory = bank.empty() ? fs::path() : find_file(banks, bank);
    if (directory.empty()) directory = find_file(banks, "English");
    std::map<std::string, std::vector<std::int16_t>> lines;
    std::error_code ignored;
    for (fs::directory_iterator it(directory, ignored), end; !ignored && it != end; it.increment(ignored)) {
        if (lower_case(it->path().extension().string()) != ".wav" || !it->is_regular_file(ignored) ||
            it->file_size(ignored) > (2u << 20)) continue;
        std::string name = it->path().stem().string();
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        std::ifstream in(it->path(), std::ios::binary);
        try {
            lines[name] = decode_wave_effect(in);
        } catch (const std::exception&) {  // an unreadable line stays silent
        }
    }
    return lines;
}

Image load_pc_picture(const std::string& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + file);
    return decode_picture(in);
}

std::map<std::string, std::string> load_pc_strings(const std::string& data_root) {
    namespace fs = std::filesystem;
    std::error_code ignored;
    fs::path languages = find_file(find_file(fs::path(data_root), "User"), "Languages"), newest;
    for (fs::directory_iterator it(languages, ignored), end; !ignored && it != end; it.increment(ignored))
        if (it->is_directory(ignored) && (newest.empty() || it->path().filename() > newest.filename())) newest = it->path();
    return parse_strings(read_text(find_file(newest, "English.txt"), 4u << 20));
}

std::vector<MissionEntry> load_pc_missions(const std::string& root) {
    namespace fs = std::filesystem;
    const fs::path data(root);
    std::error_code ignored;
    const auto strings = load_pc_strings(root);
    const auto text = [&](const std::string& key, std::string missing) {
        const auto found = strings.find(key);
        return found == strings.end() ? missing : found->second;
    };

    std::vector<MissionEntry> missions;
    const fs::path directory = find_file(data, "Mission");
    // Files 0..32 are the campaign; the trainings are numbered 1..16, the first nine being the basic skills and
    // 11..15 the five timed events.
    struct Source { bool training; int file; };
    std::vector<Source> sources;
    for (int file = 0; file <= 32; ++file) sources.push_back({false, file});
    for (const int file : {1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15}) sources.push_back({true, file});
    for (const auto& [training, file] : sources) {
        const std::string stem = (training ? "training" : "mission") + std::to_string(file);
        const std::string wam = read_text(find_file(directory, stem + ".wam"), 1u << 20);
        if (wam.empty()) continue;
        try {
            MissionEntry entry;
            entry.training = training;
            entry.mission = parse_mission(wam);
            entry.mission.number = training ? file : file + 1;
            const std::string land = training ? "Mission/" + stem + ".img" : mission_land_path(entry.mission.title);
            const auto slash = land.find('/');
            entry.land_file = find_file(find_file(data, land.substr(0, slash)), land.substr(slash + 1)).string();
            entry.cells = mission_cells(load_pc_picture(entry.land_file), entry.cavern);
            if (!training) {
                entry.name = text("MISSION_NAME_" + std::to_string(entry.mission.title), "Mission " + std::to_string(file + 1));
                entry.briefing = text("MISSION_DETAIL_" + std::to_string(entry.mission.title), "");
                entry.success = text("MISSIONSUCCESS_MESSAGE_" + std::to_string(entry.mission.title), "");
                for (const auto& [turn, index] : entry.mission.story)
                    if (const std::string line = text("EVENTTEXT_" + std::to_string(index), ""); !line.empty())
                        entry.story.emplace_back(turn, line);
            } else if (file <= 9) {
                entry.name = text("TRAINING_TEXT" + std::to_string(file), "Training " + std::to_string(file));
                entry.briefing = "Destroy every target before the time runs out.";
            } else {
                const std::string n = std::to_string(file - 10);
                entry.name = text("TRAINING_COMBO_ENTRIES_" + n + (file == 15 ? "_CD" : ""), "Training " + std::to_string(file));
                entry.briefing = text("TRAINING_TRAIN_DETAILS_" + n, "");
            }
            for (const auto& team : entry.mission.scenario->teams) {
                entry.team_names.push_back(team.cpu ? text("TEAMNAME" + std::to_string(team.name), "CPU") : std::string());
                auto& names = entry.unit_names.emplace_back();
                for (const auto& unit : team.units)
                    names.push_back(team.cpu ? text("WORMNAME_" + std::to_string(unit.name), "") : std::string());
            }
            missions.push_back(std::move(entry));
        } catch (const std::exception&) {
        }
    }
    return missions;
}

ResourcePack load_pc_resources(const std::string& root, const std::string& manifest_path) {
    namespace fs = std::filesystem;
    const auto directory = fs::canonical(root);
    if (!fs::is_directory(directory)) throw std::runtime_error("resource root is not a directory");
    std::ifstream manifest_file(manifest_path);
    if (!manifest_file) throw std::runtime_error("cannot open resource manifest");
    const auto manifest = read_resource_manifest(manifest_file);
    ResourcePack pack = load_resources(manifest, [&directory](const std::string& relative) {
        const auto candidate = fs::canonical(directory / fs::path(relative));
        if (std::mismatch(directory.begin(), directory.end(), candidate.begin(), candidate.end()).first != directory.end() ||
            !fs::is_regular_file(candidate))
            throw std::runtime_error("resource resolves outside the root or is not a regular file");
        return std::make_unique<std::ifstream>(candidate, std::ios::binary);
    });
    pack.schemes = load_schemes(directory);
    std::ifstream team_file(directory / "User" / "Teams" / "WG.WGT", std::ios::binary);
    if (team_file) {
        std::vector<std::uint8_t> data(65536);
        team_file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        data.resize(static_cast<std::size_t>(team_file.gcount()));
        pack.teams = parse_teams(data);
    }
    return pack;
}

}
