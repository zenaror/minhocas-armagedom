// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"

#include <optional>
#include <string>
#include <vector>

namespace artillery {

enum class MenuPage { home, custom, challenges, replays };
enum class MenuKey { up, down, left, right, confirm, back };

struct MenuEntry {
    std::string label;
    std::string detail;
    bool adjustable = false;
};

struct MenuResult {
    std::optional<Config> start;
    bool quit = false;
    std::optional<std::size_t> play_replay = std::nullopt;  // index into the list given to set_replays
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

private:
    void show(MenuPage page);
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
};

}
