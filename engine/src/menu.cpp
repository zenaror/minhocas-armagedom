// SPDX-License-Identifier: MPL-2.0
#include "menu.hpp"

#include <algorithm>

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

Config challenge(std::size_t index) {
    Config config = practice(index == 0 ? 41u : 73u);
    config.mode = MatchMode::challenge;
    config.arena = index == 0 ? Arena::ridges : Arena::basin;
    config.turn_limit = index == 0 ? 4 : 6;
    config.units_per_team = index == 0 ? 1 : 2;
    return config;
}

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

void Menu::show(MenuPage page) {
    page_ = page;
    focused_ = 0;
    rebuild();
}

void Menu::home() { show(MenuPage::home); }

void Menu::rebuild() {
    switch (page_) {
    case MenuPage::home:
        entries_ = {{"Quick skirmish", "Two teams / randomized arena"},
                    {"Custom match", "Configure teams, units and terrain"},
                    {"Practice range", "Stationary targets / no turn timer"},
                    {"Challenges", "Limited turns / scenario objectives"},
                    {"Exit", "Close the laboratory"}};
        break;
    case MenuPage::custom:
        entries_ = {{"Teams", std::to_string(custom_.teams), true},
                    {"Units per team", std::to_string(custom_.units_per_team), true},
                    {"Opponents", custom_.ai_opponents ? "CPU" : "Local players", true},
                    {"Arena", arena_name(custom_.arena), true},
                    {"Terrain seed", std::to_string(custom_.seed), true},
                    {"Start match", "Deploy"},
                    {"Back", "Return to game selection"}};
        break;
    case MenuPage::challenges:
        entries_ = {{"Ridge shot", "One target / four turns / ridges"},
                    {"Basin clearing", "Two targets / six turns / basin"},
                    {"Back", "Return to game selection"}};
        break;
    }
}

void Menu::focus(std::size_t index) {
    if (index < entries_.size()) focused_ = index;
}

void Menu::adjust(int direction) {
    if (page_ != MenuPage::custom || !entries_[focused_].adjustable || !direction) return;
    switch (focused_) {
    case 0: custom_.teams = cycle(custom_.teams, 2, 6, direction); break;
    case 1: custom_.units_per_team = cycle(custom_.units_per_team, 1, 4, direction); break;
    case 2: custom_.ai_opponents = !custom_.ai_opponents; break;
    case 3: custom_.arena = static_cast<Arena>(cycle(static_cast<int>(custom_.arena), 0, 2, direction)); break;
    case 4: custom_.seed = next_seed(); break;
    default: break;
    }
    rebuild();
}

MenuResult Menu::confirm() {
    if (page_ == MenuPage::home) {
        switch (focused_) {
        case 0: {
            Config config;
            config.seed = next_seed();
            config.arena = static_cast<Arena>(config.seed % 3);
            return {config, false};
        }
        case 1: show(MenuPage::custom); break;
        case 2: return {practice(next_seed()), false};
        case 3: show(MenuPage::challenges); break;
        case 4: return {{}, true};
        }
    } else if (page_ == MenuPage::custom) {
        if (focused_ < 5) adjust(1);
        else if (focused_ == 5) return {custom_, false};
        else home();
    } else {
        if (focused_ < 2) return {challenge(focused_), false};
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
        if (page_ == MenuPage::home) return {{}, true};
        home();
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
