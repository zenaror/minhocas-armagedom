// SPDX-License-Identifier: MPL-2.0
#include "progress.hpp"

#include <algorithm>
#include <sstream>

namespace artillery {

const char* medal_name(Medal medal) {
    switch (medal) {
    case Medal::bronze: return "Bronze";
    case Medal::silver: return "Silver";
    case Medal::gold: return "Gold";
    default: return "None";
    }
}

void TeamProgress::mission_result(int number, bool won) {
    MissionRecord& record = missions[number];
    if (!won) {
        record.failures = std::min(record.failures + 1, 127);
        return;
    }
    const Medal earned = record.failures == 0 ? Medal::gold : record.failures <= 3 ? Medal::silver : Medal::bronze;
    record.medal = std::max(record.medal, earned);
    record.failures = 0;
}

bool TeamProgress::training_result(int number, int value) {
    const bool longer = number > 9;  // timed events: survive longer; basic steps: finish sooner
    const auto found = trainings.find(number);
    if (found != trainings.end() && (longer ? value <= found->second : value >= found->second)) return false;
    trainings[number] = value;
    return true;
}

int TeamProgress::failures(int number) const {
    const auto found = missions.find(number);
    return found == missions.end() ? 0 : found->second.failures;
}

Medal TeamProgress::mission_medal(int number) const {
    const auto found = missions.find(number);
    return found == missions.end() ? Medal::none : found->second.medal;
}

Medal TeamProgress::basic_medal() const {
    int cleared = 0;
    while (cleared < 9 && trainings.count(cleared + 1)) ++cleared;
    return cleared >= 9 ? Medal::gold : cleared >= 6 ? Medal::silver : cleared >= 3 ? Medal::bronze : Medal::none;
}

bool TeamProgress::training_open(int number) const {
    return number > 9 || number <= 1 || trainings.count(number) || trainings.count(number - 1);
}

Medal TeamProgress::training_medal(int number) const {
    constexpr int marks[5][3] = {{90, 150, 210}, {80, 120, 150}, {90, 180, 270}, {80, 150, 210}, {90, 120, 150}};
    if (number < 11 || number > 15) return Medal::none;
    const auto found = trainings.find(number);
    if (found == trainings.end()) return Medal::none;
    const int* mark = marks[number - 11];
    return found->second >= mark[2] ? Medal::gold : found->second >= mark[1] ? Medal::silver
         : found->second >= mark[0] ? Medal::bronze : Medal::none;
}

int TeamProgress::missions_open(int campaign_size) const {
    const int medal = static_cast<int>(basic_medal());
    if (!medal) return 0;
    int reached = 1;
    while (reached < campaign_size && mission_medal(reached) != Medal::none) ++reached;
    return std::min({reached, medal * 11 + 1, campaign_size});
}

int TeamProgress::missions_won() const {
    int won = 0;
    for (const auto& [number, record] : missions) won += record.medal != Medal::none;
    return won;
}

std::string SessionNote::write() const {
    std::ostringstream out;
    out << (finished ? 1 : 0) << '\n' << title << '\n';
    if (!team.empty()) out << "team " << team << '\n';
    if (failures) out << "failures " << failures << '\n';
    if (campaign >= 0) out << "campaign " << campaign << '\n';
    return out.str();
}

SessionNote SessionNote::read(std::string_view text) {
    SessionNote note;
    std::istringstream in{std::string(text)};
    std::string line;
    if (!std::getline(in, line) || (line != "0" && line != "1")) return note;
    note.finished = line == "1";
    std::getline(in, note.title);
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        int value = 0;
        if (kind == "team") {
            words.ignore();
            std::string name;
            std::getline(words, name);
            if (name.size() <= 64) note.team = name;
        } else if (kind == "failures" && words >> value) {
            note.failures = std::clamp(value, 0, 127);
        } else if (kind == "campaign" && words >> value && value >= 0 && value < 1000) {
            note.campaign = value;
        }
    }
    return note;
}

std::string Progress::write() const {
    std::ostringstream out;
    for (const auto& [name, team] : teams) {
        out << "team " << name << '\n';
        for (const auto& [number, record] : team.missions)
            out << "mission " << number << ' ' << record.failures << ' ' << static_cast<int>(record.medal) << '\n';
        for (const auto& [number, value] : team.trainings) out << "training " << number << ' ' << value << '\n';
    }
    return out.str();
}

Progress Progress::read(std::string_view text) {
    Progress progress;
    TeamProgress* team = nullptr;
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string kind;
        words >> kind;
        if (kind == "team") {
            words.ignore();
            std::string name;
            std::getline(words, name);
            team = name.empty() || name.size() > 64 || progress.teams.size() >= 256 ? nullptr : &progress.teams[name];
        } else if (kind == "mission" && team) {
            int number = 0, failures = 0, medal = 0;
            if (words >> number >> failures >> medal && number >= 1 && number <= 999 && medal >= 0 && medal <= 3)
                team->missions[number] = {std::clamp(failures, 0, 127), static_cast<Medal>(medal)};
        } else if (kind == "training" && team) {
            int number = 0, value = 0;
            if (words >> number >> value && number >= 1 && number <= 999 && value >= 0) team->trainings[number] = value;
        }
    }
    return progress;
}

}
