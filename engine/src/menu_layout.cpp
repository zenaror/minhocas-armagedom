// SPDX-License-Identifier: MPL-2.0
#include "menu_layout.hpp"

#include <algorithm>
#include <cstdlib>

namespace artillery {
namespace {

constexpr int screen_w = 960;
constexpr int row_h = 34, row_step = 36;
constexpr std::size_t list_rows = 10;

bool is_tile(const std::string& label) {
    return label == "Quick skirmish" || label == "Custom match" || label == "Missions" || label == "Training";
}

// Rows of a list page, scrolled, with the last entry ("Back") as a button that never scrolls away.
void list_page(MenuLayout& out, const Menu& menu, std::size_t scroll, int x, int width, int top) {
    // The trailing entries that never scroll away: "Back" and, before it, the team chooser where there is one.
    const auto& entries = menu.entries();
    const bool chooser = entries.size() >= 2 && entries[entries.size() - 2].adjustable;
    const std::size_t total = entries.size() - (chooser ? 2 : 1);
    const std::size_t shown = std::min(total, list_rows);
    std::size_t first = std::min(scroll, total - shown);
    const std::size_t focus = menu.focused();
    if (focus < total) {
        if (focus < first) first = focus;
        else if (focus >= first + shown) first = focus + 1 - shown;
    }
    out.first = first;
    out.shown = shown;
    out.total = total;
    out.list = {x, top, width, static_cast<int>(shown) * row_step};
    for (std::size_t i = 0; i < shown; ++i)
        out.boxes.push_back({first + i, MenuBoxKind::row, {x, top + static_cast<int>(i) * row_step, width, row_h}, {}, {}});
    if (total > shown) out.scrollbar = {x + width + 6, top, 10, static_cast<int>(list_rows) * row_step - 2};
    if (chooser) {
        MenuBox box{total, MenuBoxKind::adjust, {x + 212, 474, width - 212, 38}, {}, {}};
        box.less = {x + 212 + 84, 474, 36, 38};
        box.more = {x + width - 36, 474, 36, 38};
        out.boxes.push_back(box);
    }
    out.boxes.push_back({entries.size() - 1, MenuBoxKind::button, {x, 474, 200, 38}, {}, {}});
}

}

const MenuBox* MenuLayout::box_of(std::size_t index) const {
    for (const auto& box : boxes)
        if (box.index == index) return &box;
    return nullptr;
}

MenuLayout menu_layout(const Menu& menu, std::size_t scroll) {
    MenuLayout out;
    const auto& entries = menu.entries();
    if (entries.empty()) return out;
    switch (menu.page()) {
    case MenuPage::home: {
        out.grid = true;
        std::vector<std::size_t> tiles, buttons;
        for (std::size_t i = 0; i < entries.size(); ++i) (is_tile(entries[i].label) ? tiles : buttons).push_back(i);
        constexpr int tile_w = 212, tile_h = 168, gap = 16;
        const int count = static_cast<int>(tiles.size());
        int x = (screen_w - count * tile_w - (count - 1) * gap) / 2;
        for (const auto index : tiles) {
            out.boxes.push_back({index, MenuBoxKind::tile, {x, 104, tile_w, tile_h}, {}, {}});
            x += tile_w + gap;
        }
        constexpr int button_w = 288, button_h = 40;
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            const int column = static_cast<int>(i % 3), line = static_cast<int>(i / 3);
            out.boxes.push_back({buttons[i], MenuBoxKind::button,
                                 {32 + column * (button_w + 16), 292 + line * (button_h + 8), button_w, button_h}, {}, {}});
        }
        out.panel = {32, 450, 896, 44};
        break;
    }
    case MenuPage::briefing:
        out.grid = true;
        out.panel = {32, 96, 896, 366};
        out.boxes.push_back({0, MenuBoxKind::button, {560, 474, 368, 40}, {}, {}});
        if (entries.size() > 1) out.boxes.push_back({1, MenuBoxKind::button, {32, 474, 200, 40}, {}, {}});
        break;
    case MenuPage::custom: {
        const std::size_t rows = entries.size() >= 2 ? entries.size() - 2 : 0;
        for (std::size_t i = 0; i < rows; ++i) {
            const int y = 100 + static_cast<int>(i) * 44;
            MenuBox box{i, MenuBoxKind::adjust, {32, y, 488, 40}, {}, {}};
            box.less = {32 + 210, y, 40, 40};
            box.more = {32 + 488 - 40, y, 40, 40};
            out.boxes.push_back(box);
        }
        out.boxes.push_back({rows, MenuBoxKind::button, {248, 474, 272, 40}, {}, {}});
        out.boxes.push_back({rows + 1, MenuBoxKind::button, {32, 474, 200, 40}, {}, {}});
        out.panel = {544, 96, 384, 418};
        break;
    }
    case MenuPage::options: {
        for (std::size_t i = 0; i + 1 < entries.size(); ++i) {
            const int y = 140 + static_cast<int>(i) * 48;
            MenuBox box{i, MenuBoxKind::adjust, {180, y, 600, 40}, {}, {}};
            box.less = {180 + 280, y, 44, 40};
            box.more = {180 + 600 - 44, y, 44, 40};
            out.boxes.push_back(box);
        }
        out.boxes.push_back({entries.size() - 1, MenuBoxKind::button, {180, 474, 200, 40}, {}, {}});
        break;
    }
    default:
        list_page(out, menu, scroll, 32, 512, 104);
        out.panel = {576, 96, 352, 418};
        break;
    }
    return out;
}

MenuHit menu_hit(const MenuLayout& layout, int x, int y) {
    for (const auto& box : layout.boxes) {
        if (!box.rect.contains(x, y)) continue;
        return {true, box.index, box.less.contains(x, y) ? -1 : box.more.contains(x, y) ? 1 : 0};
    }
    return {};
}

std::size_t menu_step(const MenuLayout& layout, std::size_t focused, MenuKey key) {
    const MenuBox* from = layout.box_of(focused);
    if (!from) return focused;
    const bool vertical = key == MenuKey::up || key == MenuKey::down;
    const int sign = key == MenuKey::up || key == MenuKey::left ? -1 : 1;
    const auto centre = [](const MenuRect& r) { return std::pair<int, int>{r.x + r.w / 2, r.y + r.h / 2}; };
    const auto [fx, fy] = centre(from->rect);
    std::size_t best = focused;
    long best_score = -1;
    for (const auto& box : layout.boxes) {
        if (box.index == focused) continue;
        const auto [bx, by] = centre(box.rect);
        const long ahead = sign * (vertical ? by - fy : bx - fx);
        // Another line (or column) only: boxes side by side do not count as above or below each other.
        const bool beyond = vertical ? (sign > 0 ? box.rect.y >= from->rect.y + from->rect.h : box.rect.y + box.rect.h <= from->rect.y)
                                     : (sign > 0 ? box.rect.x >= from->rect.x + from->rect.w : box.rect.x + box.rect.w <= from->rect.x);
        if (ahead <= 0 || !beyond) continue;
        const long aside = std::labs(vertical ? bx - fx : by - fy);
        const long score = vertical ? ahead * 4 + aside : ahead + aside * 8;
        if (best_score < 0 || score < best_score) best = box.index, best_score = score;
    }
    return best;
}

}
