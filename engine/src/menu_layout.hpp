// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "menu.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace artillery {

// Where each entry of a menu page is on a 960x540 screen. The adapter draws from it and hit-tests against it, so
// what is seen and what can be clicked are the same rectangles.
struct MenuRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
};

enum class MenuBoxKind { tile, button, row, adjust };

struct MenuBox {
    std::size_t index = 0;  // entry of Menu::entries()
    MenuBoxKind kind = MenuBoxKind::row;
    MenuRect rect;
    MenuRect less, more;    // the two arrows of an adjustable row
};

struct MenuLayout {
    std::vector<MenuBox> boxes;
    // The scrolling part of a long page: entries [first, first + shown) out of total.
    std::size_t first = 0, shown = 0, total = 0;
    MenuRect list;          // the area of the scrolling rows, empty on other pages
    MenuRect scrollbar;     // only when there is more than fits
    MenuRect panel;         // room for pictures and details of the focused entry
    bool grid = false;      // arrows move by position instead of by order
    const MenuBox* box_of(std::size_t index) const;
};

// `scroll` is the first entry shown last time; the result keeps it unless the focused entry would be off screen.
MenuLayout menu_layout(const Menu& menu, std::size_t scroll);

struct MenuHit {
    bool found = false;
    std::size_t index = 0;
    int adjustment = 0;  // -1 or +1 on an arrow of an adjustable row
};
MenuHit menu_hit(const MenuLayout& layout, int x, int y);

// The entry reached from `focused` with an arrow key on a grid page (the focused one if there is none that way).
std::size_t menu_step(const MenuLayout& layout, std::size_t focused, MenuKey key);

}
