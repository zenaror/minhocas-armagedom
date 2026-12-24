// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "world.hpp"

#include <cstdint>

namespace artillery {

// Raw, platform-neutral controller state. Adapters (X11, SDL, Vita) fill it;
// nothing here knows about keys, windows or devices.
enum PadButton : std::uint32_t {
    pad_up = 1u << 0, pad_down = 1u << 1, pad_left = 1u << 2, pad_right = 1u << 3,
    pad_cross = 1u << 4, pad_circle = 1u << 5, pad_triangle = 1u << 6, pad_square = 1u << 7,
    pad_l1 = 1u << 8, pad_r1 = 1u << 9, pad_l2 = 1u << 10, pad_r2 = 1u << 11,
    pad_start = 1u << 12, pad_select = 1u << 13,
};

struct RawPad {
    std::uint32_t buttons = 0;
    int right_x = 128, right_y = 128;   // right stick, 0..255, 128 is centre
    int touches = 0;                    // fingers currently down
    int touch_id = 0;                   // id of the first finger
    int touch_x = 0, touch_y = 0;       // first finger, in view pixels
};

// What the adapter knows about the game state this poll.
struct ControlContext {
    bool in_match = false;
    bool in_menu = false;
    bool arsenal_open = false;
    bool paused = false;
    bool target_cursor = false;         // aiming cursor of a guided/air weapon
    bool directional_cursor = false;    // that cursor also has a strike side
    int cursor_side = 1;                // current strike side, -1 or 1
    std::uint64_t match_id = 0;         // changes when a new match begins
    std::uint64_t now_ns = 0;
};

struct ControlOutput {
    Input input;                        // per-tick intent; edges are valid for this poll only
    int camera_dx = 0, camera_dy = 0;   // pixels, move the view
    int cursor_dx = 0, cursor_dy = 0;   // pixels, move the pointer / target cursor
    int arsenal_dx = 0, arsenal_dy = 0; // cells to move in the arsenal grid
    bool click_down = false, click_up = false;
    bool right_down = false, right_up = false;
    bool tap = false;                   // menu touch: click at (tap_x, tap_y)
    int tap_x = 0, tap_y = 0;
    bool toggle_arsenal = false, toggle_pause = false, open_keyboard = false;
    bool name_detail = false;           // R1 in a match
    bool target_confirm = false;        // X while a target cursor is active
    bool strike_flip = false;           // R1 with a directional cursor
    int strike_side = 0;                // -1/1 when left/right chooses the side
    int fuse_seconds = 0;               // 1..5 when the fuse is cycled this poll
    bool bounce_toggle = false;         // short L1 tap
};

// Merge two polls into one simulation tick: held values follow the newest poll,
// edge actions are kept until a tick consumes them.
void merge_input(Input& pending, const Input& next);
Input consume_input(Input& pending);

class ControlMapper {
public:
    static constexpr int camera_step_pixels = 18;
    static constexpr int arsenal_cell_pixels = 29;
    ControlOutput update(const RawPad& pad, const ControlContext& ctx);
    int fuse_seconds() const { return fuse_; }
    void set_fuse(int seconds) { if (seconds >= 1 && seconds <= 5) fuse_ = seconds; }   // keyboard digits 1..5

private:
    struct Touch {
        bool active = false, blocked = false, dragged = false;
        int id = 0, start_x = 0, start_y = 0, x = 0, y = 0;
        bool menu_route = false;
    };
    std::uint32_t previous_ = 0;
    std::uint32_t keys_previous_ = 0;
    std::uint32_t pointer_directions_ = 0;
    std::uint32_t shortcuts_ = 0;
    std::uint32_t previous_extra_ = 0;
    std::uint32_t blocked_extra_ = 0;
    std::uint32_t arsenal_direction_ = 0;
    std::uint64_t next_arsenal_step_ = 0;
    std::uint64_t match_id_ = ~0ull;
    bool cross_click_ = false;
    bool left_shoulder_tap_ = false;
    bool fire_held_ = false;
    int strike_dir_ = 0;
    int fuse_ = 3;
    Touch touch_;
    std::uint64_t touch_match_ = 0;
    int touch_route_ = 0;
};

} // namespace artillery
