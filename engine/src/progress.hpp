// SPDX-License-Identifier: MPL-2.0
// What each team has achieved in the installation's missions and trainings, and what that opens, the way the
// reference keeps and grants it.
#pragma once

#include <map>
#include <string>
#include <string_view>

namespace artillery {

enum class Medal { none, bronze, silver, gold };
const char* medal_name(Medal medal);

struct MissionRecord {
    int failures = 0;  // since the last win
    Medal medal = Medal::none;
};

struct TeamProgress {
    std::map<int, MissionRecord> missions;  // by mission number, 1 onward
    std::map<int, int> trainings;           // by training number: basic steps in tenths of a second (best time),
                                            // the timed events 11..15 in whole seconds survived (longest)
    // Losing counts; winning grades by how many failures came before: none gold, one to three silver, else bronze.
    void mission_result(int number, bool won);
    // Returns whether it is a new best.
    bool training_result(int number, int value);
    int failures(int number) const;
    Medal mission_medal(int number) const;
    // Basic Training is steps 1..9: a medal for having cleared 1-3, 1-6 and 1-9.
    Medal basic_medal() const;
    // A basic step opens when the one before it is cleared; the timed events are always open.
    bool training_open(int number) const;
    // Seconds survived in a timed event for each medal (the reference's tables).
    Medal training_medal(int number) const;
    // Missions 1..count can be played: they open one after the other, and the basic medal caps how far
    // (none: nothing, bronze: 12, silver: 23, gold: all).
    int missions_open(int campaign_size) const;
    int missions_won() const;
};

// The small text file kept beside a saved session. The recording holds the match; this holds what belongs to
// whoever was playing it, so that resuming never depends on what the menu shows now.
struct SessionNote {
    bool finished = false;
    std::string title;
    std::string team;    // the player's team that started the session; empty = not recorded (older files)
    int failures = 0;    // the mission's defeats when it started (they decide its hints and help)
    int campaign = -1;   // the own campaign's mission it was, -1 = none
    std::string write() const;
    static SessionNote read(std::string_view text);  // older two-line files and damaged ones are accepted
};

struct Progress {
    std::map<std::string, TeamProgress> teams;
    std::string write() const;
    static Progress read(std::string_view text);  // unknown or damaged lines are skipped
};

}
