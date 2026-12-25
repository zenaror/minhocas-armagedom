// SPDX-License-Identifier: MPL-2.0
// Portable controller mapping. The rules mirror the behaviour of the Vita port
// (vita/controls.cpp): modifier latching, per-context X routing, transition
// locks and touch routing. Nothing here depends on any platform API.
#include "controls.hpp"

#include <algorithm>
#include <cstdlib>

namespace artillery {
namespace {
constexpr std::uint32_t directions = pad_up | pad_down | pad_left | pad_right;
constexpr int touch_drag_threshold = 8;

int axis(std::uint32_t buttons, std::uint32_t positive, std::uint32_t negative) {
    return static_cast<int>((buttons & positive) != 0) - static_cast<int>((buttons & negative) != 0);
}

int stick_delta(int value) {
    const int offset = value - 128;
    if (offset < -24) return (offset + 24) / 12;
    if (offset > 24) return (offset - 24) / 12;
    return 0;
}
} // namespace

void merge_input(Input& pending, const Input& next) {
    pending.move = next.move;
    pending.aim = next.aim;
    pending.charging = next.charging;
    pending.jump |= next.jump;
    pending.high_jump |= next.high_jump;
    pending.switch_unit |= next.switch_unit;
    pending.change_weapon |= next.change_weapon;
    pending.release |= next.release;
    if (next.fuse_seconds) pending.fuse_seconds = next.fuse_seconds;
}

Input consume_input(Input& pending) {
    const Input taken = pending;
    pending.jump = pending.high_jump = pending.switch_unit = pending.change_weapon = pending.release = false;
    pending.fuse_seconds = 0;
    return taken;
}

ControlOutput ControlMapper::update(const RawPad& pad, const ControlContext& ctx) {
    ControlOutput out;
    const std::uint32_t buttons = pad.buttons;
    const std::uint32_t changed = buttons ^ previous_;
    const std::uint32_t pressed = changed & buttons;
    const bool in_match = ctx.in_match;
    const bool in_menu = ctx.in_menu && !in_match;
    const bool in_arsenal = in_match && ctx.arsenal_open;
    const bool in_pause = in_match && ctx.paused;
    const bool match_changed = match_id_ != ctx.match_id;
    const bool scroll_camera = in_match && (buttons & pad_square);
    const bool dpad_pointer = in_menu || in_pause || scroll_camera || in_arsenal;
    const bool match_controls = in_match && !in_arsenal && !in_pause;

    if (in_menu && (pressed & pad_square) && !(buttons & pad_cross) && !(previous_ & pad_select)) {
        out.open_keyboard = true;
        touch_.blocked = true;
    }

    // Arsenal grid: first step after 320 ms, then every 110 ms, immediate on change.
    const std::uint32_t arsenal_now = in_arsenal ? buttons & directions : 0;
    int arsenal_step = 0;
    if (arsenal_now && (arsenal_now != arsenal_direction_ || ctx.now_ns >= next_arsenal_step_)) {
        arsenal_step = arsenal_cell_pixels;
        next_arsenal_step_ = ctx.now_ns + (arsenal_now != arsenal_direction_ ? 320000000ull : 110000000ull);
        out.arsenal_dx = axis(buttons, pad_right, pad_left);
        out.arsenal_dy = axis(buttons, pad_down, pad_up);
    }
    arsenal_direction_ = arsenal_now;
    (void)arsenal_step;

    // A direction used to move a pointer stays suppressed until released.
    pointer_directions_ &= buttons;
    if (dpad_pointer) pointer_directions_ |= buttons & directions;

    const bool targeting = match_controls && ctx.target_cursor &&
        ((pressed & (pad_cross | pad_r1)) || strike_dir_ != 0);
    const bool directional = targeting && ctx.directional_cursor;
    // Left/right choose the strike side whenever such a cursor is on screen.
    const bool side_mode = match_controls && ctx.target_cursor && ctx.directional_cursor;

    // X keeps the route chosen when it was pressed until it is released.
    const bool cross_down = (buttons & pad_cross) != 0;
    if (pressed & pad_cross) cross_click_ = in_menu || in_arsenal || in_pause || targeting;

    if (!(buttons & pad_r1)) {
        strike_dir_ = 0;
    } else if ((pressed & pad_r1) && directional) {
        strike_dir_ = ctx.cursor_side < 0 ? 1 : -1;
        out.strike_flip = true;
    }

    if (match_changed) {
        previous_extra_ &= ~static_cast<std::uint32_t>(pad_l2);
        fuse_ = 3;
        left_shoulder_tap_ = false;
        fire_held_ = false;
        match_id_ = ctx.match_id;
    }

    // L1 alone toggles the bounce; L1 + Triangle/Circle become the L2/R2 actions.
    const bool l1_down = (buttons & pad_l1) != 0;
    const std::uint32_t shortcuts = in_match && l1_down ? buttons & (pad_triangle | pad_circle) : 0;
    shortcuts_ = (shortcuts_ & buttons) | shortcuts;  // releasing L1 first must not become a jump
    if (changed & pad_l1) {
        if (l1_down) left_shoulder_tap_ = match_controls;
        else if (left_shoulder_tap_ && match_controls) out.bounce_toggle = true;
    }
    if (shortcuts || !match_controls) left_shoulder_tap_ = false;

    std::uint32_t requested = buttons & (pad_l2 | pad_r2);
    if (shortcuts & pad_triangle) requested |= pad_l2;
    if (shortcuts & pad_circle) requested |= pad_r2;
    blocked_extra_ &= requested;
    if (!match_controls || match_changed) blocked_extra_ |= requested;
    const std::uint32_t extra = requested & ~blocked_extra_;
    const std::uint32_t extra_changed = extra ^ previous_extra_;
    if ((extra_changed & pad_l2) && (extra & pad_l2)) {
        fuse_ = fuse_ % 5 + 1;
        out.fuse_seconds = fuse_;
    }
    if ((extra_changed & pad_r2) && (extra & pad_r2)) out.input.switch_unit = true;
    previous_extra_ = extra;

    std::uint32_t keys = buttons & ~(pointer_directions_ | shortcuts_);
    if (cross_click_) keys &= ~static_cast<std::uint32_t>(pad_cross);
    if (!in_match || strike_dir_ != 0) keys &= ~static_cast<std::uint32_t>(pad_r1);
    int strike_side = 0;
    if (strike_dir_ != 0 && directional) {
        keys &= ~static_cast<std::uint32_t>(pad_left | pad_right);
        strike_side = strike_dir_;
    } else if (side_mode) {
        strike_side = axis(keys, pad_right, pad_left);
    }
    out.strike_side = strike_side;
    const std::uint32_t keys_pressed = keys & ~keys_previous_;

    if (match_controls) {
        if (!side_mode) {
            out.input.move = axis(keys, pad_right, pad_left);
            out.input.aim = axis(keys, pad_up, pad_down);
        }
        if (!(keys & pad_cross) || cross_click_) {
            if (fire_held_) out.input.release = true;
            fire_held_ = false;
        } else {
            fire_held_ = true;
            out.input.charging = true;
        }
        if (keys_pressed & (pad_triangle | pad_circle)) out.input.jump = true;
        if (keys_pressed & pad_r1) out.name_detail = true;
        if (targeting && cross_click_ && (pressed & pad_cross)) out.target_confirm = true;
    } else {
        fire_held_ = false;
    }
    if (keys_pressed & pad_start) out.toggle_pause = true;

    // Select is the secondary click; in a match it also opens the arsenal.
    const bool right_now = (in_match || in_menu) && (buttons & pad_select);
    const bool right_before = (previous_ & pad_select) && (in_match || in_menu);
    out.right_down = right_now && !right_before;
    out.right_up = !right_now && right_before;
    if (out.right_down && in_match) out.toggle_arsenal = true;

    const bool left_down = cross_click_ && cross_down;
    const bool left_changed = cross_click_ && (changed & pad_cross);
    out.click_down = left_changed && left_down;
    out.click_up = left_changed && !left_down;

    // Touch: a menu tap on release, or a drag that moves the camera.
    int route = 0;  // 0 none, 1 menu, 2 camera
    if (!left_down && !right_now) {
        if (in_menu) route = 1;
        else if (match_controls) route = 2;
    }
    if (pad.touches == 0) {
        if (touch_.active && touch_.menu_route && route == 1 && !touch_.blocked && !touch_.dragged) {
            out.tap = true;
            out.tap_x = touch_.x;
            out.tap_y = touch_.y;
        }
        touch_ = Touch{};
    } else if (touch_.blocked || route == 0 || pad.touches != 1 ||
               (route == 2 && ctx.target_cursor)) {
        touch_.blocked = true;
    } else if (!touch_.active) {
        touch_ = Touch{true, false, false, pad.touch_id, pad.touch_x, pad.touch_y,
                       pad.touch_x, pad.touch_y, route == 1};
        touch_route_ = route;
        touch_match_ = ctx.match_id;
    } else if (route != touch_route_ || ctx.match_id != touch_match_ || touch_.id != pad.touch_id) {
        touch_.blocked = true;
    } else {
        if (std::max(std::abs(pad.touch_x - touch_.start_x), std::abs(pad.touch_y - touch_.start_y)) >=
            touch_drag_threshold)
            touch_.dragged = true;
        if (route == 1) {
            touch_.x = pad.touch_x;
            touch_.y = pad.touch_y;
        } else if (touch_.dragged) {
            const int dx = touch_.x - pad.touch_x, dy = touch_.y - pad.touch_y;
            if (std::max(std::abs(dx), std::abs(dy)) >= camera_step_pixels) {
                out.camera_dx += dx;
                out.camera_dy += dy;
                touch_.x = pad.touch_x;
                touch_.y = pad.touch_y;
            }
        }
    }

    // Pointer and camera deltas.
    out.cursor_dx = stick_delta(pad.right_x);
    out.cursor_dy = stick_delta(pad.right_y);
    const int dir_x = axis(buttons, pad_right, pad_left), dir_y = axis(buttons, pad_down, pad_up);
    if (in_pause || (in_menu && !in_arsenal)) {
        out.cursor_dx += 2 * dir_x;
        out.cursor_dy += 2 * dir_y;
    } else if (in_arsenal) {
        // arsenal cells are reported in arsenal_dx/dy
    } else if (scroll_camera) {
        if (ctx.target_cursor) {
            out.cursor_dx += camera_step_pixels * dir_x;
            out.cursor_dy += camera_step_pixels * dir_y;
        } else {
            out.camera_dx += camera_step_pixels * dir_x;
            out.camera_dy += camera_step_pixels * dir_y;
        }
    }

    keys_previous_ = keys;
    previous_ = buttons;
    return out;
}

} // namespace artillery
