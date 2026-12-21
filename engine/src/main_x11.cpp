// SPDX-License-Identifier: MPL-2.0
#include "world.hpp"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <stdexcept>
#include <thread>

using namespace artillery;

namespace {
constexpr int screen_width = world_width;
constexpr int screen_height = world_height + 72;
constexpr int offset_y = 72;
constexpr double pi = 3.14159265358979323846;

struct Palette {
    unsigned long sky, star, soil, rock, grass, water, panel, text, muted, accent;
    std::array<unsigned long, 6> teams;
};

class Desktop {
public:
    explicit Desktop(Config config) : config_(config), match_(config) {
        display_ = XOpenDisplay(nullptr);
        if (!display_) return;
        const int screen = DefaultScreen(display_);
        window_ = XCreateSimpleWindow(display_, RootWindow(display_, screen),
                                     0, 0, screen_width, screen_height,
                                     0, BlackPixel(display_, screen), BlackPixel(display_, screen));
        XStoreName(display_, window_, "Artillery Lab - Native Engine");
        XSizeHints hints{};
        hints.flags = PMinSize | PMaxSize;
        hints.min_width = hints.max_width = screen_width;
        hints.min_height = hints.max_height = screen_height;
        XSetWMNormalHints(display_, window_, &hints);
        XSelectInput(display_, window_, ExposureMask | KeyPressMask | KeyReleaseMask |
                                         StructureNotifyMask | FocusChangeMask);
        delete_window_ = XInternAtom(display_, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(display_, window_, &delete_window_, 1);
        Bool supported = False;
        XkbSetDetectableAutoRepeat(display_, True, &supported);
        gc_ = XCreateGC(display_, window_, 0, nullptr);
        const auto depth = DefaultDepth(display_, screen);
        frame_ = XCreatePixmap(display_, window_, screen_width, screen_height, depth);
        scene_ = XCreatePixmap(display_, window_, world_width, world_height, depth);
        palette_ = {color("#182b43"), color("#7fadc4"), color("#426957"), color("#243a3e"),
                    color("#9abc81"), color("#315976"), color("#10202f"), color("#f2f0e9"),
                    color("#a9c1cb"), color("#f4ce7c"),
                    {color("#ffc660"), color("#83c9ed"), color("#e7827a"),
                     color("#a2d694"), color("#c6a1ef"), color("#e5a2ce")}};
        XMapWindow(display_, window_);
    }

    ~Desktop() {
        if (!display_) return;
        XFreePixmap(display_, scene_);
        XFreePixmap(display_, frame_);
        XFreeGC(display_, gc_);
        XDestroyWindow(display_, window_);
        XCloseDisplay(display_);
    }

    bool ready() const { return display_ != nullptr; }
    int run(int frame_limit) {
        using clock = std::chrono::steady_clock;
        auto previous = clock::now();
        double accumulator = 0;
        int frames = 0;
        while (running_ && (!frame_limit || frames < frame_limit)) {
            events();
            if (!running_) break;
            const auto now = clock::now();
            accumulator += std::min(0.20, std::chrono::duration<double>(now - previous).count());
            previous = now;
            while (accumulator >= tick_seconds) {
                match_.step(input_);
                input_.jump = input_.switch_unit = input_.change_weapon = input_.release = false;
                accumulator -= tick_seconds;
            }
            draw();
            ++frames;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        std::cout << "PC frames=" << frames << " ticks=" << match_.tick()
                  << " state=" << std::hex << match_.state_hash() << std::dec << '\n';
        return 0;
    }

private:
    unsigned long color(const char* value) {
        XColor exact{}, pixel{};
        if (!XAllocNamedColor(display_, DefaultColormap(display_, DefaultScreen(display_)),
                              value, &pixel, &exact)) return WhitePixel(display_, DefaultScreen(display_));
        return pixel.pixel;
    }

    void rect(Drawable dst, unsigned long color, int x, int y, int w, int h) {
        XSetForeground(display_, gc_, color);
        XFillRectangle(display_, dst, gc_, x, y, static_cast<unsigned>(w), static_cast<unsigned>(h));
    }

    void circle(unsigned long color, int x, int y, int radius) {
        XSetForeground(display_, gc_, color);
        XFillArc(display_, frame_, gc_, x - radius, y - radius, radius * 2, radius * 2, 0, 360 * 64);
    }

    void text(unsigned long color, int x, int y, const std::string& message) {
        XSetForeground(display_, gc_, color);
        XDrawString(display_, frame_, gc_, x, y, message.c_str(), static_cast<int>(message.size()));
    }

    void refresh_scene() {
        rect(scene_, palette_.sky, 0, 0, world_width, world_height);
        // Own geometric backdrop; kept out of the simulation and regenerated only on edits.
        for (int i = 0; i < 70; ++i) {
            const int x = (i * 143 + 73) % world_width;
            const int y = (i * 89 + 31) % 230;
            rect(scene_, palette_.star, x, y, i % 8 ? 1 : 2, i % 8 ? 1 : 2);
        }
        const auto& terrain = match_.terrain();
        const auto& cells = terrain.cells();
        for (int y = 0; y < world_height; ++y) {
            int x = 0;
            while (x < world_width) {
                if (!cells[y * world_width + x]) {
                    ++x;
                    continue;
                }
                const int begin = x;
                const bool top = !terrain.solid(x, y - 1);
                while (++x < world_width && cells[y * world_width + x] &&
                       ((!terrain.solid(x, y - 1)) == top)) {}
                const auto color = top ? palette_.grass : (y > 455 ? palette_.rock : palette_.soil);
                rect(scene_, color, begin, y, x - begin, 1);
            }
        }
        rect(scene_, palette_.water, 0, world_height - 12, world_width, 12);
        scene_revision_ = terrain.revision();
    }

    void draw() {
        if (scene_revision_ != match_.terrain().revision()) refresh_scene();
        XCopyArea(display_, scene_, frame_, gc_, 0, 0, world_width, world_height, 0, offset_y);
        rect(frame_, palette_.panel, 0, 0, screen_width, offset_y);
        text(palette_.accent, 16, 20, "ARTILLERY LAB");
        const bool finished = match_.phase() == Phase::finished;
        std::string status;
        if (finished) {
            status = match_.winner() < 0 ? "Draw" : "Team " + std::to_string(match_.winner() + 1) + " wins";
            status += "  |  R: restart";
        } else {
            status = "Team " + std::to_string(match_.active_team() + 1) +
                (match_.is_ai_turn() ? " / CPU" : " / Player");
            status += "  |  " + std::to_string((match_.turn_ticks() + 59) / 60) + "s";
            status += "  |  Wind " + std::to_string(static_cast<int>(match_.wind()));
        }
        text(palette_.text, 230, 20, status);
        text(palette_.muted, 16, 45, "Arrows move/aim   J jump   Tab unit   W weapon   Space hold/release   R restart   Esc exit");
        const auto& units = match_.units();
        for (std::size_t i = 0; i < units.size(); ++i) {
            const auto& u = units[i];
            if (u.health <= 0) continue;
            const int x = static_cast<int>(std::lround(u.position.x));
            const int y = offset_y + static_cast<int>(std::lround(u.position.y));
            const auto team_color = palette_.teams[u.team];
            circle(palette_.panel, x, y, 12);
            circle(team_color, x, y, 9);
            rect(frame_, palette_.panel, x - 6, y - 2, 12, 4);
            rect(frame_, palette_.text, x + (u.facing > 0 ? 2 : -5), y - 1, 3, 2);
            rect(frame_, palette_.panel, x - 17, y - 25, 34, 4);
            rect(frame_, team_color, x - 16, y - 24, 32 * u.health / 100, 2);
            text(palette_.text, x - 8, y - 29, std::to_string(u.health));
            if (i == match_.active_unit() && match_.phase() == Phase::aiming) {
                const double a = u.angle * pi / 180.0;
                const int tx = x + static_cast<int>(std::cos(a) * 32 * u.facing);
                const int ty = y - static_cast<int>(std::sin(a) * 32);
                XSetForeground(display_, gc_, palette_.accent);
                XDrawLine(display_, frame_, gc_, x, y, tx, ty);
                circle(palette_.accent, tx, ty, 3);
            }
        }
        if (const auto& shot = match_.projectile()) {
            circle(palette_.accent, static_cast<int>(shot->position.x),
                   offset_y + static_cast<int>(shot->position.y), 4);
        }
        if (const auto& blast = match_.blast()) {
            const int radius = static_cast<int>(blast->radius * (19 - blast->ticks) / 18);
            circle(palette_.accent, static_cast<int>(blast->position.x),
                   offset_y + static_cast<int>(blast->position.y), std::max(1, radius));
        }
        text(palette_.text, 16, 64, match_.weapon() == Weapon::shell ? "Shell" : "Mortar");
        rect(frame_, palette_.rock, 85, 55, 160, 10);
        rect(frame_, palette_.accent, 85, 55, static_cast<int>(160 * match_.charge()), 10);
        if (finished) {
            rect(frame_, palette_.panel, 300, 200, 360, 80);
            text(palette_.accent, 325, 228, status);
            text(palette_.muted, 325, 250, "New terrain each restart");
        }
        XCopyArea(display_, frame_, window_, gc_, 0, 0, screen_width, screen_height, 0, 0);
        XFlush(display_);
    }

    void key(KeySym key, bool down) {
        switch (key) {
        case XK_Escape: if (down) running_ = false; break;
        case XK_r: case XK_R:
            if (down) {
                ++config_.seed;
                match_ = Match(config_);
                scene_revision_ = std::numeric_limits<std::uint64_t>::max();
                input_ = {};
                left_ = right_ = up_ = down_ = false;
            }
            break;
        case XK_Left: left_ = down; break;
        case XK_Right: right_ = down; break;
        case XK_Up: up_ = down; break;
        case XK_Down: down_ = down; break;
        case XK_j: case XK_J: if (down) input_.jump = true; break;
        case XK_Tab: if (down) input_.switch_unit = true; break;
        case XK_w: case XK_W: if (down) input_.change_weapon = true; break;
        case XK_space:
            if (!down && input_.charging) input_.release = true;
            input_.charging = down;
            break;
        default: break;
        }
        input_.move = static_cast<int>(right_) - static_cast<int>(left_);
        input_.aim = static_cast<int>(up_) - static_cast<int>(down_);
    }

    void events() {
        while (XPending(display_)) {
            XEvent event{};
            XNextEvent(display_, &event);
            if (event.type == ClientMessage && static_cast<Atom>(event.xclient.data.l[0]) == delete_window_)
                running_ = false;
            else if (event.type == KeyPress || event.type == KeyRelease) {
                const auto code = event.xkey.keycode;
                if (code >= key_down_.size()) continue;
                const bool down = event.type == KeyPress;
                if (key_down_[code] == down) continue;
                key_down_[code] = down;
                key(XLookupKeysym(&event.xkey, 0), down);
            } else if (event.type == FocusOut) {
                input_ = {};
                key_down_.fill(false);
                left_ = right_ = up_ = down_ = false;
            }
        }
    }

    Config config_;
    Match match_;
    Display* display_ = nullptr;
    Window window_{};
    GC gc_{};
    Pixmap frame_{};
    Pixmap scene_{};
    Atom delete_window_{};
    Palette palette_{};
    std::uint64_t scene_revision_ = std::numeric_limits<std::uint64_t>::max();
    Input input_{};
    std::array<bool, 256> key_down_{};
    bool running_ = true;
    bool left_ = false, right_ = false, up_ = false, down_ = false;
};
}

int main(int argc, char** argv) {
    try {
        Config config;
        int frames = 0;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--demo") config.ai_first_team = true;
            else if (arg == "--hotseat") config.ai_opponents = false;
            else if (arg == "--seed" && i + 1 < argc) config.seed = static_cast<std::uint32_t>(std::stoul(argv[++i]));
            else if (arg == "--teams" && i + 1 < argc) config.teams = std::stoi(argv[++i]);
            else if (arg == "--units" && i + 1 < argc) config.units_per_team = std::stoi(argv[++i]);
            else if (arg == "--frames" && i + 1 < argc) frames = std::stoi(argv[++i]);
            else {
                std::cerr << "Usage: artillery_pc [--demo|--hotseat] [--seed N] [--teams 2..6] [--units 1..4] [--frames N]\n";
                return 2;
            }
        }
        if (frames < 0) throw std::invalid_argument("frame limit must be nonnegative");
        Desktop desktop(config);
        if (!desktop.ready()) {
            std::cerr << "X11 display unavailable\n";
            return 1;
        }
        return desktop.run(frames);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
