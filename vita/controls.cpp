#include "controls.h"
#include "dx/dx.h"
#include "host/input.h"
#include "platform/os.h"
#include "runtime/guest.h"
#include "runtime/win32.h"

#include <algorithm>
#include <cstdint>
#include <psp2/ctrl.h>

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
constexpr int arsenal_cell_pixels = 29; // the hit test in fn_00569190 divides by 29
// WA 3.8.1 uses a mouse speed of 16 to release automatic camera tracking.
constexpr int camera_step_pixels = 18;

uint32_t previous_buttons;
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
bool cross_click;
bool right_click;
uint64_t last_poll;

void observe_arsenal(X86 *cpu, uint32_t index)
{
    arsenal = cpu->r[R_ECX];
    arsenal_match_input = rd32(match_input_slot);
    recomp_base_ptrs[index](cpu);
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
    const auto now = os_monotonic_ns();
    if (now - last_poll < 4000000)
        return;
    last_poll = now;

    SceCtrlData pad = {};
    if (sceCtrlPeekBufferPositive2(0, &pad, 1) < 1)
        return;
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
    if (!in_match) {
        arsenal = 0;
        arsenal_match_input = 0;
    }
    const bool in_arsenal = in_match && arsenal_match_input == match_input &&
                           arsenal && gm_valid(arsenal, arsenal_open_offset + sizeof(uint32_t)) &&
                           rd32(arsenal + arsenal_open_offset) == 1;
    const bool scroll_camera = in_match && (pad.buttons & SCE_CTRL_SQUARE);
    const bool dpad_pointer = in_menu || scroll_camera || in_arsenal;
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

    // Keep the route chosen on button-down until release, even if the click
    // has already started a match or closed the arsenal.
    const bool cross_down = (pad.buttons & SCE_CTRL_CROSS) != 0;
    if ((changed & SCE_CTRL_CROSS) && cross_down)
        cross_click = in_menu || in_arsenal;

    const bool match_controls = in_match && !in_arsenal;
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
    if (!in_match)
        keys &= ~SCE_CTRL_R1;
    const uint32_t keys_changed = keys ^ previous_keys;
    for (const Binding &binding : bindings) {
        if (keys_changed & binding.button)
            send_key(binding.scan_code, (keys & binding.button) != 0);
    }
    previous_keys = keys;

    const bool previous_right_click = right_click;
    right_click = in_match && (pad.buttons & SCE_CTRL_SELECT) != 0;
    if (right_click != previous_right_click)
        host_input_button(1, right_click);
    const bool left_down = cross_click && cross_down;
    const bool left_changed = cross_click && (changed & SCE_CTRL_CROSS);
    if (left_changed)
        host_input_button(0, left_down);
    if (have_pointer) {
        int32_t x, y;
        host_get_cursor_pos(&x, &y);
        int dx = stick_delta(pad.rx);
        int dy = stick_delta(pad.ry);
        int dpad_step = 0;
        if (in_arsenal)
            dpad_step = arsenal_step;
        else if (scroll_camera)
            dpad_step = camera_step_pixels;
        else if (in_menu)
            dpad_step = 2;
        dx += dpad_step * axis_delta(pad.buttons, SCE_CTRL_RIGHT, SCE_CTRL_LEFT);
        dy += dpad_step * axis_delta(pad.buttons, SCE_CTRL_DOWN, SCE_CTRL_UP);
        x = std::clamp(x - origin_x + dx, 0, width - 1);
        y = std::clamp(y - origin_y + dy, 0, height - 1);
        const uint32_t mouse_keys = (left_down ? 1 : 0) | (right_click ? 2 : 0);
        if (dx || dy) {
            host_input_motion(x, y, dx, dy);
            host_set_client_cursor_pos(window, x, y);
            host_post_client_mouse_message(window, 0x0200, mouse_keys, x, y);
        }
        if (left_changed)
            host_post_client_mouse_message(window, left_down ? 0x0201 : 0x0202, mouse_keys, x, y);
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
    const int32_t arsenal_index = recomp_index_of(arsenal_update);
    if (arsenal_index >= 0 && !__atomic_load_n(&recomp_hooked[arsenal_index], __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&recomp_hook_ptrs[arsenal_index], &observe_arsenal, __ATOMIC_RELEASE);
        __atomic_store_n(&recomp_hooked[arsenal_index], 1, __ATOMIC_RELEASE);
    }
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    host_input_set_notify(dinput_host_input_changed);
    host_set_message_waiter(pump_messages);
    host_set_frame_pump(poll_controller);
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
