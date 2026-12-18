#include "controls.h"
#include "menu_keyboard.h"
#include "performance.h"
#include "dx/dx.h"
#include "host/input.h"
#include "platform/os.h"
#include "runtime/guest.h"
#include "runtime/win32.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <psp2/ctrl.h>
#include <psp2/touch.h>

namespace {
struct Binding {
    uint32_t button;
    uint8_t scan_code;
};

constexpr Binding bindings[] = {
    {SCE_CTRL_UP, 0xc8}, {SCE_CTRL_DOWN, 0xd0},
    {SCE_CTRL_LEFT, 0xcb}, {SCE_CTRL_RIGHT, 0xcd},
    {SCE_CTRL_CROSS, 0x39},    // Space, fire
    {SCE_CTRL_TRIANGLE, 0x1c}, // Enter, first jump
    {SCE_CTRL_CIRCLE, 0x0e},   // Backspace, second jump
    {SCE_CTRL_START, 0x01},    // Escape, pause
    {SCE_CTRL_R1, 0xd3}, // Delete, worm name detail
};

constexpr uint32_t directions = SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT;
// WA.exe 3.8.1 installs this procedure on its match window in fn_004ecd40.
constexpr uint32_t match_window_slot = 0x006b390c;
constexpr uint32_t match_window_proc = 0x00572660;
// fn_00572f50 sets the input object before a match and clears it on teardown.
constexpr uint32_t match_input_slot = 0x007a0884;
// The panel update receives the object in ECX. The game sets and clears its
// open field in fn_00569730 and fn_00569770, and uses it for hit testing.
constexpr uint32_t arsenal_update = 0x005697b0;
constexpr uint32_t arsenal_open_offset = 0x1dc;
// The local team updates a visible weapon cursor in fn_0055a0c0. Its aim
// state is cleared by fn_00556d00 when a target is accepted or cancelled.
constexpr uint32_t weapon_cursor_update = 0x0055a0c0;
constexpr uint32_t team_game_offset = 0x2c;
constexpr uint32_t team_player_offset = 0x40;
constexpr uint32_t team_cursor_directional = 0x3bc;
constexpr uint32_t team_cursor_active = 0x3d0;
constexpr uint32_t team_cursor_direction = 0x3ec;
constexpr uint32_t view_game_offset = 0x488;
constexpr uint32_t game_world_offset = 0x24;
constexpr uint32_t world_local_player = 0xd9dc;
constexpr uint32_t match_view_offset = 0xa0;
constexpr int arsenal_cell_pixels = 29; // the hit test in fn_00569190 divides by 29
// WA draws the pause menu and its confirmation panels inside the match window.
constexpr uint32_t pause_draw_entries[] = {0x00535200, 0x00535b10, 0x00535fc0};
// WA 3.8.1 uses a mouse speed of 16 to release automatic camera tracking.
constexpr int camera_step_pixels = 18;

uint32_t previous_buttons;
uint32_t keyboard_buttons;
uint32_t keyboard_window;
uint32_t previous_keys;
uint32_t pointer_directions;
uint32_t handheld_shortcuts;
uint32_t previous_extra_keys;
uint32_t blocked_extra_keys;
uint32_t last_match_input;
uint8_t fuse_seconds = 3;
bool high_bounce;
bool left_shoulder_tap;
uint8_t bounce_key;
uint64_t bounce_release_at;
uint32_t menu_window;
uint32_t arsenal;
uint32_t arsenal_match_input;
uint32_t arsenal_direction;
uint64_t next_arsenal_step;
uint32_t pause_drawn_for_match;
uint32_t pause_visible_for_match;
bool cross_click;
uint32_t cursor_team;
uint32_t cursor_match_input;
uint32_t strike_direction_key;
bool right_click;
uint64_t last_poll;

struct TouchViewport {
    int x, y, width, height, source_width, source_height;
};

enum class TouchRoute { none, menu, camera };
uint32_t active_weapon_cursor(uint32_t match_input);
TouchViewport touch_view{};
SceTouchPanelInfo touch_panel{};
bool touch_ready;
struct {
    uint32_t window, match;
    TouchRoute route;
    int id, start_x, start_y, x, y;
    bool blocked, dragged;
} touch{};

bool touch_point(const SceTouchReport &report, int &x, int &y)
{
    const auto &p = touch_panel;
    const auto &v = touch_view;
    if (!v.width || !v.height)
        return false;
    const int screen_x = (report.x - p.minDispX) * 960 / (p.maxDispX - p.minDispX + 1);
    const int screen_y = (report.y - p.minDispY) * 544 / (p.maxDispY - p.minDispY + 1);
    if (report.x < p.minDispX || report.y < p.minDispY || screen_x < v.x ||
            screen_y < v.y || screen_x >= v.x + v.width || screen_y >= v.y + v.height)
        return false;
    x = (screen_x - v.x) * v.source_width / v.width;
    y = (screen_y - v.y) * v.source_height / v.height;
    return true;
}

struct TouchInput {
    int x, y, dx, dy;
    bool tap;
};

TouchInput poll_touch(TouchRoute route, uint32_t window, uint32_t match)
{
    TouchInput input{};
    if (!touch_ready)
        return input;
    SceTouchData sample{};
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &sample, 1) < 1) {
        touch.blocked = true;
        return input;
    }
    const bool same_route = route == touch.route && window == touch.window && match == touch.match;
    if (!sample.reportNum) {
        if (same_route && route == TouchRoute::menu && !touch.blocked && !touch.dragged)
            input = {touch.x, touch.y, 0, 0, true};
        touch = {};
        return input;
    }
    int x, y;
    if (touch.blocked || route == TouchRoute::none || sample.reportNum != 1 ||
            (route == TouchRoute::camera && active_weapon_cursor(match)) ||
            !touch_point(sample.report[0], x, y)) {
        touch.blocked = true;
        return input;
    }
    if (touch.route == TouchRoute::none) {
        touch = {window, match, route, sample.report[0].id, x, y, x, y, false, false};
        return input;
    }
    if (!same_route || touch.id != sample.report[0].id) {
        touch.blocked = true;
        return input;
    }
    if (std::max(std::abs(x - touch.start_x), std::abs(y - touch.start_y)) >= 8)
        touch.dragged = true;
    if (route == TouchRoute::menu || !touch.dragged) {
        if (route == TouchRoute::menu) {
            touch.x = x;
            touch.y = y;
        }
        return input;
    }
    // Drag the map with the finger. The normal match camera breaks automatic
    // tracking once the relative motion crosses its mouse threshold.
    input.dx = touch.x - x;
    input.dy = touch.y - y;
    if (std::max(std::abs(input.dx), std::abs(input.dy)) < camera_step_pixels)
        return {};
    touch.x = x;
    touch.y = y;
    return input;
}

void observe_arsenal(X86 *cpu, uint32_t index)
{
    arsenal = cpu->r[R_ECX];
    arsenal_match_input = rd32(match_input_slot);
    recomp_base_ptrs[index](cpu);
}

void observe_weapon_cursor(X86 *cpu, uint32_t index)
{
    const uint32_t team = rd32(cpu->r[R_ESP] + 4);
    const uint32_t game = rd32(team + team_game_offset);
    const uint32_t world = rd32(game + game_world_offset);
    const auto player = static_cast<int8_t>(rd8(world + world_local_player));
    if (player >= 0 && rd32(team + team_player_offset) == static_cast<uint32_t>(player)) {
        cursor_team = team;
        cursor_match_input = rd32(match_input_slot);
    }
    recomp_base_ptrs[index](cpu);
}

uint32_t active_weapon_cursor(uint32_t match_input)
{
    if (cursor_match_input != match_input ||
            !gm_valid(cursor_team, team_cursor_direction + sizeof(uint32_t)) ||
            !rd32(cursor_team + team_cursor_active))
        return 0;
    const uint32_t view = rd32(match_input + match_view_offset);
    if (!gm_valid(view, view_game_offset + sizeof(uint32_t)) ||
            rd32(view + view_game_offset) != rd32(cursor_team + team_game_offset))
        return 0;
    return cursor_team;
}

void observe_pause_draw(X86 *cpu, uint32_t index)
{
    pause_drawn_for_match = rd32(match_input_slot);
    recomp_base_ptrs[index](cpu);
}

void hook_control_observer(uint32_t address, void (*observer)(X86 *, uint32_t))
{
    const int32_t index = recomp_index_of(address);
    if (index >= 0 && !__atomic_load_n(&recomp_hooked[index], __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&recomp_hook_ptrs[index], observer, __ATOMIC_RELEASE);
        __atomic_store_n(&recomp_hooked[index], 1, __ATOMIC_RELEASE);
    }
}

int axis_delta(uint32_t buttons, uint32_t positive, uint32_t negative)
{
    return (int)((buttons & positive) != 0) - (int)((buttons & negative) != 0);
}

int stick_delta(uint8_t axis)
{
    const int offset = (int)axis - 128;
    if (offset < -24)
        return (offset + 24) / 12;
    if (offset > 24)
        return (offset - 24) / 12;
    return 0;
}

void send_key(uint8_t scan_code, bool down)
{
    const HostKeyMapping mapping = host_key_mapping_for_dik(scan_code);
    host_input_key(mapping.mac, down);
    host_post_key_message(down ? 0x0100 : 0x0101, mapping.vk,
        host_key_lparam(mapping, down, false, !down));
}

void poll_controller(X86 *)
{
    VitaPerfScope measurement(VitaPerfPhase::probe_timer_input);
    const auto now = os_monotonic_ns();
    if (now - last_poll < 4000000)
        return;
    last_poll = now;

    SceCtrlData pad = {};
    if (sceCtrlPeekBufferPositive2(0, &pad, 1) < 1)
        return;
    keyboard_buttons &= pad.buttons;
    pad.buttons &= ~keyboard_buttons;
    const uint32_t changed = pad.buttons ^ previous_buttons;
    const uint32_t match_window = rd32(match_window_slot);
    const uint32_t match_input = rd32(match_input_slot);
    const bool in_match = match_input && host_window_visible(match_window) &&
                          host_window_proc(match_window) == match_window_proc;
    const uint32_t window = in_match ? match_window : host_close_target();
    int32_t origin_x, origin_y, width, height;
    const bool have_pointer = window && host_window_rect(window, &origin_x, &origin_y, &width, &height) &&
                              width > 0 && height > 0;
    const bool in_menu = have_pointer && !in_match;
    menu_window = in_menu ? window : 0;
    const uint32_t pressed = changed & pad.buttons;
    if (vita_menu_keyboard_active()) {
        if (menu_window != keyboard_window)
            vita_close_menu_keyboard();
        else
            vita_update_menu_keyboard(pressed);
        previous_buttons = pad.buttons;
        if (!vita_menu_keyboard_active()) {
            keyboard_buttons = pad.buttons;
            previous_buttons = 0;
        }
        return;
    }
    if (in_menu && (pressed & SCE_CTRL_SQUARE) &&
            !(pad.buttons & SCE_CTRL_CROSS) && !right_click) {
        for (const auto &binding : bindings)
            if (previous_keys & binding.button)
                send_key(binding.scan_code, false);
        previous_keys = 0;
        previous_buttons = pad.buttons;
        touch.blocked = true;
        keyboard_window = menu_window;
        vita_open_menu_keyboard();
        return;
    }
    if (!in_match) {
        arsenal = 0;
        arsenal_match_input = 0;
        cursor_team = 0;
        cursor_match_input = 0;
    }
    const bool in_arsenal = in_match && arsenal_match_input == match_input &&
                           arsenal && gm_valid(arsenal, arsenal_open_offset + sizeof(uint32_t)) &&
                           rd32(arsenal + arsenal_open_offset) == 1;
    const bool in_pause = in_match && pause_visible_for_match == match_input;
    const bool scroll_camera = in_match && (pad.buttons & SCE_CTRL_SQUARE);
    const bool dpad_pointer = in_menu || in_pause || scroll_camera || in_arsenal;
    const uint32_t new_arsenal_direction = in_arsenal ? pad.buttons & directions : 0;
    int arsenal_step = 0;
    if (new_arsenal_direction && (new_arsenal_direction != arsenal_direction || now >= next_arsenal_step)) {
        arsenal_step = arsenal_cell_pixels;
        next_arsenal_step = now + (new_arsenal_direction != arsenal_direction ? 320000000 : 110000000);
    }
    arsenal_direction = new_arsenal_direction;
    pointer_directions &= pad.buttons;
    if (dpad_pointer)
        pointer_directions |= pad.buttons & directions;

    const bool match_controls = in_match && !in_arsenal && !in_pause;
    const uint32_t targeting_team = match_controls &&
        ((pressed & (SCE_CTRL_CROSS | SCE_CTRL_R1)) || strike_direction_key)
        ? active_weapon_cursor(match_input) : 0;
    const bool directional_cursor = targeting_team &&
        rd32(targeting_team + team_cursor_directional);

    // Keep the route until release. Accepting a homing target returns X to
    // fire on the next press, even if the cursor closes while X is still held.
    const bool cross_down = (pad.buttons & SCE_CTRL_CROSS) != 0;
    if (pressed & SCE_CTRL_CROSS)
        cross_click = in_menu || in_arsenal || in_pause || targeting_team;

    if (!(pad.buttons & SCE_CTRL_R1)) {
        strike_direction_key = 0;
    } else if ((pressed & SCE_CTRL_R1) && directional_cursor) {
        const auto direction = static_cast<int32_t>(rd32(targeting_team + team_cursor_direction));
        strike_direction_key = direction < 0 ? SCE_CTRL_RIGHT : SCE_CTRL_LEFT;
    }
    const bool match_changed = last_match_input != match_input;
    if (bounce_key && (now >= bounce_release_at || !match_controls || match_changed)) {
        send_key(bounce_key, false);
        bounce_key = 0;
    }
    if (match_changed) {
        if (previous_extra_keys & SCE_CTRL_L2)
            send_key(fuse_seconds + 1, false);
        previous_extra_keys &= ~SCE_CTRL_L2;
        fuse_seconds = 3;
        high_bounce = false;
        left_shoulder_tap = false;
        last_match_input = match_input;
    }
    const bool l1_down = (pad.buttons & SCE_CTRL_L1) != 0;
    const uint32_t shortcuts = in_match && l1_down
        ? pad.buttons & (SCE_CTRL_TRIANGLE | SCE_CTRL_CIRCLE) : 0;
    // Releasing L first must not turn a held shortcut back into a jump.
    handheld_shortcuts = (handheld_shortcuts & pad.buttons) | shortcuts;
    if (changed & SCE_CTRL_L1) {
        if (l1_down) {
            left_shoulder_tap = match_controls;
        } else if (left_shoulder_tap && match_controls) {
            high_bounce = !high_bounce;
            if (bounce_key)
                send_key(bounce_key, false);
            bounce_key = high_bounce ? 0x4e : 0x4a; // Numpad + and -
            send_key(bounce_key, true);
            // Leave the key down across a gameplay input sample.
            bounce_release_at = now + 85000000;
        }
    }
    if (shortcuts || !match_controls)
        left_shoulder_tap = false;

    uint32_t requested_extras = pad.buttons & (SCE_CTRL_L2 | SCE_CTRL_R2);
    if (shortcuts & SCE_CTRL_TRIANGLE)
        requested_extras |= SCE_CTRL_L2;
    if (shortcuts & SCE_CTRL_CIRCLE)
        requested_extras |= SCE_CTRL_R2;
    blocked_extra_keys &= requested_extras;
    if (!match_controls || match_changed)
        blocked_extra_keys |= requested_extras;
    const uint32_t extra_keys = requested_extras & ~blocked_extra_keys;
    const uint32_t extra_changed = extra_keys ^ previous_extra_keys;
    if (extra_changed & SCE_CTRL_L2) {
        const bool down = (extra_keys & SCE_CTRL_L2) != 0;
        if (down)
            fuse_seconds = fuse_seconds % 5 + 1;
        send_key(fuse_seconds + 1, down); // top-row 1 through 5
    }
    if (extra_changed & SCE_CTRL_R2)
        send_key(0x0f, (extra_keys & SCE_CTRL_R2) != 0); // Tab, switch worm
    previous_extra_keys = extra_keys;

    uint32_t keys = pad.buttons & ~(pointer_directions | handheld_shortcuts);
    if (cross_click)
        keys &= ~SCE_CTRL_CROSS;
    if (!in_match || strike_direction_key)
        keys &= ~SCE_CTRL_R1;
    if (strike_direction_key && directional_cursor)
        keys = (keys & ~(SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) | strike_direction_key;
    const uint32_t keys_changed = keys ^ previous_keys;
    for (const Binding &binding : bindings) {
        if (keys_changed & binding.button)
            send_key(binding.scan_code, (keys & binding.button) != 0);
    }
    previous_keys = keys;

    const bool previous_right_click = right_click;
    right_click = (in_match || in_menu) && (pad.buttons & SCE_CTRL_SELECT) != 0;
    if (right_click != previous_right_click)
        host_input_button(1, right_click);
    const bool left_down = cross_click && cross_down;
    const bool left_changed = cross_click && (changed & SCE_CTRL_CROSS);
    if (left_changed)
        host_input_button(0, left_down);
    auto touch_route = TouchRoute::none;
    if (have_pointer && !left_down && !right_click) {
        if (in_menu)
            touch_route = TouchRoute::menu;
        else if (match_controls)
            touch_route = TouchRoute::camera;
    }
    const auto front = poll_touch(touch_route, window, match_input);
    if (have_pointer) {
        int32_t x, y;
        host_get_cursor_pos(&x, &y);
        int dx = stick_delta(pad.rx);
        int dy = stick_delta(pad.ry);
        int dpad_step = 0;
        if (in_pause)
            dpad_step = 2;
        else if (in_arsenal)
            dpad_step = arsenal_step;
        else if (scroll_camera)
            dpad_step = camera_step_pixels;
        else if (in_menu)
            dpad_step = 2;
        dx += dpad_step * axis_delta(pad.buttons, SCE_CTRL_RIGHT, SCE_CTRL_LEFT) + front.dx;
        dy += dpad_step * axis_delta(pad.buttons, SCE_CTRL_DOWN, SCE_CTRL_UP) + front.dy;
        x = std::clamp(front.tap ? front.x : x - origin_x + dx, 0, width - 1);
        y = std::clamp(front.tap ? front.y : y - origin_y + dy, 0, height - 1);
        const uint32_t mouse_keys = (left_down ? 1 : 0) | (right_click ? 2 : 0);
        if (dx || dy || front.tap) {
            host_input_motion(x, y, dx, dy);
            host_set_client_cursor_pos(window, x, y);
            host_post_client_mouse_message(window, 0x0200, mouse_keys, x, y);
        }
        if (left_changed)
            host_post_client_mouse_message(window, left_down ? 0x0201 : 0x0202, mouse_keys, x, y);
        if (front.tap) {
            host_input_button(0, true);
            host_post_client_mouse_message(window, 0x0201, mouse_keys | 1, x, y);
            host_input_button(0, false);
            host_post_client_mouse_message(window, 0x0202, mouse_keys, x, y);
        }
        if (right_click != previous_right_click)
            host_post_client_mouse_message(window, right_click ? 0x0204 : 0x0205, mouse_keys, x, y);
    }
    previous_buttons = pad.buttons;
}

bool pump_messages()
{
    poll_controller(nullptr);
    return host_messages_pending();
}
} // namespace

void vita_setup_controls()
{
    hook_control_observer(arsenal_update, &observe_arsenal);
    hook_control_observer(weapon_cursor_update, &observe_weapon_cursor);
    for (const uint32_t address : pause_draw_entries)
        hook_control_observer(address, &observe_pause_draw);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    touch_ready = sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &touch_panel) == 0 &&
        touch_panel.maxDispX > touch_panel.minDispX && touch_panel.maxDispY > touch_panel.minDispY &&
        sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START) == 0;
    host_input_set_notify(dinput_host_input_changed);
    host_set_message_waiter(pump_messages);
    host_set_frame_pump(poll_controller);
}

uint32_t vita_controls_take_pause_draw()
{
    const uint32_t paused_match = pause_drawn_for_match;
    pause_drawn_for_match = 0;
    return paused_match;
}

void vita_controls_frame_presented(int x, int y, int width, int height,
    int source_width, int source_height, uint32_t paused_match)
{
    if (touch.route != TouchRoute::none &&
            (touch_view.x != x || touch_view.y != y || touch_view.width != width ||
             touch_view.height != height || touch_view.source_width != source_width ||
             touch_view.source_height != source_height))
        touch.blocked = true;
    touch_view = {x, y, width, height, source_width, source_height};
    pause_visible_for_match = paused_match;
}

bool vita_controls_match_frame(bool &paused)
{
    const uint32_t match = rd32(match_input_slot);
    paused = match && pause_drawn_for_match == match;
    return match != 0;
}

bool vita_frontend_visible()
{
    return menu_window && !rd32(match_input_slot);
}

bool vita_menu_cursor(int32_t *x, int32_t *y)
{
    int32_t origin_x, origin_y;
    if (!menu_window || !host_cursor_visible() ||
            !host_window_rect(menu_window, &origin_x, &origin_y, nullptr, nullptr))
        return false;
    host_get_cursor_pos(x, y);
    *x -= origin_x;
    *y -= origin_y;
    return true;
}
