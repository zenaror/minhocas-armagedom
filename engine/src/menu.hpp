// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "scheme.hpp"
#include "world.hpp"

#include <optional>
#include <string>
#include <vector>

namespace artillery {

enum class MenuPage { home, custom, challenges, replays, options, campaign, missions, trainings, briefing };
enum class MenuKey { up, down, left, right, confirm, back };

struct MenuEntry {
    std::string label;
    std::string detail;
    bool adjustable = false;
    bool locked = false;  // shown, but cannot be chosen yet
    int medal = -1;       // 0 none, 1 bronze, 2 silver, 3 gold; -1 where medals do not apply
};

struct MenuResult {
    std::optional<Config> start;
    bool quit = false;
    std::optional<std::size_t> play_replay = std::nullopt;  // index into the list given to set_replays
    std::optional<std::size_t> campaign_mission = std::nullopt;  // set when `start` is a campaign mission
    std::optional<std::size_t> mission = std::nullopt;  // start this one of the list given to set_missions
};

// Platform-neutral focus, selection, settings and match construction. The PC
// adapter draws this model and forwards keys/mouse; Vita can map pad/touch to
// the same actions.
class Menu {
public:
    explicit Menu(std::uint32_t seed);
    MenuPage page() const { return page_; }
    std::size_t focused() const { return focused_; }
    const std::vector<MenuEntry>& entries() const { return entries_; }

    MenuResult press(MenuKey key);
    MenuResult activate(std::size_t index, int adjustment = 0);
    void focus(std::size_t index);
    void home();
    // Recorded matches the adapter found; shown on the Replays page.
    void set_replays(std::vector<MenuEntry> items);
    // With the player's game installed, matches are played on maps drawn the game's way (Arena::custom); the
    // adapter makes the map. Challenges keep their own designed arenas.
    void set_game_maps(bool available);
    // The schemes normal matches can be played with; `chosen` is the one selected at first. Without any, matches
    // keep the open rules. Practice and challenges always do.
    void set_schemes(std::vector<NamedScheme> schemes, std::size_t chosen);
    // The missions of the player's installation, in order, each with its state for the chosen team.
    void set_missions(std::vector<MenuEntry> missions);
    std::size_t chosen_mission() const { return mission_; }  // while its briefing is shown
    // The installation's trainings. A chosen one is reported as mission number missions + its place.
    void set_trainings(std::vector<MenuEntry> trainings);
    // The teams the player can play as; progress in missions and trainings is kept for each.
    void set_teams(std::vector<std::string> names, std::size_t chosen);
    std::size_t team() const { return team_; }
    // Player options edited on the Options page; the adapter applies them.
    int music_volume() const { return music_volume_; }   // 0..100
    bool effects_enabled() const { return effects_; }
    void set_options(int music_volume, bool effects);
    // The custom match as configured on its page so far.
    const Config& custom() const { return custom_; }
    // Campaign: missions are played in order; clearing one unlocks the next. The adapter stores the count.
    static std::size_t campaign_size();
    void set_campaign_progress(std::size_t cleared);
    std::size_t campaign_progress() const { return campaign_cleared_; }

private:
    void show(MenuPage page);
    void leave_briefing();
    void rebuild();
    void adjust(int direction);
    MenuResult confirm();
    std::uint32_t next_seed();

    MenuPage page_ = MenuPage::home;
    std::size_t focused_ = 0;
    std::vector<MenuEntry> entries_;
    std::uint32_t seed_;
    Config custom_;
    std::vector<MenuEntry> replays_;
    int music_volume_ = 35;
    bool effects_ = true;
    std::size_t campaign_cleared_ = 0;
    std::vector<MenuEntry> missions_, trainings_;
    std::size_t mission_ = 0, team_ = 0;
    std::vector<std::string> teams_;
    std::size_t missions_won() const;
    void refresh();
    bool game_maps_ = false;
    std::vector<NamedScheme> schemes_;
    std::size_t scheme_ = 0;
    Scheme chosen_scheme() const { return schemes_.empty() ? Scheme{} : schemes_[scheme_].scheme; }
    Arena random_arena(std::uint32_t seed) const { return game_maps_ ? Arena::custom : static_cast<Arena>(seed % 5); }
};

}
