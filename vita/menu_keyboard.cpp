#include "menu_keyboard.h"
#include "host/input.h"
#include "runtime/win32.h"

#include <algorithm>
#include <array>
#include <psp2/ctrl.h>

namespace {
constexpr int columns = 12;
constexpr int rows = 4;
constexpr char keys[] =
    "ABCDEFGHIJKL"
    "MNOPQRSTUVWX"
    "YZ0123456789"
    " .,-_!?&()'/";
static_assert(sizeof keys == columns * rows + 1);

bool active;
bool uppercase;
int selection;

using Glyph = std::array<uint8_t, 7>;
constexpr Glyph letters[] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,14}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31}
};
constexpr Glyph digits[] = {
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}
};
constexpr Glyph punctuation[] = {
    {}, {0,0,0,0,0,6,6}, {0,0,0,0,0,6,4}, {0,0,0,31,0,0,0},
    {0,0,0,0,0,0,31}, {4,4,4,4,4,0,4}, {14,17,1,2,4,0,4},
    {12,18,20,8,21,18,13}, {2,4,8,8,8,4,2}, {8,4,2,2,2,4,8},
    {4,4,8,0,0,0,0}, {1,1,2,4,8,16,16}
};

Glyph glyph(char key)
{
    if (key >= 'A' && key <= 'Z')
        return letters[key - 'A'];
    if (key >= '0' && key <= '9')
        return digits[key - '0'];
    for (int i = 0; i < columns; ++i)
        if (keys[(rows - 1) * columns + i] == key)
            return punctuation[i];
    return {};
}

void rect(uint32_t *frame, int pitch, int x, int y, int w, int h, uint32_t color)
{
    for (int row = 0; row < h; ++row)
        std::fill_n(frame + (y + row) * pitch + x, w, color);
}

void label(uint32_t *frame, int pitch, int x, int y, int scale, const char *text)
{
    for (; *text; ++text, x += 6 * scale) {
        const auto bits = glyph(*text);
        for (int row = 0; row < 7; ++row)
            for (int col = 0; col < 5; ++col)
                if (bits[row] & (16 >> col))
                    rect(frame, pitch, x + col * scale, y + row * scale, scale, scale, 0xfffafafa);
    }
}
} // namespace

void vita_open_menu_keyboard()
{
    active = true;
    uppercase = true;
    selection = 0;
}

bool vita_menu_keyboard_active() { return active; }
void vita_close_menu_keyboard() { active = false; }

void vita_update_menu_keyboard(uint32_t pressed)
{
    if (pressed & SCE_CTRL_START) {
        vita_close_menu_keyboard();
        return;
    }
    const int dx = !!(pressed & SCE_CTRL_RIGHT) - !!(pressed & SCE_CTRL_LEFT);
    const int dy = !!(pressed & SCE_CTRL_DOWN) - !!(pressed & SCE_CTRL_UP);
    selection = ((selection / columns + dy + rows) % rows) * columns +
        (selection % columns + dx + columns) % columns;
    if (pressed & SCE_CTRL_SQUARE)
        uppercase = !uppercase;
    if (pressed & SCE_CTRL_CIRCLE) {
        const auto backspace = host_key_mapping_for_dik(0x0e);
        host_post_key_message(0x0100, backspace.vk,
            host_key_lparam(backspace, true, false, false), 8);
        host_post_key_message(0x0101, backspace.vk,
            host_key_lparam(backspace, false, false, true));
    }
    if (pressed & SCE_CTRL_CROSS) {
        const char key = keys[selection];
        const uint32_t character = !uppercase && key >= 'A' && key <= 'Z' ? key + ('a' - 'A') : key;
        host_post_key_message(0x0102, character, 1);
    }
}

void vita_draw_menu_keyboard(uint32_t *frame, int pitch, int width, int height)
{
    if (!active)
        return;
    constexpr int cell_width = 49, cell_height = 37;
    constexpr int panel_width = columns * cell_width + 24;
    constexpr int panel_height = rows * cell_height + 58;
    const int x = (width - panel_width) / 2;
    const int y = height - panel_height - 24;
    if (x < 0 || y < 0)
        return;
    rect(frame, pitch, x, y, panel_width, panel_height, 0xff39291b);
    rect(frame, pitch, x + 2, y + 2, panel_width - 4, panel_height - 4, 0xff251c15);
    label(frame, pitch, x + 12, y + 12, 2, uppercase ? "TECLADO - MAIUSCULAS" : "TECLADO - MINUSCULAS");
    for (int index = 0; index < columns * rows; ++index) {
        const int left = x + 12 + (index % columns) * cell_width;
        const int top = y + 36 + (index / columns) * cell_height;
        rect(frame, pitch, left, top, cell_width - 4, cell_height - 4,
            index == selection ? 0xff267ab4 : 0xff56412e);
        const char key[] = {keys[index], '\0'};
        label(frame, pitch, left + (index == (rows - 1) * columns ? 4 : 17), top + 9,
            index == (rows - 1) * columns ? 1 : 2, key[0] == ' ' ? "ESPACO" : key);
    }
    label(frame, pitch, x + 12, y + panel_height - 16, 2, "X DIGITA    O APAGA    QUADRADO CAIXA    START FECHA");
}
