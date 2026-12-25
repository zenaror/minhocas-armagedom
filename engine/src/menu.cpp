// SPDX-License-Identifier: MPL-2.0
#include "menu.hpp"

#include <algorithm>
#include <utility>

namespace artillery {
namespace {
Config practice(std::uint32_t seed) {
    Config config;
    config.seed = seed;
    config.mode = MatchMode::practice;
    config.ai_opponents = false;
    config.units_per_team = 2;
    return config;
}

struct ChallengeSpec {
    const char* name;
    const char* detail;
    std::uint32_t seed;
    Arena arena;
    int turns;
    int units;
    int lock;  // Weapon index + 1, 0 = free choice
    int objective = 0;
};
constexpr ChallengeSpec challenge_specs[] = {
    {"Ridge shot", "One target / four turns / ridges", 41, Arena::ridges, 4, 1, 0},
    {"Basin clearing", "Two targets / six turns / basin", 73, Arena::basin, 6, 2, 0},
    {"Island hopping", "Two targets / five turns / islands", 101, Arena::islands, 5, 2, 0},
    {"Cavern sweep", "Three targets / eight turns / caverns", 137, Arena::caverns, 8, 3, 0},
    {"Long hills", "Four targets / ten turns / hills", 211, Arena::rolling, 10, 4, 0},
    {"Last chance", "One target / two turns / islands", 307, Arena::islands, 2, 1, 0},
};
constexpr ChallengeSpec locked_specs[] = {
    {"Bazooka only", "3 targets / 7 turns / hills / 1 weapon", 401, Arena::rolling, 7, 3,
     static_cast<int>(Weapon::charge) + 1},
    {"Mortar rain", "2 targets / 6 turns / basin / 1 weapon", 433, Arena::basin, 6, 2,
     static_cast<int>(Weapon::mortar) + 1},
};
constexpr ChallengeSpec clean_specs[] = {
    {"Clean run", "2 targets / 6 turns / hills / no damage", 521, Arena::rolling, 6, 2, 0, 1},
    {"Careful caverns", "2 targets / 7 turns / caverns / no damage", 557, Arena::caverns, 7, 2, 0, 1},
};
constexpr ChallengeSpec escort_specs[] = {
    {"Escort duty", "Two targets / eight turns / islands / guard unit 1", 611, Arena::islands, 8, 3, 0, 2},
    {"Lone guard", "Three targets / nine turns / caverns / guard unit 1", 647, Arena::caverns, 9, 3, 0, 2},
};
constexpr std::size_t escort_count = sizeof(escort_specs) / sizeof(escort_specs[0]);
constexpr std::size_t clean_count = sizeof(clean_specs) / sizeof(clean_specs[0]);
constexpr std::size_t locked_count = sizeof(locked_specs) / sizeof(locked_specs[0]);
constexpr std::size_t plain_count = sizeof(challenge_specs) / sizeof(challenge_specs[0]);
constexpr std::size_t challenge_count = plain_count + locked_count + clean_count + escort_count;

const ChallengeSpec& challenge_entry(std::size_t index) {
    return index < plain_count ? challenge_specs[index]
        : index < plain_count + locked_count ? locked_specs[index - plain_count]
        : index < plain_count + locked_count + clean_count ? clean_specs[index - plain_count - locked_count]
        : escort_specs[index - plain_count - locked_count - clean_count];
}

Config challenge(std::size_t index) {
    const auto& spec = index < plain_count ? challenge_specs[index]
        : index < plain_count + locked_count ? locked_specs[index - plain_count]
        : index < plain_count + locked_count + clean_count ? clean_specs[index - plain_count - locked_count]
        : escort_specs[index - plain_count - locked_count - clean_count];
    Config config = practice(spec.seed);
    config.mode = MatchMode::challenge;
    config.arena = spec.arena;
    config.turn_limit = spec.turns;
    config.units_per_team = spec.units;
    config.weapon_lock = spec.lock;
    config.objective = spec.objective;
    return config;
}

// Campaign order mixes scenario types by rising difficulty (indices into the challenge list above).
constexpr std::size_t campaign_order[] = {0, 1, 2, 6, 3, 8, 7, 4, 10, 9, 5, 11};
constexpr std::size_t campaign_count = sizeof(campaign_order) / sizeof(campaign_order[0]);
static_assert(campaign_count == challenge_count, "campaign covers every challenge once");

int cycle(int value, int min, int max, int direction) {
    if (direction > 0) return value == max ? min : value + 1;
    return value == min ? max : value - 1;
}
}

Menu::Menu(std::uint32_t seed) : seed_(seed) {
    custom_.seed = next_seed();
    rebuild();
}

std::uint32_t Menu::next_seed() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return seed_;
}

void Menu::set_game_maps(bool available) {
    game_maps_ = available;
    custom_.arena = available ? Arena::custom : Arena::rolling;
    rebuild();
}

void Menu::set_schemes(std::vector<NamedScheme> schemes, std::size_t chosen) {
    schemes_ = std::move(schemes);
    scheme_ = chosen < schemes_.size() ? chosen : 0;
    custom_.scheme = chosen_scheme();
    rebuild();
}

void Menu::show(MenuPage page) {
    page_ = page;
    focused_ = 0;
    rebuild();
}

void Menu::home() { show(MenuPage::home); }

void Menu::set_options(int music_volume, bool effects) {
    music_volume_ = std::clamp(music_volume, 0, 100) / 5 * 5;
    effects_ = effects;
    const auto keep = focused_;
    rebuild();
    focused_ = std::min(keep, entries_.size() - 1);
}

std::size_t Menu::campaign_size() { return campaign_count; }

void Menu::set_campaign_progress(std::size_t cleared) {
    campaign_cleared_ = std::min(cleared, campaign_count);
    if (page_ == MenuPage::home || page_ == MenuPage::campaign) {
        const auto keep = focused_;
        rebuild();
        focused_ = std::min(keep, entries_.size() - 1);
    }
}

void Menu::set_missions(std::vector<MenuEntry> missions, std::size_t cleared) {
    missions_ = std::move(missions);
    missions_cleared_ = std::min(cleared, missions_.size());
    if (page_ == MenuPage::home || page_ == MenuPage::missions) {
        const auto keep = focused_;
        rebuild();
        focused_ = std::min(keep, entries_.size() - 1);
    }
}

void Menu::leave_briefing() {
    const bool mission = mission_ < missions_.size();
    show(mission ? MenuPage::missions : MenuPage::trainings);
    focused_ = mission ? mission_ : mission_ - missions_.size();
}

void Menu::set_trainings(std::vector<MenuEntry> trainings) {
    trainings_ = std::move(trainings);
    if (page_ == MenuPage::home || page_ == MenuPage::trainings) {
        const auto keep = focused_;
        rebuild();
        focused_ = std::min(keep, entries_.size() - 1);
    }
}

void Menu::set_missions_cleared(std::size_t cleared) { set_missions(std::move(missions_), cleared); }

void Menu::set_replays(std::vector<MenuEntry> items) {
    replays_ = std::move(items);
    if (page_ == MenuPage::home || page_ == MenuPage::replays) {
        const auto keep = focused_;
        rebuild();
        focused_ = std::min(keep, entries_.size() - 1);
    }
}

void Menu::rebuild() {
    switch (page_) {
    case MenuPage::home:
        entries_ = {{"Quick skirmish", "Two teams / randomized arena"},
                    {"Custom match", "Configure teams, units and terrain"},
                    {"Practice range", "Stationary targets / no turn timer"},
                    {"Challenges", "Limited turns / scenario objectives"},
                    {"Replays", replays_.empty() ? "None recorded yet" : std::to_string(replays_.size()) + " recorded"},
                    {"Free-for-all", "Four teams / CPU opponents / random arena"},
                    {"Options", "Music volume / sound effects"},
                    {"Own campaign", std::to_string(campaign_cleared_) + " of " + std::to_string(campaign_count) + " missions cleared"},
                    {"Exit", "Close the laboratory"}};
        if (!trainings_.empty())  // what the installation brings goes near the top
            entries_.insert(entries_.begin() + 2, {"Training", "The game's own exercises against the clock"});
        if (!missions_.empty())
            entries_.insert(entries_.begin() + 2, {"Missions", std::to_string(missions_cleared_) + " of " +
                                                                   std::to_string(missions_.size()) + " from the game cleared"});
        break;
    case MenuPage::trainings:
        entries_ = trainings_;
        entries_.push_back({"Back", "Return to game selection"});
        break;
    case MenuPage::missions:
        entries_.clear();
        for (std::size_t i = 0; i < missions_.size(); ++i) {
            const char* status = i < missions_cleared_ ? "Cleared" : (i == missions_cleared_ ? "Next" : "Locked");
            entries_.push_back({std::to_string(i + 1) + ". " + missions_[i].label, std::string(status) + " / " + missions_[i].detail});
        }
        entries_.push_back({"Back", "Return to game selection"});
        break;
    case MenuPage::briefing:
        if (mission_ < missions_.size())
            entries_ = {{"Start mission", missions_[mission_].label}, {"Back", "Return to the missions"}};
        else
            entries_ = {{"Start training", trainings_[mission_ - missions_.size()].label}, {"Back", "Return to the trainings"}};
        break;
    case MenuPage::custom:
        entries_ = {{"Teams", std::to_string(custom_.teams), true},
                    {"Units per team", std::to_string(custom_.units_per_team), true},
                    {"Opponents", custom_.ai_opponents ? "CPU" : "Local players", true},
                    {"Arena", custom_.arena == Arena::custom ? "Game map" : custom_.arena == Arena::cavern ? "Game cavern" : arena_name(custom_.arena), true},
                    {"Terrain seed", std::to_string(custom_.seed), true}};
        if (!schemes_.empty()) entries_.push_back({"Scheme", schemes_[scheme_].name, true});
        entries_.push_back({"Start match", "Deploy"});
        entries_.push_back({"Back", "Return to game selection"});
        break;
    case MenuPage::options:
        entries_ = {{"Music volume", std::to_string(music_volume_) + "%", true},
                    {"Sound effects", effects_ ? "On" : "Off", true},
                    {"Back", "Return to game selection"}};
        break;
    case MenuPage::replays:
        entries_ = replays_;
        entries_.push_back({"Back", "Return to game selection"});
        break;
    case MenuPage::campaign:
        entries_.clear();
        for (std::size_t i = 0; i < campaign_count; ++i) {
            const auto& entry = challenge_entry(campaign_order[i]);
            const std::string status = i < campaign_cleared_ ? "Cleared" : (i == campaign_cleared_ ? "Next" : "Locked");
            entries_.push_back({std::to_string(i + 1) + ". " + entry.name, status + " / " + entry.detail});
        }
        entries_.push_back({"Back", "Return to game selection"});
        break;
    case MenuPage::challenges:
        entries_.clear();
        for (const auto& spec : challenge_specs) entries_.push_back({spec.name, spec.detail});
        for (const auto& spec : locked_specs) entries_.push_back({spec.name, spec.detail});
        for (const auto& spec : clean_specs) entries_.push_back({spec.name, spec.detail});
        for (const auto& spec : escort_specs) entries_.push_back({spec.name, spec.detail});
        entries_.push_back({"Back", "Return to game selection"});
        break;
    }
}

void Menu::focus(std::size_t index) {
    if (index < entries_.size()) focused_ = index;
}

void Menu::adjust(int direction) {
    if (page_ == MenuPage::options && direction) {
        if (focused_ == 0) music_volume_ = cycle(music_volume_ / 5, 0, 20, direction) * 5;
        else if (focused_ == 1) effects_ = !effects_;
        rebuild();
        return;
    }
    if (page_ != MenuPage::custom || !entries_[focused_].adjustable || !direction) return;
    switch (focused_) {
    case 0: custom_.teams = cycle(custom_.teams, 2, 6, direction); break;
    case 1: custom_.units_per_team = cycle(custom_.units_per_team, 1, 4, direction); break;
    case 2: custom_.ai_opponents = !custom_.ai_opponents; break;
    case 3: custom_.arena = static_cast<Arena>(cycle(static_cast<int>(custom_.arena), 0, game_maps_ ? static_cast<int>(Arena::cavern) : 4, direction)); break;
    case 4: custom_.seed = next_seed(); break;
    case 5:
        scheme_ = static_cast<std::size_t>(cycle(static_cast<int>(scheme_), 0, static_cast<int>(schemes_.size()) - 1, direction));
        custom_.scheme = chosen_scheme();
        break;
    default: break;
    }
    rebuild();
}

MenuResult Menu::confirm() {
    if (page_ == MenuPage::home) {
        const std::string label = entries_[focused_].label;
        if (label == "Quick skirmish") {
            Config config;
            config.scheme = chosen_scheme();
            config.seed = next_seed();
            config.arena = random_arena(config.seed);
            return {config, false, std::nullopt};
        }
        if (label == "Practice range") {
            Config config = practice(next_seed());
            config.arena = random_arena(config.seed);  // training varies the terrain too
            return {config, false, std::nullopt};
        }
        if (label == "Free-for-all") {
            Config config;
            config.scheme = chosen_scheme();
            config.seed = next_seed();
            config.teams = 4;
            config.units_per_team = 2;
            config.arena = random_arena(config.seed);
            return {config, false, std::nullopt};
        }
        if (label == "Exit") return {{}, true, std::nullopt};
        if (label == "Custom match") show(MenuPage::custom);
        else if (label == "Challenges") show(MenuPage::challenges);
        else if (label == "Replays") { if (!replays_.empty()) show(MenuPage::replays); }
        else if (label == "Options") show(MenuPage::options);
        else if (label == "Own campaign") show(MenuPage::campaign);
        else if (label == "Training") show(MenuPage::trainings);
        else if (label == "Missions") {
            show(MenuPage::missions);
            focused_ = std::min(missions_cleared_, missions_.size() - 1);
        }
    } else if (page_ == MenuPage::trainings) {
        if (focused_ >= trainings_.size()) { home(); return {}; }
        mission_ = missions_.size() + focused_;
        show(MenuPage::briefing);
    } else if (page_ == MenuPage::missions) {
        if (focused_ >= missions_.size()) { home(); return {}; }
        if (focused_ > missions_cleared_) return {};  // locked
        mission_ = focused_;
        show(MenuPage::briefing);
    } else if (page_ == MenuPage::briefing) {
        if (focused_ == 0) {
            MenuResult result;
            result.mission = mission_;
            return result;
        }
        leave_briefing();
    } else if (page_ == MenuPage::custom) {
        const std::size_t start = entries_.size() - 2;
        if (focused_ < start) adjust(1);
        else if (focused_ == start) return {custom_, false, std::nullopt};
        else home();
    } else if (page_ == MenuPage::options) {
        if (focused_ < 2) adjust(1);
        else home();
    } else if (page_ == MenuPage::campaign) {
        if (focused_ < campaign_count) {
            if (focused_ > campaign_cleared_) return {};  // locked
            MenuResult result;
            result.start = challenge(campaign_order[focused_]);
            result.campaign_mission = focused_;
            return result;
        }
        home();
    } else if (page_ == MenuPage::replays) {
        if (focused_ < replays_.size()) {
            MenuResult result;
            result.play_replay = focused_;
            return result;
        }
        home();
    } else {
        if (focused_ < challenge_count) return {challenge(focused_), false, std::nullopt};
        home();
    }
    return {};
}

MenuResult Menu::press(MenuKey key) {
    switch (key) {
    case MenuKey::up:
        focused_ = focused_ == 0 ? entries_.size() - 1 : focused_ - 1;
        break;
    case MenuKey::down:
        focused_ = (focused_ + 1) % entries_.size();
        break;
    case MenuKey::left: adjust(-1); break;
    case MenuKey::right: adjust(1); break;
    case MenuKey::confirm: return confirm();
    case MenuKey::back:
        if (page_ == MenuPage::home) return {{}, true, std::nullopt};
        if (page_ == MenuPage::briefing) {
            leave_briefing();
        } else {
            home();
        }
        break;
    }
    return {};
}

MenuResult Menu::activate(std::size_t index, int adjustment) {
    if (index >= entries_.size()) return {};
    focus(index);
    if (adjustment && entries_[index].adjustable) {
        adjust(adjustment);
        return {};
    }
    return confirm();
}

}
