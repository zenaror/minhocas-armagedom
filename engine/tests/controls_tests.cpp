// SPDX-License-Identifier: MPL-2.0
// Contract tests for the portable controller mapping and the camera. The cases
// transcribe the behaviour of the Vita port (vita/controls.cpp, README).
#include "camera.hpp"
#include "controls.hpp"

#include <iostream>
#include <stdexcept>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct Rig {
    ControlMapper mapper;
    ControlContext ctx;
    RawPad pad;
    Rig() { ctx.in_match = true; ctx.match_id = 1; }
    ControlOutput poll(std::uint32_t buttons) {
        pad.buttons = buttons;
        ctx.now_ns += 16'000'000;
        return mapper.update(pad, ctx);
    }
};

void match_basics() {
    Rig r;
    r.poll(0);
    auto o = r.poll(pad_left | pad_up);
    check(o.input.move == -1 && o.input.aim == 1, "dpad moves and aims");
    o = r.poll(pad_right | pad_down);
    check(o.input.move == 1 && o.input.aim == -1, "dpad right/down");
    r.poll(0);
    o = r.poll(pad_triangle);
    check(o.input.jump, "triangle jumps");
    o = r.poll(pad_triangle);
    check(!o.input.jump, "jump is an edge");
    r.poll(0);
    o = r.poll(pad_circle);
    check(o.input.jump, "circle jumps");
    r.poll(0);
    o = r.poll(pad_cross);
    check(o.input.charging && !o.input.release, "X charges while held");
    o = r.poll(pad_cross);
    check(o.input.charging, "charge continues");
    o = r.poll(0);
    check(!o.input.charging && o.input.release, "release fires");
    o = r.poll(0);
    check(!o.input.release, "release is an edge");
    o = r.poll(pad_start);
    check(o.toggle_pause, "start pauses");
    o = r.poll(pad_start);
    check(!o.toggle_pause, "pause is an edge");
    r.poll(0);
    o = r.poll(pad_r1);
    check(o.name_detail, "R1 toggles name detail");
}

void camera_modifier() {
    Rig r;
    r.poll(0);
    auto o = r.poll(pad_square | pad_right);
    check(o.camera_dx == ControlMapper::camera_step_pixels && o.input.move == 0, "square+dpad pans the camera");
    // Releasing Square first must not turn the held direction into a move.
    o = r.poll(pad_right);
    check(o.input.move == 0 && o.camera_dx == 0, "direction stays suppressed after square");
    r.poll(0);
    o = r.poll(pad_right);
    check(o.input.move == 1, "direction moves again after release");
    // With a target cursor Square+dpad moves the cursor, not the camera.
    r.poll(0);
    r.ctx.target_cursor = true;
    o = r.poll(pad_square | pad_down);
    check(o.cursor_dy == ControlMapper::camera_step_pixels && o.camera_dy == 0, "target cursor takes square+dpad");
}

void shoulder_shortcuts() {
    Rig r;
    r.poll(0);
    auto o = r.poll(pad_l2);
    check(o.fuse_seconds == 4, "L2 cycles fuse 3 -> 4");
    r.poll(0);
    for (int expected : {5, 1, 2, 3}) {
        o = r.poll(pad_l2);
        check(o.fuse_seconds == expected, "fuse wraps 1..5");
        r.poll(0);
    }
    o = r.poll(pad_r2);
    check(o.input.switch_unit, "R2 switches unit");
    r.poll(0);
    // L1 + Triangle is the L2 action, not a jump; L1 + Circle is R2.
    r.poll(pad_l1);
    o = r.poll(pad_l1 | pad_triangle);
    check(!o.input.jump && o.fuse_seconds == 4, "L1+triangle cycles fuse");
    // Releasing L1 first must not turn the held triangle into a jump.
    o = r.poll(pad_triangle);
    check(!o.input.jump, "triangle stays latched after L1 release");
    r.poll(0);
    r.poll(pad_l1);
    o = r.poll(pad_l1 | pad_circle);
    check(!o.input.jump && o.input.switch_unit, "L1+circle switches unit");
    r.poll(0);
    // A short L1 tap toggles the bounce; a modified L1 does not.
    r.poll(pad_l1);
    o = r.poll(0);
    check(o.bounce_toggle, "L1 tap toggles bounce");
    r.poll(pad_l1);
    r.poll(pad_l1 | pad_circle);
    r.poll(pad_circle);
    o = r.poll(0);
    check(!o.bounce_toggle, "L1 used as modifier does not toggle bounce");
}

void transition_locks() {
    Rig r;
    // Extras held while the match is not controllable stay blocked until released.
    r.ctx.paused = true;
    r.poll(0);
    auto o = r.poll(pad_l2);
    check(o.fuse_seconds == 0, "fuse blocked while paused");
    r.ctx.paused = false;
    o = r.poll(pad_l2);
    check(o.fuse_seconds == 0, "still blocked until released");
    r.poll(0);
    o = r.poll(pad_l2);
    check(o.fuse_seconds == 4, "works after release");
    // A new match resets the fuse and blocks held extras.
    r.poll(0);
    r.ctx.match_id = 2;
    o = r.poll(pad_l2);
    check(o.fuse_seconds == 0 && r.mapper.fuse_seconds() == 3, "new match resets fuse and blocks");
}

void context_routing() {
    Rig r;
    // In the arsenal X is a click and never a shot.
    r.ctx.arsenal_open = true;
    r.poll(0);
    auto o = r.poll(pad_cross);
    check(o.click_down && !o.input.charging, "X clicks in the arsenal");
    o = r.poll(0);
    check(o.click_up && !o.input.release, "X release clicks up");
    r.ctx.arsenal_open = false;
    // The route chosen at press time lasts until release.
    r.poll(0);
    r.ctx.target_cursor = true;
    o = r.poll(pad_cross);
    check(o.target_confirm && o.click_down && !o.input.charging, "X confirms a target");
    r.ctx.target_cursor = false;
    o = r.poll(pad_cross);
    check(!o.input.charging, "route held until release");
    o = r.poll(0);
    check(o.click_up && !o.input.release, "still a click on release");
    o = r.poll(pad_cross);
    check(o.input.charging && !o.click_down, "next press fires again");
    r.poll(0);
    // Arsenal grid: immediate step, 320 ms before repeat, 110 ms afterwards.
    r.ctx.arsenal_open = true;
    r.ctx.now_ns = 1'000'000'000;
    ControlMapper mapper;
    RawPad pad;
    pad.buttons = pad_right;
    ControlContext c = r.ctx;
    int steps = 0;
    int first_gap = 0;
    for (int i = 0; i < 100; ++i) {  // 10 ms polls over one second
        c.now_ns += 10'000'000;
        const int step = mapper.update(pad, c).arsenal_dx;
        steps += step;
        if (step && steps == 2) first_gap = i;
    }
    check(first_gap >= 31 && first_gap <= 33, "first repeat after 320 ms");
    check(steps >= 7 && steps <= 9, "arsenal repeats about every 110 ms after that");
    c.now_ns += 1;
    pad.buttons = pad_left;
    check(mapper.update(pad, c).arsenal_dx == -1, "direction change steps at once");
}

void menu_and_touch() {
    Rig r;
    r.ctx.in_match = false;
    r.ctx.in_menu = true;
    r.poll(0);
    auto o = r.poll(pad_down);
    check(o.cursor_dy == 2, "menu dpad moves the cursor 2 px");
    r.poll(0);
    o = r.poll(pad_select);
    check(o.right_down && !o.toggle_arsenal, "select right-clicks in menus");
    o = r.poll(0);
    check(o.right_up, "select release");
    o = r.poll(pad_square);
    check(o.open_keyboard, "square opens the keyboard");
    // Stick dead zone and scaling.
    r.pad.right_x = 128 + 24;
    check(r.poll(0).cursor_dx == 0, "stick dead zone");
    r.pad.right_x = 128 + 24 + 12;
    check(r.poll(0).cursor_dx == 1, "stick starts at 1");
    r.pad.right_x = 0;
    check(r.poll(0).cursor_dx == (-128 + 24) / 12, "stick left");
    r.pad.right_x = 128;
    // A short touch becomes a tap on release, at the last position.
    r.pad.touches = 1; r.pad.touch_id = 7; r.pad.touch_x = 100; r.pad.touch_y = 50;
    o = r.poll(0);
    check(!o.tap, "no tap while down");
    r.pad.touch_x = 103;
    o = r.poll(0);
    r.pad.touches = 0;
    o = r.poll(0);
    check(o.tap && o.tap_x == 103 && o.tap_y == 50, "tap at release");
    // A drag is not a tap.
    r.pad.touches = 1; r.pad.touch_x = 100;
    r.poll(0);
    r.pad.touch_x = 140;
    r.poll(0);
    r.pad.touches = 0;
    check(!r.poll(0).tap, "drag is not a tap");
    // A second finger blocks the whole gesture.
    r.pad.touches = 1; r.pad.touch_x = 100;
    r.poll(0);
    r.pad.touches = 2;
    r.poll(0);
    r.pad.touches = 1;
    r.poll(0);
    r.pad.touches = 0;
    check(!r.poll(0).tap, "multi-touch blocks the tap");
}

void match_touch_camera() {
    Rig r;
    r.pad.touches = 1; r.pad.touch_id = 3; r.pad.touch_x = 400; r.pad.touch_y = 300;
    r.poll(0);
    r.pad.touch_x = 395;  // below the drag threshold
    check(r.poll(0).camera_dx == 0, "small move is not a drag");
    r.pad.touch_x = 389;  // dragged (>= 8 px), but under the 18 px step
    check(r.poll(0).camera_dx == 0, "drag below one step");
    r.pad.touch_x = 330;
    auto o = r.poll(0);
    check(o.camera_dx == 400 - 330 && o.camera_dy == 0, "finger drags the map");
    // An active target cursor disables the camera route.
    r.pad.touches = 0;
    r.poll(0);
    r.ctx.target_cursor = true;
    r.pad.touches = 1; r.pad.touch_x = 400;
    r.poll(0);
    r.pad.touch_x = 300;
    check(r.poll(0).camera_dx == 0, "no camera drag with a target cursor");
}

void strike_cursor() {
    Rig r;
    r.ctx.target_cursor = true;
    r.ctx.directional_cursor = true;
    r.ctx.cursor_side = 1;
    r.poll(0);
    auto o = r.poll(pad_r1);
    check(o.strike_flip && o.strike_side == -1, "R1 flips the strike side");
    o = r.poll(pad_r1 | pad_left);
    check(o.strike_side == -1 && o.input.move == 0, "side held by R1, left/right do not move");
    r.poll(0);
    o = r.poll(pad_right);
    check(o.strike_side == 1 && o.input.move == 0, "left/right choose the side");
}

void merging_and_camera() {
    Input pending, tick;
    Input a; a.move = 1; a.jump = true; a.charging = true;
    Input b; b.move = 0; b.release = true;
    merge_input(pending, a);
    merge_input(pending, b);
    tick = consume_input(pending);
    check(tick.jump && tick.release && tick.move == 0 && !tick.charging, "merge keeps edges, newest hold");
    check(!consume_input(pending).jump, "edges consumed once");

    Camera cam(720, 408);
    cam.follow({480, 270});
    cam.snap();
    check(cam.origin().x == 120 && cam.origin().y == 66, "centres on target");
    cam.follow({0, 0});
    cam.snap();
    check(cam.origin().x == 0 && cam.origin().y == 0, "clamped to the world");
    cam.pan(30, 20);
    check(!cam.tracking() && cam.origin().x == 30 && cam.origin().y == 20, "pan breaks tracking");
    cam.pan(1000, 1000);
    check(cam.origin().x == world_width - 720 && cam.origin().y == world_height - 408, "pan clamps");
    cam.follow({480, 270});
    for (int i = 0; i < 200; ++i) cam.update();
    check(cam.origin().x == 120 && cam.origin().y == 66 || (cam.origin().x > 119.9 && cam.origin().x < 120.1),
          "smooth follow converges");
    Camera full(960, 544);
    full.follow({100, 100});
    full.snap();
    check(full.origin().x == 0 && full.origin().y == (540 - 544) / 2.0, "view taller than world is centred");
    const auto w = cam.to_world(10, 10);
    check(cam.to_view(w).x == 10, "view/world conversion round-trips");
}
}

void keyboard_fuse() {
    Rig r;
    r.poll(0);
    r.mapper.set_fuse(4);   // keyboard digit 4
    check(r.mapper.fuse_seconds() == 4, "digit keys set the fuse length");
    r.mapper.set_fuse(9);
    check(r.mapper.fuse_seconds() == 4, "out-of-range digits are ignored");
    auto o = r.poll(pad_l2);
    check(o.fuse_seconds == 5, "the shoulder cycle continues from the keyboard value");
}

int main() {
    try {
        match_basics();
        camera_modifier();
        shoulder_shortcuts();
        transition_locks();
        context_routing();
        menu_and_touch();
        match_touch_camera();
        strike_cursor();
        merging_and_camera();
        keyboard_fuse();
        std::cout << "controller mapping, touch routing and camera contracts passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
