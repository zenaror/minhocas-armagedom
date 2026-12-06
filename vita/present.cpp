#include "controls.h"
#include "dx/host_api.h"
#include "runtime/display_seam.h"
#include "runtime/win32.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>

namespace {
constexpr int screen_width = 960;
constexpr int screen_height = 544;
constexpr unsigned frame_bytes = 2 * 1024 * 1024;
constexpr uint32_t black = 0xff000000;
static_assert(frame_bytes >= screen_width * screen_height * sizeof(uint32_t));

uint8_t *display_memory;
unsigned back_buffer;
bool reported_frame;

bool prepare_buffers()
{
    const SceUID memory = sceKernelAllocMemBlock("wa_framebuffers",
        SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * frame_bytes, nullptr);
    if (memory < 0)
        return false;

    void *base = nullptr;
    if (sceKernelGetMemBlockBase(memory, &base) < 0 || !base) {
        sceKernelFreeMemBlock(memory);
        return false;
    }
    // The display can still scan the last submitted buffer during process shutdown.
    display_memory = static_cast<uint8_t *>(base);
    return true;
}

uint32_t display_pixel(const uint8_t *source, int bpp, const uint32_t *palette)
{
    uint32_t rgb = 0;
    if (bpp == 32) {
        memcpy(&rgb, source, sizeof rgb);
    } else if (bpp == 16) {
        uint16_t value;
        memcpy(&value, source, sizeof value);
        const uint32_t red = (value >> 11) & 31;
        const uint32_t green = (value >> 5) & 63;
        const uint32_t blue = value & 31;
        rgb = ((red << 3 | red >> 2) << 16) |
              ((green << 2 | green >> 4) << 8) |
              (blue << 3 | blue >> 2);
    } else if (palette) {
        rgb = palette[*source];
    }

    return black | ((rgb & 0xff0000) >> 16) | (rgb & 0x00ff00) | ((rgb & 0xff) << 16);
}

// The original front end uses a Windows cursor, which sits outside DirectDraw.
void draw_menu_cursor(uint32_t *frame, int x, int y, int left, int top, int right, int bottom)
{
    int32_t width, height, hotspot_x, hotspot_y;
    const uint32_t *pixels = nullptr;
    if (host_cursor_image(nullptr, &width, &height, &hotspot_x, &hotspot_y, &pixels)) {
        const int origin_x = x - hotspot_x;
        const int origin_y = y - hotspot_y;
        for (int row = std::max(origin_y, top); row < std::min(origin_y + height, bottom); ++row) {
            for (int col = std::max(origin_x, left); col < std::min(origin_x + width, right); ++col) {
                const uint32_t pixel = pixels[(row - origin_y) * width + col - origin_x];
                const uint32_t alpha = pixel >> 24;
                if (!alpha)
                    continue;
                const uint32_t source = display_pixel(reinterpret_cast<const uint8_t *>(&pixel), 32, nullptr);
                auto &destination = frame[row * screen_width + col];
                uint32_t blended = black;
                for (unsigned shift = 0; shift < 24; shift += 8) {
                    const uint32_t src = (source >> shift) & 255;
                    const uint32_t dst = (destination >> shift) & 255;
                    blended |= ((src * alpha + dst * (255 - alpha) + 127) / 255) << shift;
                }
                destination = blended;
            }
        }
        return;
    }
    // The default cursor has no guest bitmap. Draw a small outlined arrow.
    for (int row = std::max(y, top); row < std::min(y + 16, bottom); ++row) {
        const int tip = x + (row - y + 1) / 2;
        for (int col = std::max(x, left); col <= tip && col < right; ++col)
            frame[row * screen_width + col] = (col == x || col == tip || row == y + 15)
                ? black : 0xffffffff;
    }
}

void record_first_frame(int width, int height, int bpp)
{
    if (reported_frame)
        return;
    reported_frame = true;
    FILE *log = fopen("ux0:data/WormsArmageddon/presentation.log", "w");
    if (log) {
        fprintf(log, "first_frame width=%d height=%d bpp=%d\n", width, height, bpp);
        fclose(log);
    }
}
} // namespace

void host_present(const void *pixels, int width, int height, int bpp, const uint32_t *palette, int pitch)
{
    if (!pixels || width < 1 || height < 1 || width > 16384 || height > 16384 ||
            (bpp != 8 && bpp != 16 && bpp != 32) || pitch < width * (bpp / 8))
        return;
    if (!display_memory && !prepare_buffers())
        return;

    auto *target = reinterpret_cast<uint32_t *>(display_memory + back_buffer * frame_bytes);
    const auto *source = static_cast<const uint8_t *>(pixels);
    int output_width = width;
    int output_height = height;
    if (width > screen_width || height > screen_height) {
        if (width * screen_height > height * screen_width) {
            output_width = screen_width;
            output_height = std::max(1, height * screen_width / width);
        } else {
            output_height = screen_height;
            output_width = std::max(1, width * screen_height / height);
        }
    }
    std::fill_n(target, screen_width * screen_height, black);
    const int x_offset = (screen_width - output_width) / 2;
    const int y_offset = (screen_height - output_height) / 2;
    const int pixel_bytes = bpp / 8;
    const int step_x = (width << 16) / output_width;
    const int step_y = (height << 16) / output_height;
    for (int y = 0; y < output_height; ++y) {
        const auto *in = source + static_cast<size_t>((y * step_y) >> 16) * pitch;
        auto *out = target + (y + y_offset) * screen_width + x_offset;
        for (int x = 0; x < output_width; ++x) {
            const int source_x = (x * step_x) >> 16;
            out[x] = display_pixel(in + source_x * pixel_bytes, bpp, palette);
        }
    }
    int32_t cursor_x, cursor_y;
    if (vita_menu_cursor(&cursor_x, &cursor_y) && cursor_x >= 0 && cursor_y >= 0 &&
            cursor_x < width && cursor_y < height) {
        draw_menu_cursor(target, x_offset + cursor_x * output_width / width,
            y_offset + cursor_y * output_height / height,
            x_offset, y_offset, x_offset + output_width, y_offset + output_height);
    }
    const SceDisplayFrameBuf frame = {
        sizeof(SceDisplayFrameBuf), target, screen_width, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,
        screen_width, screen_height
    };
    if (sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME) == 0 &&
            sceDisplayWaitVblankStart() == 0) {
        back_buffer ^= 1;
        record_first_frame(width, height, bpp);
    }
}

void host_display_present_window(const uint32_t *pixels, int width, int height)
{
    if (width > 0 && width <= 16384)
        host_present(pixels, width, height, 32, nullptr, width * sizeof(uint32_t));
}
