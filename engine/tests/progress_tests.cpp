// SPDX-License-Identifier: MPL-2.0
// Medals, what they open and the progress file, as the reference grants them.
#include "progress.hpp"

#include <iostream>
#include <stdexcept>

using namespace artillery;
void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

int main() {
    try {
        TeamProgress team;
        check(team.missions_open(33) == 0, "no mission without the basic medal");
        check(team.training_open(1) && !team.training_open(2) && team.training_open(11), "steps in order, events open");
        check(team.training_result(1, 300) && !team.training_result(1, 400) && team.training_result(1, 200), "best is the shortest");
        team.training_result(2, 100);
        check(team.basic_medal() == Medal::none, "two steps give nothing");
        team.training_result(3, 100);
        check(team.basic_medal() == Medal::bronze && team.missions_open(33) == 1, "bronze opens the first mission");
        for (int n = 1; n <= 12; ++n) team.mission_result(n, true);
        check(team.missions_open(33) == 12 && team.mission_medal(1) == Medal::gold, "bronze stops at mission 12");
        for (int n = 4; n <= 6; ++n) team.training_result(n, 100);
        check(team.basic_medal() == Medal::silver && team.missions_open(33) == 13, "silver goes on, one at a time");
        team.mission_result(13, false);
        check(team.failures(13) == 1 && team.mission_medal(13) == Medal::none, "a defeat is counted");
        team.mission_result(13, true);
        check(team.mission_medal(13) == Medal::silver && team.failures(13) == 0, "silver after defeats; the count restarts");
        for (int i = 0; i < 4; ++i) team.mission_result(14, false);
        team.mission_result(14, true);
        check(team.mission_medal(14) == Medal::bronze, "bronze after four");
        team.mission_result(14, true);
        check(team.mission_medal(14) == Medal::gold, "a clean repeat upgrades");
        team.mission_result(14, false);
        team.mission_result(14, true);
        check(team.mission_medal(14) == Medal::gold, "a medal never goes down");
        check(team.training_result(11, 95) && !team.training_result(11, 60) && team.training_result(11, 150), "survive longer");
        check(team.training_medal(11) == Medal::silver, "timed event marks");

        Progress progress;
        progress.teams["1-UP"] = team;
        progress.teams["A team with spaces"].mission_result(2, false);
        const Progress read = Progress::read(progress.write());
        check(read.write() == progress.write() && read.teams.size() == 2, "progress round trip");
        check(Progress::read("mission 1 0 3\nteam x\nmission 99999 0 1\nnonsense\ntraining 1 -4\n").teams.at("x").missions.empty(),
              "damaged lines are skipped");
        SessionNote note;
        note.finished = false;
        note.title = "Mission: Pumpkin Problems.";
        note.team = "A team with spaces";
        note.failures = 2;
        note.campaign = 4;
        const SessionNote again = SessionNote::read(note.write());
        check(!again.finished && again.title == note.title && again.team == note.team && again.failures == 2 &&
                  again.campaign == 4, "session note round trip");
        const SessionNote old = SessionNote::read("1\nTraining: Shotgun skills.\n");
        check(old.finished && old.title == "Training: Shotgun skills." && old.team.empty() && old.campaign < 0,
              "an older note names no team");
        check(SessionNote::read("").team.empty() && SessionNote::read("junk\nteam x\n").team.empty(), "damaged notes");
        std::cout << "medals, unlocking, the progress file and session notes verified\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
