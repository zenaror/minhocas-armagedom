// SPDX-License-Identifier: MPL-2.0
#include "world.hpp"
#include "sprites.hpp"
#include "replay_file.hpp"
#include "audio_pc.hpp"
#include "resources_pc.hpp"
#include "menu.hpp"
#include "controls.hpp"
#include "camera.hpp"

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
#include <cctype>
#include <cstring>
#include <map>
#include <iostream>
#include <limits>
#include <optional>
#include <filesystem>
#include <fstream>
#include <utility>
#include <string>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace artillery;

namespace {
// Worm pictures are drawn at GOG's pixel size: the idle sprite is 22x27 opaque px there (frame 42x43), and
// its label is about 36 px wide, so the worm reads at about 0.6 of the label. The old 0.62 shrink made it 14x17.
constexpr double unit_picture_scale = 1.0;
constexpr int screen_width = world_width;
constexpr int screen_height = world_height;   // no text strip above the map: the picture is the playfield, like the reference
constexpr int offset_y = 0;
constexpr double pi = 3.14159265358979323846;
constexpr std::size_t menu_visible = 7;  // rows that fit above the footer; longer pages scroll with the focus
constexpr int menu_left = 120, menu_top = 148, menu_width = 720, menu_row = 52;

struct Palette {
    unsigned long sky, star, soil, rock, grass, water, panel, text, muted, accent;
    std::array<unsigned long, 6> teams;
    unsigned long soil_dark = 0, soil_light = 0, edge = 0;   // render-only terrain shading
};

class Desktop {
public:
    Desktop(Config config, std::optional<Replay> tape, bool playback, std::string record_path, bool sound, ResourcePack resources, bool menu_enabled, std::string session_dir, std::vector<std::uint8_t> custom_map = {})
        : config_(custom_map.empty() ? config : [&] { config.arena = Arena::custom; return config; }()),
          custom_map_(std::move(custom_map)), match_(make_match()), tape_(std::move(tape)), record_path_(std::move(record_path)), audio_(sound),
          menu_(static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count())),
          menu_enabled_(menu_enabled), in_menu_(menu_enabled), session_dir_(std::move(session_dir)) {
        for (std::size_t i = 0; i < resources.sounds.size(); ++i) {
            if (resources.sounds[i].empty()) continue;
            audio_.replace_effect(static_cast<EventKind>(i), std::move(resources.sounds[i]));
            ++external_sounds_;
        }
        for (auto& [name, samples] : resources.cue_sounds) {
            const int id = audio_.add_cue(std::move(samples));
            (name == "step" ? cue_step_ : name == "tick" ? cue_tick_ : cue_select_) = id;
            ++external_sounds_;
        }
        for (auto& [key, samples] : resources.weapon_sounds) {   // `<event>.<weapon>`: sounds that belong to one weapon
            const auto dot = key.find('.');
            const std::string event = key.substr(0, dot), name = key.substr(dot + 1);
            static const char* const events[] = {"launch", "bounce", "split", "explosion", "damage"};
            int kind = -1;
            for (int e = 0; e < 5; ++e) if (event == events[e]) kind = e;   // matches the first five EventKind values
            for (int w = 0; w <= static_cast<int>(Weapon::magicbullet) && kind >= 0; ++w) {
                std::string weapon_key = weapon_name(static_cast<Weapon>(w));
                for (auto& c : weapon_key) c = c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (weapon_key != name) continue;
                audio_.replace_weapon_effect(static_cast<EventKind>(kind), static_cast<Weapon>(w), samples);
                ++external_sounds_;
            }
        }
        if (resources.sprites) {
            sprites_ = SpriteSet::from_atlas(*resources.sprites);
            external_sprites_ = true;
        }
        if (resources.music) {
            music_ = resources.music;
            audio_.set_music(music_);
            external_music_ = true;
        }
        if (playback) player_.emplace(*tape_);
        else if (tape_) match_ = tape_->restore();
        else if (!record_path_.empty()) { tape_.emplace(config_); tape_->set_map(custom_map_); }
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
                                         StructureNotifyMask | FocusChangeMask | ButtonPressMask |
                                         ButtonReleaseMask | PointerMotionMask);
        delete_window_ = XInternAtom(display_, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(display_, window_, &delete_window_, 1);
        Bool supported = False;
        XkbSetDetectableAutoRepeat(display_, True, &supported);
        gc_ = XCreateGC(display_, window_, 0, nullptr);
        default_font_ = XLoadQueryFont(display_, "fixed");
        if (default_font_) XSetFont(display_, gc_, default_font_->fid);
        menu_font_ = XLoadQueryFont(display_, "9x15bold");
        title_font_ = XLoadQueryFont(display_, "12x24");
        const auto depth = DefaultDepth(display_, screen);
        frame_ = XCreatePixmap(display_, window_, screen_width, screen_height, depth);
        scene_ = XCreatePixmap(display_, window_, world_width, world_height, depth);
        palette_ = {color("#182b43"), color("#7fadc4"), color("#426957"), color("#243a3e"),
                    color("#9abc81"), color("#315976"), color("#10202f"), color("#f2f0e9"),
                    color("#a9c1cb"), color("#f4ce7c"),
                    {color("#ffc660"), color("#83c9ed"), color("#e7827a"),
                     color("#a2d694"), color("#c6a1ef"), color("#e5a2ce")}};
        shades_ = {color("#b27a2c"), color("#3f84a8"), color("#a8443d"), color("#5d9a4e"), color("#7c5ab0"), color("#a95b8c")};
        black_ = color("#000000"); white_ = color("#f4f4f4"); red_ = color("#d83a3a");
        if (resources.background) prepare_background(*resources.background, resources.background_mode);
        if (!resources.unit_frames.empty() || !resources.blast_frames.empty() || !resources.walk_frames.empty())
            prepare_full_sprites(resources.unit_frames, resources.blast_frames, resources.walk_frames, resources.air_frames);
        for (const auto& [name, image] : resources.menu_images) menu_tiles_[name] = make_tile(scaled_copy(image, 74, 46));
        for (const auto& frame : resources.smoke_frames) full_smoke_.push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.barrel_frames) full_barrel_.push_back(make_full(frame, 0.62, false));
        for (int c = 0; c < 3; ++c)
            if (!resources.cloud_frames[c].empty()) full_cloud_[c].push_back(make_full(resources.cloud_frames[c].front(), 0.5, false));
        for (int t = 0; t < 6; ++t)
            if (resources.flags[t]) full_flag_[t].push_back(make_full(*resources.flags[t], std::min(1.0, 18.0 / resources.flags[t]->width), false));
        for (int t = 0; t < 6; ++t)
            for (const auto& frame : resources.arrow_frames[t]) full_arrow_[t].push_back(make_full(frame, 0.62, false));
        for (const auto& frame : resources.mine_frames) full_mine_.push_back(make_full(frame, 0.62, false));
        for (const auto& frame : resources.mine_on_frames) full_mine_on_.push_back(make_full(frame, 0.62, false));
        if (resources.soil) prepare_soil(*resources.soil);
        if (resources.grass) grass_tile_ = make_tile(*resources.grass);
        if (resources.grass_under) under_tile_ = make_tile(*resources.grass_under);
        prepare_shot_sprites(resources.shot_frames, full_shot_);
        prepare_shot_sprites(resources.hold_frames, full_hold_, true);
        for (int facing = 0; facing < 2; ++facing)
            for (const auto& frame : resources.unit_up_frames) full_unit_up_[facing].push_back(make_full(frame, unit_picture_scale, facing > 0));
        XMapWindow(display_, window_);
    }

    ~Desktop() {
        if (!display_) return;
        if (background_) XFreePixmap(display_, background_);
        if (soil_tile_) XFreePixmap(display_, soil_tile_);
        if (grass_tile_) XFreePixmap(display_, grass_tile_);
        if (under_tile_) XFreePixmap(display_, under_tile_);
        if (verify_) XFreePixmap(display_, verify_);
        XFreePixmap(display_, scene_);
        XFreePixmap(display_, frame_);
        if (title_font_) XFreeFont(display_, title_font_);
        if (menu_font_) XFreeFont(display_, menu_font_);
        if (default_font_) XFreeFont(display_, default_font_);
        XFreeGC(display_, gc_);
        XDestroyWindow(display_, window_);
        XCloseDisplay(display_);
    }

    bool ready() const { return display_ != nullptr; }
    // The visible part of the world in a match; smaller than the world pans.
    void set_view(int width, int height) {
        view_width_ = std::clamp(width, 160, world_width);
        view_height_ = std::clamp(height, 120, world_height);
        camera_.resize(view_width_, view_height_);
        camera_.snap();
    }
    int run(int frame_limit) {
        using clock = std::chrono::steady_clock;
        auto previous = clock::now();
        double accumulator = 0;
        refresh_replays();
        load_campaign();
        int frames = 0;
        while (running_ && (!frame_limit || frames < frame_limit)) {
            events();
            if (!running_) break;
            const auto now = clock::now();
            accumulator += std::min(0.20, std::chrono::duration<double>(now - previous).count());
            previous = now;
            poll_controls();
            while (accumulator >= tick_seconds) {
                Input tick_input = consume_input(input_);
                if (weapon_queue_ > 0 && !in_menu_ && !player_ && visible_match().phase() == Phase::aiming &&
                    !visible_match().is_ai_turn()) {
                    tick_input.change_weapon = true;  // arsenal choice replayed as ordinary weapon cycling
                    --weapon_queue_;
                }
                if (air_target_pending_ && !in_menu_ && !player_ && visible_match().phase() == Phase::aiming &&
                    weapon_needs_target(visible_match().weapon()) && !visible_match().is_ai_turn()) {
                    tick_input.has_target = true;  // click = pick the point and call the strike
                    tick_input.target_x = air_target_x_;
                    tick_input.target_y = air_target_y_;
                    tick_input.release = true;
                }
                air_target_pending_ = false;
                if (!in_menu_ && !player_ && visible_match().phase() == Phase::projectile &&
                    weapon_steered(visible_match().weapon()) && visible_match().config().rules_version >= 8) {
                    const int view_left = (screen_width - view_width_) / 2;  // steer toward the pointer
                    tick_input.has_target = true;
                    tick_input.target_x = mouse_x_ - view_left + static_cast<int>(std::lround(camera_.origin().x));
                    tick_input.target_y = mouse_y_ - offset_y + static_cast<int>(std::lround(camera_.origin().y));
                }
                if (in_menu_) {
                    audio_.tick({});
                } else {
                    const int before = visible_match().tick();
                    if (player_) player_->advance();
                    else if (!record_path_.empty()) tape_->advance(match_, tick_input);
                    else match_.step(tick_input);
                    record_campaign_result();
                    const auto& after = visible_match();
                    if (after.tick() != before && menu_.effects_enabled() && !player_) play_cues(after);
                    if (after.tick() != before) audio_.tick(menu_.effects_enabled() ? after.events() : std::vector<Event>{});
                    else audio_.tick({});
                }
                accumulator -= tick_seconds;
            }
            draw();
            ++frames;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        if (!record_path_.empty()) save_replay_file(record_path_, *tape_, match_, record_replaces_);
        const auto& match = visible_match();
        std::cout << "PC frames=" << frames << " ticks=" << match.tick()
                  << " state=" << std::hex << match.state_hash() << std::dec;
        if (player_) std::cout << " replay=" << (player_->finished() ? "verified" : "partial");
        if (!record_path_.empty()) std::cout << " saved=" << record_path_;
        std::cout << " audio=" << (audio_.enabled() ? "on" : "off")
                  << " blocks=" << audio_.blocks() << " drops=" << audio_.drops()
                  << " external_sounds=" << external_sounds_ << " external_music=" << external_music_ << " external_sprites=" << external_sprites_ << " music_underruns=" << audio_.music_underruns()
                  << " external_background=" << (background_ != 0)
                  << " scene_refreshes=" << scene_refreshes_ << " scene_pixels=" << scene_pixels_;
        if (verify_scene_) std::cout << " scene_mismatch_rows=" << scene_mismatch_rows_;
        std::cout << '\n';
        return 0;
    }

private:
    const Match& visible_match() const { return player_ ? player_->match() : match_; }

    unsigned long color(const char* value) {
        XColor exact{}, pixel{};
        if (!XAllocNamedColor(display_, DefaultColormap(display_, DefaultScreen(display_)),
                              value, &pixel, &exact)) return WhitePixel(display_, DefaultScreen(display_));
        return pixel.pixel;
    }

    // Brightness-scaled copy of a #rrggbb theme colour (render only).
    unsigned long scaled_color(const char* hex, double factor) {
        unsigned value = static_cast<unsigned>(std::strtoul(hex + 1, nullptr, 16));
        const auto channel = [&](int shift) {
            return std::min(255, static_cast<int>(((value >> shift) & 255) * factor));
        };
        char text[8];
        std::snprintf(text, sizeof text, "#%02x%02x%02x", channel(16), channel(8), channel(0));
        return color(text);
    }

    void rect(Drawable dst, unsigned long color, int x, int y, int w, int h) {
        XSetForeground(display_, gc_, color);
        XFillRectangle(display_, dst, gc_, x, y, static_cast<unsigned>(w), static_cast<unsigned>(h));
    }

    // Paints a sprite with its roles mapped to colours; runs become rectangles.
    void sprite(const Sprite& s, int x, int y, unsigned long team, unsigned long shade, int scale = 1) {
        const unsigned long roles[7] = {0, palette_.panel, team, shade, palette_.text, palette_.sky, palette_.muted};
        std::vector<XRectangle> runs[7];
        for (int row = 0; row < s.height; ++row) {
            for (int col = 0; col < s.width;) {
                const auto role = static_cast<int>(s.at(col, row));
                int end = col + 1;
                while (end < s.width && static_cast<int>(s.at(end, row)) == role) ++end;
                if (role) runs[role].push_back({static_cast<short>(x + (col - s.anchor_x) * scale),
                                                static_cast<short>(y + (row - s.anchor_y) * scale),
                                                static_cast<unsigned short>((end - col) * scale),
                                                static_cast<unsigned short>(scale)});
                col = end;
            }
        }
        for (int role = 1; role < 7; ++role) {
            if (runs[role].empty()) continue;
            XSetForeground(display_, gc_, roles[role]);
            XFillRectangles(display_, frame_, gc_, runs[role].data(), static_cast<int>(runs[role].size()));
        }
    }

    void circle(unsigned long color, int x, int y, int radius) {
        XSetForeground(display_, gc_, color);
        XFillArc(display_, frame_, gc_, x - radius, y - radius, radius * 2, radius * 2, 0, 360 * 64);
    }

    // Menu rows have a fixed width: a description that does not fit ends with "..." inside the row.
    std::string fit_row_text(std::string message, int max_px) const {
        if (!menu_font_) return message;
        const auto width = [&](const std::string& s) {
            return XTextWidth(menu_font_, s.c_str(), static_cast<int>(s.size()));
        };
        if (width(message) <= max_px) return message;
        while (message.size() > 3 && width(message + "...") > max_px) message.pop_back();
        return message + "...";
    }

    void text(unsigned long color, int x, int y, const std::string& message) {
        XSetForeground(display_, gc_, color);
        XDrawString(display_, frame_, gc_, x, y, message.c_str(), static_cast<int>(message.size()));
    }

    static unsigned long visual_channel(std::uint8_t value, unsigned long mask) {
        if (!mask) return 0;
        unsigned shift = 0;
        while (!(mask & 1ul)) { mask >>= 1; ++shift; }
        return static_cast<unsigned long>((static_cast<std::uint64_t>(value) * mask + 127) / 255) << shift;
    }

    // Optional full-colour unit pictures from a local sprite container: scaled to the world grid,
    // mirrored by facing, stored as per-colour runs (render only; the simulation never sees them).
    struct ColorRuns { unsigned long color; std::vector<XRectangle> rects; };
    struct FullSprite { int width = 0, height = 0; std::vector<ColorRuns> groups; };
    FullSprite make_full(const Image& source, double factor, bool mirror) {
        Visual* visual = DefaultVisual(display_, DefaultScreen(display_));
        FullSprite out;
        out.width = std::max(1, static_cast<int>(std::lround(source.width * factor)));
        out.height = std::max(1, static_cast<int>(std::lround(source.height * factor)));
        std::map<unsigned long, std::vector<XRectangle>> by_color;
        for (int y = 0; y < out.height; ++y) {
            const auto sy = std::min<unsigned>(source.height - 1, static_cast<unsigned>(y / factor));
            int run_start = -1;
            unsigned long run_color = 0;
            auto flush = [&](int end) {
                if (run_start >= 0)
                    by_color[run_color].push_back({static_cast<short>(run_start), static_cast<short>(y),
                                                   static_cast<unsigned short>(end - run_start), 1});
                run_start = -1;
            };
            for (int x = 0; x < out.width; ++x) {
                auto sx = std::min<unsigned>(source.width - 1, static_cast<unsigned>(x / factor));
                if (mirror) sx = source.width - 1 - sx;  // the stored pictures look left
                const auto pixel = source.pixels[static_cast<std::size_t>(sy) * source.width + sx];
                if (pixel.alpha < 128) { flush(x); continue; }
                const auto packed = visual_channel(pixel.red, visual->red_mask) |
                                    visual_channel(pixel.green, visual->green_mask) |
                                    visual_channel(pixel.blue, visual->blue_mask);
                if (run_start >= 0 && packed != run_color) flush(x);
                if (run_start < 0) { run_start = x; run_color = packed; }
            }
            flush(out.width);
        }
        for (auto& entry : by_color) out.groups.push_back({entry.first, std::move(entry.second)});
        return out;
    }

    void prepare_full_sprites(const std::vector<Image>& units, const std::vector<Image>& blasts,
                              const std::vector<Image>& walk, const std::vector<Image>& air) {
        Visual* visual = DefaultVisual(display_, DefaultScreen(display_));
        if (!(visual->red_mask && visual->green_mask && visual->blue_mask))
            throw std::runtime_error("external images require a TrueColor X11 visual");
        if (!units.empty()) {
            for (int facing = 0; facing < 2; ++facing)
                for (int blink = 0; blink < 2; ++blink)
                    full_unit_[facing][blink] =
                        make_full(units[std::min<std::size_t>(static_cast<std::size_t>(blink), units.size() - 1)], unit_picture_scale, facing > 0);
            full_unit_ready_ = true;
        }
        for (const auto& frame : blasts) full_blast_.push_back(make_full(frame, 1.0, false));
        for (int facing = 0; facing < 2; ++facing) {
            for (const auto& frame : walk) full_walk_[facing].push_back(make_full(frame, unit_picture_scale, facing > 0));
            for (const auto& frame : air) full_air_[facing].push_back(make_full(frame, unit_picture_scale, facing > 0));
        }
        if (!units.empty() || !blasts.empty()) external_sprites_ = true;
    }

    // Optional terrain texture (render only): the picture becomes a tile that fills soil regions.
    void prepare_soil(const Image& source) { soil_tile_ = make_tile(source); }
    // Nearest-neighbour reduction used for the small menu pictures.
    static Image scaled_copy(const Image& source, unsigned width, unsigned height) {
        Image out;
        out.width = width; out.height = height; out.pixels.resize(static_cast<std::size_t>(width) * height);
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x)
                out.pixels[static_cast<std::size_t>(y) * width + x] =
                    source.pixels[static_cast<std::size_t>(y * source.height / height) * source.width + x * source.width / width];
        return out;
    }
    Pixmap make_tile(const Image& source) {
        const int screen = DefaultScreen(display_);
        const auto depth = DefaultDepth(display_, screen);
        Visual* visual = DefaultVisual(display_, screen);
        if (!(visual->red_mask && visual->green_mask && visual->blue_mask))
            throw std::runtime_error("external images require a TrueColor X11 visual");
        XImage* image = XCreateImage(display_, visual, depth, ZPixmap, 0, nullptr, source.width, source.height, 32, 0);
        if (!image) throw std::runtime_error("cannot create X11 soil image");
        image->data = static_cast<char*>(std::calloc(source.height, image->bytes_per_line));
        if (!image->data) { XDestroyImage(image); throw std::runtime_error("cannot allocate X11 soil image"); }
        for (unsigned y = 0; y < source.height; ++y)
            for (unsigned x = 0; x < source.width; ++x) {
                const auto p = source.pixels[static_cast<std::size_t>(y) * source.width + x];
                XPutPixel(image, x, y, visual_channel(p.red, visual->red_mask) | visual_channel(p.green, visual->green_mask) |
                                       visual_channel(p.blue, visual->blue_mask));
            }
        const Pixmap tile = XCreatePixmap(display_, window_, source.width, source.height, depth);
        XPutImage(display_, tile, gc_, image, 0, 0, 0, 0, source.width, source.height);
        XDestroyImage(image);
        return tile;
        external_sprites_ = true;
    }

    void prepare_shot_sprites(const std::map<std::string, std::vector<Image>>& shots, std::vector<FullSprite> (&out)[80],
                              bool mirrored = false) {
        for (int w = 0; w <= static_cast<int>(Weapon::magicbullet); ++w) {
            std::string key = weapon_name(static_cast<Weapon>(w));
            for (auto& c : key) c = c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const auto found = shots.find(key);
            if (found == shots.end()) continue;
            for (int facing = 0; facing < (mirrored ? 2 : 1); ++facing)
                for (const auto& frame : found->second)
                    (mirrored ? out[w] : out[w]).push_back(make_full(frame, 0.62, mirrored && facing == 1));
            external_sprites_ = true;
        }
    }

    // Draws per-colour runs centred on (x, y), scaled by `scale` (render only).
    void draw_full(const FullSprite& s, int x, int y, double scale) {
        std::vector<XRectangle> moved;
        for (const auto& group : s.groups) {
            moved.clear();
            for (const auto& r : group.rects)
                moved.push_back({static_cast<short>(x + std::lround((r.x - s.width / 2.0) * scale)),
                                 static_cast<short>(y + std::lround((r.y - s.height / 2.0) * scale)),
                                 static_cast<unsigned short>(std::max(1l, std::lround(r.width * scale))),
                                 static_cast<unsigned short>(std::max(1l, std::lround(r.height * scale)))});
            XSetForeground(display_, gc_, group.color);
            XFillRectangles(display_, frame_, gc_, moved.data(), static_cast<int>(moved.size()));
        }
    }

    void full_unit(int facing, int blink, int x, int y) { draw_full(full_unit_[facing > 0][blink ? 1 : 0], x, y, 1.0); }

    void prepare_background(const Image& source, BackgroundMode mode) {
        const int screen = DefaultScreen(display_);
        const auto depth = DefaultDepth(display_, screen);
        Visual* visual = DefaultVisual(display_, screen);
        if (!(visual->red_mask && visual->green_mask && visual->blue_mask))
            throw std::runtime_error("external images require a TrueColor X11 visual");
        XImage* image = XCreateImage(display_, visual, depth, ZPixmap, 0, nullptr,
                                     world_width, world_height, 32, 0);
        if (!image) throw std::runtime_error("cannot create X11 background image");
        image->data = static_cast<char*>(std::calloc(world_height, image->bytes_per_line));
        if (!image->data) {
            XDestroyImage(image);
            throw std::runtime_error("cannot allocate X11 background image");
        }
        const double scale = std::max(world_width / static_cast<double>(source.width),
                                      world_height / static_cast<double>(source.height));
        const double crop_x = (source.width - world_width / scale) / 2;
        const double crop_y = (source.height - world_height / scale) / 2;
        for (unsigned y = 0; y < world_height; ++y) {
            for (unsigned x = 0; x < world_width; ++x) {
                const auto sx = mode == BackgroundMode::tile ? x % source.width :
                    std::min(source.width - 1, static_cast<unsigned>(std::max(0.0, crop_x + x / scale)));
                const auto sy = mode == BackgroundMode::tile ? y % source.height :
                    std::min(source.height - 1, static_cast<unsigned>(std::max(0.0, crop_y + y / scale)));
                const auto pixel = source.pixels[static_cast<std::size_t>(sy) * source.width + sx];
                const auto packed = visual_channel(pixel.red, visual->red_mask) |
                                    visual_channel(pixel.green, visual->green_mask) |
                                    visual_channel(pixel.blue, visual->blue_mask);
                XPutPixel(image, x, y, packed);
            }
        }
        background_ = XCreatePixmap(display_, window_, world_width, world_height, depth);
        XPutImage(display_, background_, gc_, image, 0, 0, 0, 0, world_width, world_height);
        XDestroyImage(image);
    }

    // Paint the world image into dst, limited to r. The terrain is drawn as
    // runs; "top" cells (open above) get the grass colour.
    // Original colour themes (sky, ground, rock, grass) picked from the map seed.
    void apply_theme(std::uint32_t seed) {
        static const char* themes[4][4] = {{"#182b43", "#426957", "#243a3e", "#9abc81"},   // meadow night
                                           {"#3b2a4d", "#8a5a44", "#4a2f35", "#d6a35c"},   // dusk canyon
                                           {"#10343f", "#3f7f86", "#1f4a55", "#8fd6cf"},   // glacier
                                           {"#2c1b1b", "#7a3b2e", "#3d1d1d", "#e0894a"}};  // ember
        const auto* t = themes[seed % 4];
        palette_.sky = color(t[0]); palette_.soil = color(t[1]);
        palette_.rock = color(t[2]); palette_.grass = color(t[3]);
        palette_.soil_dark = scaled_color(t[1], 0.84); palette_.soil_light = scaled_color(t[1], 1.12);
        palette_.edge = scaled_color(t[2], 0.6);
    }

    void render_scene(Drawable dst, Rect r) {
        const auto& match = visible_match();
        apply_theme(match.config().seed);
        const int x0 = std::max(0, r.x), x1 = std::min(world_width, r.x + r.w);
        const int y0 = std::max(0, r.y), y1 = std::min(world_height, r.y + r.h);
        if (x0 >= x1 || y0 >= y1) return;
        if (background_) {
            XCopyArea(display_, background_, dst, gc_, x0, y0, x1 - x0, y1 - y0, x0, y0);
        } else {
            rect(dst, palette_.sky, x0, y0, x1 - x0, y1 - y0);
            for (int i = 0; i < 70; ++i) {
                const int x = (i * 143 + 73) % world_width;
                const int y = (i * 89 + 31) % 230;
                const int size = i % 8 ? 1 : 2;
                if (x + size > x0 && x < x1 && y + size > y0 && y < y1) {
                    // clip the star to the repainted region
                    const int sx = std::max(x, x0), sy = std::max(y, y0);
                    rect(dst, palette_.star, sx, sy, std::min(x + size, x1) - sx, std::min(y + size, y1) - sy);
                }
            }
        }
        const auto& terrain = match.terrain();
        const auto& cells = terrain.cells();
        for (int y = y0; y < y1; ++y) {
            int x = x0;
            while (x < x1) {
                if (!cells[y * world_width + x]) {
                    ++x;
                    continue;
                }
                const int begin = x;
                // Exposed surface: a 3 px grass cap on top, a dark outline on undersides and sides; below it the soil
                // gets soft diagonal bands so large masses do not read as one flat colour.
                const auto band = [&](int px) { return ((y + px / 28) / 9) % 3; };
                const int cap_depth = grass_tile_ ? 8 : 3;
                const auto cap = [&](int px) {
                    for (int d = 1; d <= cap_depth; ++d) if (!terrain.solid(px, y - d)) return true;
                    return false;
                };
                const int under_depth = under_tile_ ? 8 : 1;
                const auto rim = [&](int px) {
                    for (int d = 1; d <= under_depth; ++d) if (!terrain.solid(px, y + d)) return true;
                    return !terrain.solid(px - 1, y) || !terrain.solid(px + 1, y);
                };
                const auto bottom = [&](int px) { int by = y + 1; while (by < y + 9 && terrain.solid(px, by)) ++by; return by; };
                const int kind0 = cap(x) ? 1 : (rim(x) ? 2 : 3 + band(x));
                while (++x < x1 && cells[y * world_width + x] &&
                       (cap(x) ? 1 : (rim(x) ? 2 : 3 + band(x))) == kind0) {}
                unsigned long fill = palette_.soil;
                if (kind0 == 1) fill = palette_.grass;
                else if (kind0 == 2) fill = palette_.edge;
                else if (y > 455) fill = palette_.rock;
                else fill = kind0 == 3 ? palette_.soil : (kind0 == 4 ? palette_.soil_dark : palette_.soil_light);
                if (under_tile_ && kind0 == 2 && bottom(begin) <= y + 8) {
                    XSetTile(display_, gc_, under_tile_);
                    XSetFillStyle(display_, gc_, FillTiled);
                    XSetTSOrigin(display_, gc_, 0, bottom(begin) - 8);
                    XFillRectangle(display_, dst, gc_, begin, y, x - begin, 1);
                    XSetFillStyle(display_, gc_, FillSolid);
                } else if (grass_tile_ && kind0 == 1) {
                    XSetTile(display_, gc_, grass_tile_);
                    XSetFillStyle(display_, gc_, FillTiled);
                    XSetTSOrigin(display_, gc_, 0, terrain.surface(begin));
                    XFillRectangle(display_, dst, gc_, begin, y, x - begin, 1);
                    XSetFillStyle(display_, gc_, FillSolid);
                } else if (soil_tile_ && kind0 >= 3 && y <= 455) {
                    XSetTile(display_, gc_, soil_tile_);
                    XSetFillStyle(display_, gc_, FillTiled);
                    XSetTSOrigin(display_, gc_, 0, 0);
                    XFillRectangle(display_, dst, gc_, begin, y, x - begin, 1);
                    XSetFillStyle(display_, gc_, FillSolid);
                } else {
                    rect(dst, fill, begin, y, x - begin, 1);
                }
            }
        }
        // Seeded scenery (render only): small crystals and rocks standing on the surface.
        std::uint32_t prop_state = match.config().seed * 2654435761u + 17u;
        for (int i = 0; i < 18; ++i) {
            prop_state = prop_state * 1664525u + 1013904223u;
            const int px = static_cast<int>((prop_state >> 8) % world_width);
            prop_state = prop_state * 1664525u + 1013904223u;
            const int height = 5 + static_cast<int>((prop_state >> 12) % 9);
            const bool crystal = (prop_state >> 4) % 2 == 0;
            const int base = terrain.surface(px);
            if (base <= 20 || base >= world_height - 14) continue;
            for (int row = 0; row < height; ++row) {
                const int half = crystal ? (height - row) / 3 : std::min(row + 1, 4);
                const int py = base - 1 - row;
                const int left = std::max(x0, px - half), right = std::min(x1, px + half + 1);
                if (py < y0 || py >= y1 || left >= right) continue;
                rect(dst, crystal ? palette_.star : palette_.rock, left, py, right - left, 1);
            }
        }
        const int water_top = std::max(y0, world_height - 12);
        if (water_top < y1) rect(dst, palette_.water, x0, water_top, x1 - x0, y1 - water_top);
    }

    // Repaint only what the last blasts changed (plus a one pixel margin for
    // the grass edge), or everything when the scene is new.
    void refresh_scene() {
        const auto& terrain = visible_match().terrain();
        Rect area{0, 0, world_width, world_height};
        const Rect dirty = terrain.dirty_rect();
        const bool partial = scene_revision_ != std::numeric_limits<std::uint64_t>::max() && !dirty.empty();
        if (partial) area = {dirty.x - 4, dirty.y - 4, dirty.w + 8, dirty.h + 8};  // shading looks 3 px around
        render_scene(scene_, area);
        terrain.clear_dirty();
        scene_revision_ = terrain.revision();
        ++scene_refreshes_;
        if (partial) scene_pixels_ += static_cast<std::uint64_t>(area.w) * area.h;
        else scene_pixels_ += static_cast<std::uint64_t>(world_width) * world_height;
        if (verify_scene_ && partial) verify_scene();
    }

    // ARTILLERY_VERIFY_SCENE=1: compare the incremental image with a full repaint.
    void verify_scene() {
        if (!verify_) verify_ = XCreatePixmap(display_, window_, world_width, world_height,
                                              DefaultDepth(display_, DefaultScreen(display_)));
        render_scene(verify_, {0, 0, world_width, world_height});
        XImage* a = XGetImage(display_, scene_, 0, 0, world_width, world_height, AllPlanes, ZPixmap);
        XImage* b = XGetImage(display_, verify_, 0, 0, world_width, world_height, AllPlanes, ZPixmap);
        if (a && b) {
            for (int y = 0; y < world_height; ++y)
                if (std::memcmp(a->data + y * a->bytes_per_line, b->data + y * b->bytes_per_line,
                                static_cast<std::size_t>(world_width) * (a->bits_per_pixel / 8)) != 0)
                    ++scene_mismatch_rows_;
        }
        if (a) XDestroyImage(a);
        if (b) XDestroyImage(b);
    }

    void draw_menu() {
        rect(frame_, palette_.sky, 0, 0, screen_width, screen_height);
        rect(frame_, palette_.panel, 0, 0, screen_width, 114);
        rect(frame_, palette_.accent, menu_left, 110, menu_width, 3);
        if (title_font_) XSetFont(display_, gc_, title_font_->fid);
        text(palette_.text, menu_left, 47, "ARTILLERY LAB");
        if (menu_font_) XSetFont(display_, gc_, menu_font_->fid);
        const char* section = menu_.page() == MenuPage::home ? "Select your deployment" :
                              (menu_.page() == MenuPage::custom ? "Configure the match" : (menu_.page() == MenuPage::replays ? "Watch a recorded match" : (menu_.page() == MenuPage::options ? "Adjust sound" : (menu_.page() == MenuPage::campaign ? "Campaign missions" : "Choose a challenge"))));
        text(palette_.muted, menu_left, 80, section);
        const auto& entries = menu_.entries();
        const std::size_t first = menu_first_row();
        for (std::size_t i = first; i < entries.size() && i < first + menu_visible; ++i) {
            const int y = menu_top + static_cast<int>(i - first) * menu_row;
            const bool selected = i == menu_.focused();
            rect(frame_, selected ? palette_.soil : palette_.panel, menu_left, y, menu_width, menu_row - 6);
            if (selected) rect(frame_, palette_.accent, menu_left, y, 5, menu_row - 6);
            int label_x = menu_left + 18;
            if (menu_.page() == MenuPage::home) {
                const char* key = entries[i].label == "Quick skirmish" ? "singleplayer" :
                                  entries[i].label == "Custom match" ? "multiplayer" :
                                  entries[i].label == "Options" ? "options" : nullptr;
                const auto tile = key ? menu_tiles_.find(key) : menu_tiles_.end();
                if (tile != menu_tiles_.end()) XCopyArea(display_, tile->second, frame_, gc_, 0, 0, 74, 46, menu_left + 8, y);
                label_x = menu_left + 96;
            }
            text(selected ? palette_.accent : palette_.text, label_x, y + 29, entries[i].label);
            if (entries[i].adjustable) {
                text(palette_.muted, menu_left + menu_width - 300, y + 29, "<");
                text(palette_.text, menu_left + menu_width - 272, y + 29, fit_row_text(entries[i].detail, menu_width - 272 - 12));
                text(palette_.muted, menu_left + menu_width - 35, y + 29, ">");
            } else {
                text(palette_.muted, menu_left + 282, y + 29, fit_row_text(entries[i].detail, menu_width - 282 - 4));
            }
        }
        text(palette_.muted, menu_left, screen_height - 10, "Arrows navigate / adjust    Enter select    Esc back    Click a row");
        if (default_font_) XSetFont(display_, gc_, default_font_->fid);
        XCopyArea(display_, frame_, window_, gc_, 0, 0, screen_width, screen_height, 0, 0);
        XFlush(display_);
    }

    std::size_t menu_first_row() const {
        const std::size_t count = menu_.entries().size();
        if (count <= menu_visible) return 0;
        return std::min(menu_.focused() >= menu_visible ? menu_.focused() - menu_visible + 1 : std::size_t{0}, count - menu_visible);
    }

    // Sounds the original game plays that the simulation does not publish: footsteps, the clock's last ticks and
    // the select cue at a turn change. Derived from visible state only (audio side, never feeds back).
    void play_cues(const Match& match) {
        if (match.phase() == Phase::finished) return;
        const auto& units = match.units();
        const auto active = match.active_unit();
        if (cue_unit_ != active || cue_team_ != match.active_team()) {
            cue_unit_ = active; cue_team_ = match.active_team();
            cue_last_x_ = units[active].position.x;
            cue_last_second_ = 99;
            if (cue_select_ >= 0) audio_.play_cue(cue_select_, static_cast<int>(units[active].position.x));
        }
        const double x = units[active].position.x;
        if (cue_step_ >= 0 && units[active].grounded && std::fabs(x - cue_last_x_) > 0.05 && match.tick() - cue_step_tick_ >= 14) {
            audio_.play_cue(cue_step_, static_cast<int>(x));
            cue_step_tick_ = match.tick();
        }
        cue_last_x_ = x;
        const int second = (match.turn_ticks() + 59) / 60;
        if (cue_tick_ >= 0 && match.config().mode != MatchMode::practice && match.phase() == Phase::aiming && second <= 5 &&
            second != cue_last_second_) {
            audio_.play_cue(cue_tick_, static_cast<int>(x));
            cue_last_second_ = second;
        }
    }

    static const char* unit_name(const std::vector<Unit>& units, std::size_t i) {
        static const char* const names[] = {"Pip", "Moss", "Ember", "Quill", "Brindle", "Nettle", "Tarn", "Wick",
                                           "Sorrel", "Fable", "Cobb", "Ash", "Larch", "Mote", "Rue", "Thistle",
                                           "Juno", "Bram", "Sedge", "Plover", "Vane", "Kestrel", "Dill", "Onyx"};
        int slot = 0;
        for (std::size_t j = 0; j < i; ++j) slot += units[j].team == units[i].team;
        return names[(units[i].team * 4 + slot) % 24];
    }

    void outlined(unsigned long color, int x, int y, const std::string& message) {
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy) text(black_, x + dx, y + dy, message);
        text(color, x, y, message);
    }

    void draw() {
        if (in_menu_) { draw_menu(); return; }
        const auto& match = visible_match();
        if (scene_revision_ != match.terrain().revision()) refresh_scene();
        const int view_left = (screen_width - view_width_) / 2;
        const int cam_x = static_cast<int>(std::lround(camera_.origin().x));
        const int cam_y = static_cast<int>(std::lround(camera_.origin().y));
        rect(frame_, palette_.panel, 0, offset_y, screen_width, screen_height - offset_y);
        XCopyArea(display_, scene_, frame_, gc_, cam_x, cam_y, view_width_, view_height_, view_left, offset_y);
        XRectangle clip{static_cast<short>(view_left), static_cast<short>(offset_y),
                        static_cast<unsigned short>(view_width_), static_cast<unsigned short>(view_height_)};
        XSetClipRectangles(display_, gc_, 0, 0, &clip, 1, Unsorted);
        const auto wx = [&](double x) { return view_left + static_cast<int>(std::lround(x)) - cam_x; };
        const auto wy = [&](double y) { return offset_y + static_cast<int>(std::lround(y)) - cam_y; };
        const bool finished = match.phase() == Phase::finished;
        if (!full_cloud_[0].empty() || !full_cloud_[1].empty() || !full_cloud_[2].empty()) {   // drifting clouds (render only)
            std::uint32_t cloud_state = match.config().seed * 2246822519u + 5u;
            for (int c = 0; c < 7; ++c) {
                cloud_state = cloud_state * 1664525u + 1013904223u;
                const int kind = static_cast<int>((cloud_state >> 10) % 3);
                const double base = static_cast<double>((cloud_state >> 8) % (world_width + 300));
                cloud_state = cloud_state * 1664525u + 1013904223u;
                const double height = 50.0 + static_cast<double>((cloud_state >> 9) % 140);
                if (full_cloud_[kind].empty()) continue;
                const double drift = match.tick() * (0.05 + 0.012 * match.wind());
                double cx = std::fmod(base + drift, world_width + 300.0);
                if (cx < 0) cx += world_width + 300.0;
                cx -= 150.0;
                if (match.terrain().solid(static_cast<int>(cx), static_cast<int>(height))) continue;
                draw_full(full_cloud_[kind][0], wx(cx), wy(height), 1.0);
            }
        }
        std::string status;
        const auto& units = match.units();
        for (std::size_t i = 0; i < units.size(); ++i) {
            const auto& u = units[i];
            if (u.health <= 0) continue;
            const int x = wx(u.position.x);
            const int y = wy(u.position.y);
            const auto team_color = palette_.teams[u.team];
            const bool blink = (match.tick() / 9 + static_cast<int>(i) * 5) % 64 == 0;
            if (full_unit_ready_) {
                const int sprite_y = y - 11;  // feet rest on the ground line
                if (last_unit_x_.size() != units.size()) last_unit_x_.assign(units.size(), -1e9);
                const bool moved = last_unit_x_[i] > -1e8 && std::fabs(u.position.x - last_unit_x_[i]) > 0.01;
                const auto& walk = full_walk_[u.facing > 0];
                const auto& air = full_air_[u.facing > 0];
                if (!u.grounded && !air.empty())
                    draw_full(air[static_cast<std::size_t>(match.tick() / 4) % air.size()], x, sprite_y, 1.0);
                else if (moved && !walk.empty())
                    draw_full(walk[static_cast<std::size_t>(static_cast<int>(std::fabs(u.position.x)) / 2) % walk.size()], x, sprite_y, 1.0);
                else if (i == match.active_unit() && match.phase() == Phase::aiming &&
                         !full_hold_[static_cast<int>(match.weapon())].empty()) {
                    const auto& pose = full_hold_[static_cast<int>(match.weapon())];
                    const std::size_t per_side = pose.size() / 2;
                    const std::size_t frame = std::min(per_side - 1, static_cast<std::size_t>(u.angle / 90.0 * per_side));
                    draw_full(pose[(u.facing > 0 ? per_side : 0) + frame], x, sprite_y, 1.0);
                }
                else if (i == match.active_unit() && match.phase() == Phase::aiming && u.angle >= 30 &&
                         !full_unit_up_[u.facing > 0].empty())
                    draw_full(full_unit_up_[u.facing > 0][0], x, sprite_y, 1.0);   // aiming upward
                else
                    full_unit(u.facing, blink, x, sprite_y);
                last_unit_x_[i] = u.position.x;
                rect(frame_, team_color, x - 6, y + 3, 12, 2);  // team marker under the picture
            } else {
                sprite(sprites_.unit_sprite(u.facing, blink), x, y, team_color, shades_[u.team], 1);
            }
            {   // Name and health in two small framed boxes over the worm (reference layout); names are our own list.
                const char* name = unit_name(units, i);
                const std::string hp = std::to_string(u.health);
                const int name_w = static_cast<int>(std::strlen(name)) * 7 + 8, hp_w = static_cast<int>(hp.size()) * 7 + 8;
                const unsigned long frame_color = team_color;
                rect(frame_, frame_color, x - name_w / 2 - 1, y - 62, name_w + 2, 15);
                rect(frame_, palette_.panel, x - name_w / 2, y - 61, name_w, 13);
                text(team_color, x - name_w / 2 + 4, y - 51, name);
                rect(frame_, frame_color, x - hp_w / 2 - 1, y - 47, hp_w + 2, 15);
                rect(frame_, palette_.panel, x - hp_w / 2, y - 46, hp_w, 13);
                text(white_, x - hp_w / 2 + 4, y - 36, hp);
            }
            if (i == match.active_unit() && match.phase() == Phase::aiming && !full_arrow_[u.team % 6].empty()) {
                const auto& arrow = full_arrow_[u.team % 6];   // bobbing team-colour arrow over the name tag
                const int bob = static_cast<int>(3.0 * std::sin(match.tick() / 6.0));
                draw_full(arrow[static_cast<std::size_t>(match.tick() / 5) % arrow.size()], x, y - 76 + bob, 1.0);
            }
            if (i == match.active_unit() && match.phase() == Phase::aiming) {
                const double a = u.angle * pi / 180.0;
                const int tx = x + static_cast<int>(std::cos(a) * 62 * u.facing);
                const int ty = y - static_cast<int>(std::sin(a) * 62);
                // Cross hair held at a fixed distance from the worm (no line to it), dark outline for contrast.
                XSetForeground(display_, gc_, 0x000000);   // ring with a cross, pink like the reference
                XSetLineAttributes(display_, gc_, 4, LineSolid, CapButt, JoinMiter);
                XDrawArc(display_, frame_, gc_, tx - 9, ty - 9, 18, 18, 0, 360 * 64);
                XSetForeground(display_, gc_, 0xff6070);
                XSetLineAttributes(display_, gc_, 2, LineSolid, CapButt, JoinMiter);
                XDrawArc(display_, frame_, gc_, tx - 9, ty - 9, 18, 18, 0, 360 * 64);
                XDrawLine(display_, frame_, gc_, tx - 13, ty, tx - 5, ty);
                XDrawLine(display_, frame_, gc_, tx + 5, ty, tx + 13, ty);
                XDrawLine(display_, frame_, gc_, tx, ty - 13, tx, ty - 5);
                XDrawLine(display_, frame_, gc_, tx, ty + 5, tx, ty + 13);
                XSetLineAttributes(display_, gc_, 0, LineSolid, CapButt, JoinMiter);
            }
        }
        for (const auto& mine : match.map_mines()) {  // rules 32: own map mine drawing (blinks once armed)
            const int mx = wx(mine.position.x), my = wy(mine.position.y);
            const auto& art = mine.fuse >= 0 && !full_mine_on_.empty() ? full_mine_on_ : full_mine_;
            if (!art.empty()) {
                const auto& pic = art[static_cast<std::size_t>(match.tick() / 6) % art.size()];
                draw_full(pic, mx, my + 3 - pic.height / 2, 1.0);
                continue;
            }
            rect(frame_, palette_.muted, mx - 5, my - 2, 10, 4);
            if (mine.fuse < 0 || (mine.fuse / 6) % 2) rect(frame_, palette_.accent, mx - 1, my - 4, 3, 3);
        }
        for (const auto& barrel : match.barrels()) {  // rules 31: own explosive barrel drawing
            const int bx = wx(barrel.position.x), by = wy(barrel.position.y);
            if (!full_barrel_.empty()) {
                const auto& pic = full_barrel_[static_cast<std::size_t>(match.tick() / 8) % full_barrel_.size()];
                draw_full(pic, bx, by + 6 - pic.height / 2, 1.0);
                continue;
            }
            rect(frame_, palette_.muted, bx - 6, by - 7, 12, 14);
            rect(frame_, palette_.accent, bx - 6, by - 3, 12, 3);
            rect(frame_, palette_.accent, bx - 6, by + 3, 12, 2);
            rect(frame_, palette_.text, bx - 2, by - 1, 4, 5);
        }
        for (const auto& shot : match.projectiles()) {
            const auto& own = full_shot_[static_cast<int>(shot.weapon)];
            if (!own.empty()) {
                draw_full(own[static_cast<std::size_t>(shot.age / 4) % own.size()], wx(shot.position.x), wy(shot.position.y), 1.0);
                continue;
            }
            sprite(sprites_.projectile_sprite(shot.weapon), wx(shot.position.x), wy(shot.position.y), palette_.accent,
                   palette_.muted);
        }
        for (const auto& blast : match.blasts()) {
            const int radius = static_cast<int>(blast.radius * (19 - blast.ticks) / 18);
            circle(palette_.accent, wx(blast.position.x), wy(blast.position.y), std::max(1, radius));
            // Own smoke effect (render only): pale puffs drift outward from the blast centre and shrink away.
            const double progress = (19 - blast.ticks) / 18.0;
            const int puff = std::max(2, static_cast<int>(blast.radius * 0.34 * (1.1 - 0.6 * progress)));
            if (!full_smoke_.empty()) {
                // Local smoke pictures: a dense cloud of white puffs rises from the blast, each one a little further
                // along the animation, plus orange sparks thrown out and falling (render only).
                if (blast.ticks == 18) smoke_clouds_.push_back({blast.position.x, blast.position.y, blast.radius, 0.0});
                for (int k = 0; k < 12; ++k) {
                    const double angle = -3.14159 * (0.1 + 0.8 * ((k * 7) % 12) / 11.0);
                    const double speed = blast.radius * (0.9 + 0.12 * (k % 5));
                    const double t = (19 - blast.ticks) / 18.0;
                    const double px = blast.position.x + std::cos(angle) * speed * t;
                    const double py = blast.position.y + std::sin(angle) * speed * t + blast.radius * 1.6 * t * t;
                    rect(frame_, k % 3 ? palette_.accent : palette_.text, wx(px), wy(py), 2, 2);
                }
            } else
            for (int k = 0; k < 14; ++k) {
                const double angle = k * 0.4488 + std::fmod(blast.position.x * 0.013, 6.283);
                const double reach = blast.radius * (0.2 + 0.75 * progress) * (0.45 + 0.11 * (k % 5));
                circle(palette_.text, wx(blast.position.x + std::cos(angle) * reach),
                       wy(blast.position.y + std::sin(angle) * reach - blast.radius * 0.5 * progress), puff);
            }
            const int phase = std::min(3, (19 - blast.ticks) / 5);
            if (!full_blast_.empty()) {
                const auto& frame = full_blast_[std::min<std::size_t>(full_blast_.size() - 1,
                                                  static_cast<std::size_t>((19 - blast.ticks) * full_blast_.size() / 19))];
                draw_full(frame, wx(blast.position.x), wy(blast.position.y), std::max(0.4, blast.radius * 2.2 / frame.width));
                continue;
            }
            sprite(sprites_.blast_sprite(phase), wx(blast.position.x), wy(blast.position.y), palette_.accent, palette_.muted,
                   std::max(1, static_cast<int>(blast.radius / 7)));
        }
        if (!full_smoke_.empty()) {
            // Render-only lingering smoke (the blast itself lasts 0.3 s; the reference smoke hangs for over a second).
            const std::size_t usable = std::min<std::size_t>(full_smoke_.size(), 19);
            for (auto& cloud : smoke_clouds_) {
                const double progress = std::min(1.0, cloud[3] / 95.0);
                for (int k = 0; k < 14; ++k) {
                    const double along = std::min(1.0, progress * (0.7 + 0.05 * k));
                    const auto& puff_frame = full_smoke_[std::min(usable - 1, static_cast<std::size_t>(along * usable))];
                    const double angle = k * 0.8976 + std::fmod(cloud[0] * 0.013, 6.283);
                    const double reach = cloud[2] * (0.15 + 0.6 * std::min(1.0, progress * 2.0)) * (0.4 + 0.07 * k);
                    draw_full(puff_frame, wx(cloud[0] + std::cos(angle) * reach * 1.1),
                              wy(cloud[1] + std::sin(angle) * reach * 0.8 - cloud[2] * (0.35 + 0.9 * progress)),
                              std::max(1.3, cloud[2] * 0.17));
                }
                cloud[3] += 1.0;
            }
            smoke_clouds_.erase(std::remove_if(smoke_clouds_.begin(), smoke_clouds_.end(),
                                               [](const std::array<double, 4>& c) { return c[3] >= 100.0; }),
                                smoke_clouds_.end());
        }
        if (!player_ && !match.is_ai_turn() &&
            ((match.phase() == Phase::aiming && weapon_needs_target(match.weapon())) ||
             (match.phase() == Phase::projectile && weapon_steered(match.weapon()))) &&
            mouse_x_ >= view_left && mouse_x_ < view_left + view_width_) {
            rect(frame_, palette_.accent, mouse_x_ - 1, offset_y, 3, view_height_);   // strike line
            rect(frame_, palette_.accent, mouse_x_ - 12, mouse_y_ - 1, 25, 3);
        }
        {   // Layered blue water in front of the playfield bottom, moving with the camera (own drawing, no game art).
            const unsigned long water_color[3] = {0x6470d2, 0x5058c0, 0x3c44a4};
            const double phase = match.tick() * 0.035;
            for (int layer = 0; layer < 3; ++layer) {
                const int base_y = wy(world_height - 46.0 + layer * 14.0);
                for (int x = view_left; x < view_left + view_width_; x += 3) {
                    const double wave = std::sin((x + cam_x) * 0.045 + phase * (layer % 2 ? -1.0 : 1.0) + layer * 1.7) * 3.5;
                    const int top = std::max(offset_y, base_y + static_cast<int>(std::lround(wave)));
                    if (top < offset_y + view_height_) rect(frame_, water_color[layer], x, top, 3, offset_y + view_height_ - top);
                }
            }
        }
        XSetClipMask(display_, gc_, None);
        rect(frame_, palette_.panel, 0, 0, screen_width, offset_y);
        const bool debug_hud = std::getenv("ARTILLERY_DEBUG_HUD") != nullptr;  // old text strip, for developers only
        if (debug_hud) text(palette_.accent, 16, 20, "ARTILLERY LAB");
        {   // Turn announcement (outlined, reference style): shown for three seconds after each turn change.
            const long turn_key = static_cast<long>(match.turns_taken()) * 64 + static_cast<long>(match.active_unit()) * 4 + match.active_team();
            if (turn_key != message_key_ || match.tick() < message_tick_) { message_key_ = turn_key; message_tick_ = match.tick(); }
            if (!finished && match.tick() - message_tick_ < 180 && match.phase() == Phase::aiming) {
                const std::string line = std::string(unit_name(match.units(), match.active_unit())) + " is ready to rumble";
                if (menu_font_) XSetFont(display_, gc_, menu_font_->fid);
                const int width = static_cast<int>(line.size()) * 9;
                outlined(palette_.teams[match.active_team()], view_left + view_width_ / 2 - width / 2, offset_y + 24, line);
                if (default_font_) XSetFont(display_, gc_, default_font_->fid);
            }
        }
        if (finished) {
            status = match.winner() < 0 ? "Draw" : "Team " + std::to_string(match.winner() + 1) + " wins";
            if (!player_ && record_path_.empty()) status += menu_enabled_ ? "  |  Esc: menu" : "  |  R: restart";
        } else {
            status = "Team " + std::to_string(match.active_team() + 1) +
                (match.is_ai_turn() ? " / CPU" : " / Player");
            if (match.config().mode == MatchMode::practice) status += "  |  Practice";
            else status += "  |  " + std::to_string((match.turn_ticks() + 59) / 60) + "s";
            if (match.config().mode == MatchMode::challenge)
                status += "  |  Turns " + std::to_string(match.config().turn_limit - match.turns_taken());
            status += "  |  Wind " + std::to_string(static_cast<int>(match.wind()));
        }
        if (player_) status = std::string(player_->finished() ? "Replay verified  |  " : "Replay  |  ") + status;
        if (debug_hud) text(palette_.text, 230, 20, status);
        const std::string commands = player_ ? "Esc exit replay" :
            std::string("Arrows move/aim   J jump   Tab unit   W/A weapon   Space hold/release   ") +
            (record_path_.empty() ? (menu_enabled_ ? "R restart   Esc menu" : "R restart   Esc exit") :
             (menu_enabled_ ? "Esc save & menu" : "Esc save & exit"));
        if (debug_hud) text(palette_.muted, 16, 45, commands);
        if (!finished && !debug_hud) {   // weapon name, small, above the turn clock
            std::string label = weapon_name(match.weapon());
            const Weapon current = match.weapon();
            if (match.config().rules_version >= 49 && (current == Weapon::charge || current == Weapon::cluster || current == Weapon::banana))
                label += "  " + std::to_string(match.fuse_choice() ? match.fuse_choice() : 3) + " sec";   // keys 1-5 set the fuse
            outlined(palette_.text, 70, offset_y + view_height_ - 30, label);
        }
        if (debug_hud || match.charge() > 0.0) {  // power bar only while charging
            rect(frame_, palette_.rock, 16, 12, 160, 10);
            rect(frame_, palette_.accent, 16, 12, static_cast<int>(160 * match.charge()), 10);
        }
        {   // Team health bars (bottom left) and wind gauge (bottom right); render only.
            const int base = offset_y + view_height_ - 8;
            const int teams = match.config().teams;
            for (int t = 0; t < teams; ++t) {
                int total = 0;
                for (const auto& unit : match.units()) if (unit.team == t) total += std::max(0, unit.health);
                const int full = std::max(1, match.config().units_per_team * 100);
                const int y = base - (teams - 1 - t) * 17 - 14;
                const int left = screen_width / 2 - 93;   // reference layout: team plates at the bottom centre
                rect(frame_, black_, left, y, 186, 14);
                text(palette_.teams[t], left + 5, y + 11, std::to_string(t + 1) + "-UP");
                if (!full_flag_[t % 6].empty()) draw_full(full_flag_[t % 6][0], left + 46, y + 7, 1.0);
                rect(frame_, white_, left + 62, y + 2, 120, 10);
                rect(frame_, black_, left + 63, y + 3, 118, 8);
                rect(frame_, palette_.teams[t], left + 63, y + 3, 118 * std::min(total, full) / full, 8);
            }
            if (match.config().mode != MatchMode::practice && !finished) {   // turn clock box (bottom left)
                const int seconds = (match.turn_ticks() + 59) / 60;
                const int by = base - 28;
                rect(frame_, red_, 8, by, 48, 30);
                rect(frame_, black_, 10, by + 2, 44, 26);
                if (title_font_) XSetFont(display_, gc_, title_font_->fid);
                text(white_, seconds < 10 ? 26 : 20, by + 22, std::to_string(seconds));
                if (default_font_) XSetFont(display_, gc_, default_font_->fid);
            }
            if (!finished) {   // match clock (mm:ss) in a small black box above the turn clock, as in the reference
                const int total_seconds = match.tick() / 60;
                char clock_text[16];
                std::snprintf(clock_text, sizeof clock_text, "%02d:%02d", total_seconds / 60 % 100, total_seconds % 60);
                const int cy = base - 46;
                rect(frame_, black_, 10, cy, 44, 15);
                text(white_, 14, cy + 12, clock_text);
            }
            if (!finished) {   // wind gauge (bottom right): dark bar, red chevrons grow from the centre toward the wind
                const int bx = screen_width - 126, by = base - 12, bw = 120, bh = 16, mid = bx + bw / 2;
                rect(frame_, white_, bx - 1, by - 1, bw + 2, bh + 2);
                rect(frame_, black_, bx, by, bw, bh);
                const int chevrons = static_cast<int>(std::lround(std::abs(match.wind()) * 10.0 / 12.0));
                const int dir = match.wind() >= 0 ? 1 : -1;
                XSetForeground(display_, gc_, red_);
                for (int k = 0; k < std::min(chevrons, 10); ++k) {
                    const int x0 = mid + dir * (3 + k * 5);
                    XPoint head[3] = {{static_cast<short>(x0 + dir * 5), static_cast<short>(by + bh / 2)},
                                      {static_cast<short>(x0), static_cast<short>(by + 3)},
                                      {static_cast<short>(x0), static_cast<short>(by + bh - 3)}};
                    XFillPolygon(display_, frame_, gc_, head, 3, Convex, CoordModeOrigin);
                }
                rect(frame_, white_, mid, by, 1, bh);
            }
        }
        if (!finished && match.config().mode != MatchMode::practice) {   // turn announcement: "N-UP" plate for the first seconds of a turn
            if (match.turn_ticks() > announce_last_remaining_ || match.active_unit() != announce_unit_) announce_until_ = match.tick() + 120;
            announce_last_remaining_ = match.turn_ticks();
            announce_unit_ = match.active_unit();
            if (match.tick() < announce_until_ && !match.is_ai_turn()) {
                const int team = match.active_team();
                const std::string label = std::to_string(team + 1) + "-UP";
                const int w = 150, x = screen_width / 2 - w / 2, y = offset_y + 40;
                rect(frame_, white_, x - 2, y - 2, w + 4, 28);
                rect(frame_, black_, x, y, w, 24);
                if (title_font_) XSetFont(display_, gc_, title_font_->fid);
                text(palette_.teams[team], x + 54, y + 18, label);
                if (default_font_) XSetFont(display_, gc_, default_font_->fid);
            }
        }
        if (arsenal_open_ && !finished) draw_arsenal(match);
        if (finished) {
            rect(frame_, palette_.panel, 300, 200, 360, 80);
            text(palette_.accent, 325, 228, status);
            text(palette_.muted, 325, 250, player_ ? "Replay complete" :
                 (record_path_.empty() ? "R restarts the match" : "Esc saves the recording"));
        }
        XCopyArea(display_, frame_, window_, gc_, 0, 0, screen_width, screen_height, 0, 0);
        XFlush(display_);
    }

    // Lists the session recordings (newest first) for the Replays page.
    void refresh_replays() {
        replay_files_.clear();
        std::vector<MenuEntry> items;
        if (session_dir_.empty()) { menu_.set_replays({}); return; }
        std::error_code error;
        std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
        for (const auto& entry : std::filesystem::directory_iterator(session_dir_, error))
            if (entry.is_regular_file() && entry.path().extension() == ".artr")
                found.push_back({entry.last_write_time(), entry.path()});
        std::sort(found.rbegin(), found.rend());
        if (found.size() > 8) found.resize(8);  // the page shows the eight most recent
        for (const auto& item : found) {
            try {
                const Replay replay = load_replay_file(item.second.string());
                items.push_back({item.second.stem().string().substr(0, 28),
                                 std::to_string(replay.config().teams) + " teams / " +
                                 arena_name(replay.config().arena) + " / " +
                                 std::to_string(replay.ticks() / 60) + " s / rules " +
                                 std::to_string(replay.config().rules_version)});
                replay_files_.push_back(item.second.string());
            } catch (const std::exception&) {}  // damaged files are simply not listed
        }
        menu_.set_replays(std::move(items));
    }

    // A finished recording plays back. An unfinished one (a session saved when leaving a match) continues live.
    void play_library_replay(std::size_t index) {
        if (index >= replay_files_.size()) return;
        const std::string path = replay_files_[index];
        player_.reset();  // the player refers to the tape it is replaced with
        try {
            Replay tape = load_replay_file(path);
            Match restored = tape.restore();
            if (restored.phase() != Phase::finished) {
                tape_.emplace(std::move(tape));
                match_ = std::move(restored);
                config_ = tape_->config();
                record_path_ = path;
                record_replaces_ = true;
                campaign_mission_.reset();  // the tape does not record which campaign mission it was
                library_playback_ = false;
                scene_revision_ = std::numeric_limits<std::uint64_t>::max();
                ++match_serial_;
                audio_.reset();
                input_ = {};
                pad_buttons_ = 0;
                in_menu_ = false;
                std::cout << "continue " << path << std::endl;
                return;
            }
            tape_.emplace(std::move(tape));
            player_.emplace(*tape_);
        } catch (const std::exception& error) {
            std::cout << "cannot play replay: " << error.what() << std::endl;
            tape_.reset();
            player_.reset();
            return;
        }
        library_playback_ = true;
        config_ = tape_->config();
        scene_revision_ = std::numeric_limits<std::uint64_t>::max();
        ++match_serial_;
        audio_.reset();
        input_ = {};
        pad_buttons_ = 0;
        in_menu_ = false;
        std::cout << "playing " << path << std::endl;
    }

    // Clearing a campaign mission (team 1 wins) unlocks the next one; progress persists next to the sessions.
    void record_campaign_result() {
        if (!campaign_mission_ || player_ || match_.phase() != Phase::finished) return;
        const std::size_t mission = *campaign_mission_;
        campaign_mission_.reset();
        if (match_.winner() != 0 || mission < menu_.campaign_progress()) return;
        menu_.set_campaign_progress(mission + 1);
        save_campaign();
        std::cout << "campaign cleared " << menu_.campaign_progress() << "/" << Menu::campaign_size() << std::endl;
    }
    std::filesystem::path campaign_path() const { return std::filesystem::path(session_dir_) / "campaign.txt"; }
    void load_campaign() {
        if (session_dir_.empty()) return;
        std::ifstream in(campaign_path());
        std::size_t cleared = 0;
        if (in >> cleared) menu_.set_campaign_progress(cleared);
    }
    void save_campaign() {
        if (session_dir_.empty()) return;
        std::ofstream(campaign_path()) << menu_.campaign_progress() << "\n";
    }

    void apply_options() {
        if (music_ && applied_volume_ != menu_.music_volume()) {
            applied_volume_ = menu_.music_volume();
            audio_.set_music(music_, applied_volume_);
        }
    }

    void apply_menu(MenuResult result) {
        apply_options();
        if (result.play_replay) { play_library_replay(*result.play_replay); return; }
        if (result.quit) {
            running_ = false;
        } else if (result.start) {
            campaign_mission_ = result.campaign_mission;
            config_ = *result.start;
            match_ = make_match();
            if (!session_dir_.empty()) {
                tape_.emplace(config_);
                tape_->set_map(custom_map_);
                const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
                const auto name = "session_" + std::to_string(config_.seed) +
                    "_" + std::to_string(time) + "_" + std::to_string(++session_count_) + ".artr";
                record_path_ = (std::filesystem::path(session_dir_) / name).string();
            }
            scene_revision_ = std::numeric_limits<std::uint64_t>::max();
            ++match_serial_;
            audio_.reset();
            input_ = {};
            pad_buttons_ = 0;
            in_menu_ = false;
            std::cout << "start mode=" << mode_name(config_.mode) << " arena=" << arena_name(config_.arena)
                      << " teams=" << config_.teams << " units=" << config_.units_per_team
                      << " ai=" << config_.ai_opponents << " seed=" << config_.seed << std::endl;
        }
    }

    void menu_pointer(int x, int y, bool click) {
        if (x < menu_left || x >= menu_left + menu_width || y < menu_top ||
            static_cast<std::size_t>((y - menu_top) / menu_row) >= menu_visible) return;
        const auto row = menu_first_row() + static_cast<std::size_t>((y - menu_top) / menu_row);
        if (row >= menu_.entries().size() || (y - menu_top) % menu_row >= menu_row - 6) return;
        menu_.focus(row);
        if (click) {
            int adjustment = 0;
            if (menu_.entries()[row].adjustable) {
                if (x >= menu_left + menu_width - 320 && x < menu_left + menu_width - 272)
                    adjustment = -1;
                else if (x >= menu_left + menu_width - 60) adjustment = 1;
            }
            apply_menu(menu_.activate(row, adjustment));
        }
    }

    void key(KeySym key, bool down) {
        if (in_menu_) {
            if (!down) return;
            switch (key) {
            case XK_Up: apply_menu(menu_.press(MenuKey::up)); break;
            case XK_Down: apply_menu(menu_.press(MenuKey::down)); break;
            case XK_Left: apply_menu(menu_.press(MenuKey::left)); break;
            case XK_Right: apply_menu(menu_.press(MenuKey::right)); break;
            case XK_Return: case XK_space: apply_menu(menu_.press(MenuKey::confirm)); break;
            case XK_Escape: apply_menu(menu_.press(MenuKey::back)); break;
            default: break;
            }
            return;
        }
        if (player_ && key != XK_Escape) return;
        switch (key) {
        case XK_Escape:
            if (down && player_ && library_playback_) {  // leave a library replay, back to the list
                player_.reset();
                tape_.reset();
                library_playback_ = false;
                menu_.home();
                input_ = {};
                audio_.reset();
                pad_buttons_ = 0;
                in_menu_ = true;
                break;
            }
            if (down && arsenal_open_) { arsenal_open_ = false; break; }
            if (down && menu_enabled_) {
                if (!record_path_.empty()) {
                    save_replay_file(record_path_, *tape_, match_, record_replaces_);
                    refresh_replays();
                    std::cout << "saved session " << record_path_ << std::endl;
                    record_path_.clear();
                    record_replaces_ = false;
                    tape_.reset();
                }
                menu_.home();
                input_ = {};
                audio_.reset();
                pad_buttons_ = 0;
                in_menu_ = true;
                std::cout << "return to menu ticks=" << match_.tick() << std::endl;
            } else if (down) running_ = false;
            break;
        case XK_r: case XK_R:
            if (down && record_path_.empty()) {
                if (config_.mode != MatchMode::challenge) ++config_.seed;
                match_ = make_match();
                scene_revision_ = std::numeric_limits<std::uint64_t>::max();
                ++match_serial_;
                audio_.reset();
                input_ = {};
                pad_buttons_ = 0;
            }
            break;
        case XK_Left: set_pad(pad_left, down); break;
        case XK_Right: set_pad(pad_right, down); break;
        case XK_Up: set_pad(pad_up, down); break;
        case XK_Down: set_pad(pad_down, down); break;
        case XK_Shift_L: case XK_Shift_R: set_pad(pad_square, down); break;  // Shift + arrows pans the camera
        case XK_j: case XK_J: set_pad(pad_triangle, down); break;
        case XK_Tab: set_pad(pad_r2, down); break;
        case XK_space: set_pad(pad_cross, down); break;
        case XK_w: case XK_W: if (down) input_.change_weapon = true; break;
        case XK_a: case XK_A: set_pad(pad_select, down); break;  // Select opens the arsenal
        case XK_Return: set_pad(pad_cross, down); break;
        case XK_1: case XK_2: case XK_3: case XK_4: case XK_5:   // keyboard fuse length, 1 to 5 seconds, as in the reference
            if (down) { const int seconds = static_cast<int>(key - XK_1) + 1; mapper_.set_fuse(seconds); input_.fuse_seconds = seconds; }
            break;
        default: break;
        }
    }

    void set_pad(std::uint32_t bit, bool down) {
        pad_buttons_ = down ? (pad_buttons_ | bit) : (pad_buttons_ & ~bit);
    }

    // Keyboard and mouse become a raw pad; the portable mapper decides the rest.
    void poll_controls() {
        ControlContext ctx;
        ctx.in_menu = in_menu_;
        ctx.in_match = !in_menu_;
        ctx.match_id = match_serial_;
        ctx.arsenal_open = arsenal_open_ && !in_menu_;
        ctx.now_ns = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
        const bool air_ready = !in_menu_ && !player_ && !visible_match().is_ai_turn() &&
                               ((visible_match().phase() == Phase::aiming && weapon_needs_target(visible_match().weapon())) ||
                                (visible_match().phase() == Phase::projectile && weapon_steered(visible_match().weapon())));
        ctx.target_cursor = air_ready;
        RawPad pad;
        pad.buttons = pad_buttons_;
        if (dragging_) { pad.touches = 1; pad.touch_id = 1; pad.touch_x = mouse_x_; pad.touch_y = mouse_y_; }
        const auto out = mapper_.update(pad, ctx);
        const auto& match = visible_match();
        if (!in_menu_ && !player_ && match.phase() != Phase::finished) {
            merge_input(input_, out.input);
            if (out.fuse_seconds) input_.fuse_seconds = out.fuse_seconds;
        }
        if (!in_menu_ && !player_ && match.phase() != Phase::finished && !match.is_ai_turn()) {
            const int count = selectable_weapons(match.config().rules_version);
            if (out.toggle_arsenal) {
                arsenal_open_ = !arsenal_open_;
                arsenal_sel_ = weapon_slot(match.weapon());
            } else if (arsenal_open_) {
                arsenal_sel_ = std::clamp(arsenal_sel_ + out.arsenal_dx + arsenal_columns * out.arsenal_dy, 0, count - 1);
                if (out.click_down) choose_weapon(arsenal_sel_);
            }
        } else {
            arsenal_open_ = false;
        }
        if (air_ready) {  // Square+dpad moves the cursor, X calls the strike (same point as a click)
            const int view_left = (screen_width - view_width_) / 2;
            mouse_x_ = std::clamp(mouse_x_ + out.cursor_dx, view_left, view_left + view_width_ - 1);
            mouse_y_ = std::clamp(mouse_y_ + out.cursor_dy, offset_y, offset_y + view_height_ - 1);
            if (out.target_confirm && visible_match().phase() == Phase::aiming) {
                air_target_x_ = mouse_x_ - view_left + static_cast<int>(std::lround(camera_.origin().x));
                air_target_y_ = mouse_y_ - offset_y + static_cast<int>(std::lround(camera_.origin().y));
                air_target_pending_ = true;
            }
        }
        if (!in_menu_) camera_.pan(out.camera_dx, out.camera_dy);
        if (in_menu_) return;
        if (camera_serial_ != match_serial_) {
            camera_serial_ = match_serial_;
            camera_.track(true);
            last_unit_ = match.active_unit();
            camera_.set_target(unit_focus(match));
            camera_.snap();
            return;
        }
        if (match.active_unit() != last_unit_ ||
            (match.phase() == Phase::projectile && last_phase_ != Phase::projectile))
            camera_.track(true);
        last_unit_ = match.active_unit();
        last_phase_ = match.phase();
        camera_.set_target(unit_focus(match));
        camera_.update();
    }

    void choose_weapon(int target) {
        const int count = selectable_weapons(visible_match().config().rules_version);
        weapon_queue_ = (target - weapon_slot(visible_match().weapon()) + count) % count;
        arsenal_open_ = false;
    }

    static constexpr int arsenal_columns = 5;   // weapon panel: a grid of five columns, like the reference
    static constexpr int arsenal_cell_w = 100;  // wide enough for the longest name ("Walker launcher", 15 characters)
    static void arsenal_cell(int index, int& x, int& y, int& w, int& h) {
        w = arsenal_cell_w; h = 30;
        x = screen_width / 2 - (arsenal_columns * w) / 2 + (index % arsenal_columns) * w;
        y = offset_y + 62 + (index / arsenal_columns) * h;
    }

    void draw_arsenal(const Match& match) {
        const int count = selectable_weapons(match.config().rules_version);
        const int rows = (count + arsenal_columns - 1) / arsenal_columns;
        const int panel_x = screen_width / 2 - (arsenal_columns * arsenal_cell_w) / 2 - 6;
        rect(frame_, white_, panel_x - 1, offset_y + 41, arsenal_columns * arsenal_cell_w + 14, rows * 30 + 62);
        rect(frame_, palette_.panel, panel_x, offset_y + 42, arsenal_columns * arsenal_cell_w + 12, rows * 30 + 60);
        for (int i = 0; i < count; ++i) {
            int x, y, w, h;
            arsenal_cell(i, x, y, w, h);
            const auto info = weapon_info(selectable_weapon(match.config().rules_version, i));
            rect(frame_, i == arsenal_sel_ ? palette_.accent : palette_.rock, x + 1, y + 1, w - 2, h - 2);
            rect(frame_, i == arsenal_sel_ ? palette_.soil : palette_.panel, x + 2, y + 2, w - 4, h - 4);
            if (weapon_slot(match.weapon()) == i) rect(frame_, palette_.accent, x + 2, y + 2, 3, h - 4);
            std::string label = info.name;
            if (label.size() > 15) label.resize(15);
            text(i == arsenal_sel_ ? palette_.accent : palette_.text, x + 8, y + 19, label);
        }
        const auto selected = weapon_info(selectable_weapon(match.config().rules_version, arsenal_sel_));
        text(palette_.accent, panel_x + 10, offset_y + 62 + rows * 30 + 16, selected.name);
        text(palette_.muted, panel_x + 10, offset_y + 62 + rows * 30 + 34, selected.note);
    }

    void arsenal_click(int x, int y) {
        const int count = selectable_weapons(visible_match().config().rules_version);
        for (int i = 0; i < count; ++i) {
            int cx, cy, w, h;
            arsenal_cell(i, cx, cy, w, h);
            if (x >= cx && x < cx + w && y >= cy && y < cy + h) { arsenal_sel_ = i; choose_weapon(i); return; }
        }
        arsenal_open_ = false;
    }

    static Vec2 unit_focus(const Match& match) {
        if (match.phase() == Phase::projectile && !match.projectiles().empty())
            return match.projectiles().front().position;
        if (match.phase() == Phase::settling && !match.blasts().empty())
            return match.blasts().back().position;
        return match.units()[match.active_unit()].position;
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
            } else if (event.type == MotionNotify) {
                mouse_x_ = event.xmotion.x;
                mouse_y_ = event.xmotion.y;
                if (in_menu_) menu_pointer(event.xmotion.x, event.xmotion.y, false);
            } else if (event.type == ButtonPress && event.xbutton.button == Button1) {
                mouse_x_ = event.xbutton.x;
                mouse_y_ = event.xbutton.y;
                if (in_menu_) menu_pointer(event.xbutton.x, event.xbutton.y, true);
                else if (arsenal_open_) arsenal_click(event.xbutton.x, event.xbutton.y);
                else if (!player_ && visible_match().phase() == Phase::aiming &&
                         weapon_needs_target(visible_match().weapon()) && !visible_match().is_ai_turn()) {
                    const int view_left = (screen_width - view_width_) / 2;
                    air_target_x_ = event.xbutton.x - view_left + static_cast<int>(std::lround(camera_.origin().x));
                    air_target_y_ = event.xbutton.y - offset_y + static_cast<int>(std::lround(camera_.origin().y));
                    air_target_pending_ = true;
                } else dragging_ = true;  // dragging the view with the mouse acts like a finger
            } else if (event.type == ButtonPress && event.xbutton.button == Button3 && !in_menu_ && !player_ &&
                       !visible_match().is_ai_turn()) {   // right button opens or closes the weapon panel (reference)
                arsenal_open_ = !arsenal_open_;
            } else if (event.type == ButtonRelease && event.xbutton.button == Button1) {
                dragging_ = false;
            } else if (event.type == FocusOut) {
                input_ = {};
                key_down_.fill(false);
                pad_buttons_ = 0;
                dragging_ = false;
            }
        }
    }

    Config config_;
    std::shared_ptr<MusicStream> music_;
    int applied_volume_ = 35;
    std::vector<std::uint8_t> custom_map_;
    Match make_match() const { return custom_map_.empty() ? Match(config_) : Match(config_, custom_map_); }
    Match match_;
    std::optional<Replay> tape_;
    std::optional<ReplayPlayer> player_;
    std::string record_path_;
    bool record_replaces_ = false;  // a resumed unfinished session saves back over its own file
    PcAudio audio_;
    Menu menu_;
    bool menu_enabled_ = false;
    bool in_menu_ = false;
    std::string session_dir_;
    std::vector<std::string> replay_files_;
    bool library_playback_ = false;
    std::optional<std::size_t> campaign_mission_;
    unsigned session_count_ = 0;
    Display* display_ = nullptr;
    Window window_{};
    GC gc_{};
    XFontStruct* default_font_ = nullptr;
    XFontStruct* menu_font_ = nullptr;
    XFontStruct* title_font_ = nullptr;
    Pixmap frame_{};
    Pixmap scene_{};
    Pixmap background_{};
    Pixmap soil_tile_{}, grass_tile_{}, under_tile_{};
    std::map<std::string, Pixmap> menu_tiles_;
    unsigned long black_ = 0, white_ = 0, red_ = 0;
    long message_key_ = -1;
    int cue_step_ = -1, cue_tick_ = -1, cue_select_ = -1, cue_step_tick_ = 0, cue_last_second_ = 99;
    std::size_t cue_unit_ = static_cast<std::size_t>(-1);
    int cue_team_ = -1;
    double cue_last_x_ = 0;
    int message_tick_ = 0;
    Pixmap verify_{};
    bool verify_scene_ = std::getenv("ARTILLERY_VERIFY_SCENE") != nullptr;
    std::uint64_t scene_refreshes_ = 0, scene_pixels_ = 0, scene_mismatch_rows_ = 0;
    unsigned external_sounds_ = 0;
    bool external_music_ = false;
    FullSprite full_unit_[2][2];
    std::vector<FullSprite> full_hold_[80];  // left-facing frames then right-facing frames
    std::vector<FullSprite> full_shot_[80], full_unit_up_[2];
    std::vector<FullSprite> full_barrel_, full_mine_, full_mine_on_, full_arrow_[6], full_cloud_[3], full_flag_[6];
    std::vector<FullSprite> full_blast_, full_smoke_, full_walk_[2], full_air_[2];
    std::vector<std::array<double, 4>> smoke_clouds_;  // x, y, radius, age in drawn frames (render only)
    std::vector<double> last_unit_x_;
    bool full_unit_ready_ = false;
    bool external_sprites_ = false;
    SpriteSet sprites_ = SpriteSet::builtin();
    Atom delete_window_{};
    Palette palette_{};
    std::uint64_t scene_revision_ = std::numeric_limits<std::uint64_t>::max();
    Input input_{};
    std::array<bool, 256> key_down_{};
    bool running_ = true;
    bool arsenal_open_ = false;
    int announce_last_remaining_ = 0;
    std::size_t announce_unit_ = static_cast<std::size_t>(-1);
    long announce_until_ = 0;
    std::array<unsigned long, 6> shades_{};
    int arsenal_sel_ = 0, weapon_queue_ = 0;
    bool air_target_pending_ = false;
    int air_target_x_ = 0, air_target_y_ = 0;
    ControlMapper mapper_;
    Camera camera_{world_width, world_height};
    int view_width_ = world_width, view_height_ = world_height;
    std::uint32_t pad_buttons_ = 0;
    bool dragging_ = false;
    int mouse_x_ = 0, mouse_y_ = 0;
    std::uint64_t match_serial_ = 1, camera_serial_ = 0;
    std::size_t last_unit_ = 0;
    Phase last_phase_ = Phase::aiming;
};
}

int main(int argc, char** argv) {
    try {
        Config config;
        int frames = 0;
        std::string record_path, source_path, resource_root, manifest_path, session_dir;
        int view_width = world_width, view_height = world_height;
        bool playback = false, custom_config = false, sound = true, use_local_game = true;
        std::string map_path;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--mute") sound = false;
            else if (arg == "--no-resources") use_local_game = false;
            else if (arg == "--demo") { config.ai_first_team = true; custom_config = true; }
            else if (arg == "--hotseat") { config.ai_opponents = false; custom_config = true; }
            else if (arg == "--seed" && i + 1 < argc) {
                config.seed = static_cast<std::uint32_t>(std::stoul(argv[++i])); custom_config = true;
            } else if (arg == "--teams" && i + 1 < argc) {
                config.teams = std::stoi(argv[++i]); custom_config = true;
            } else if (arg == "--units" && i + 1 < argc) {
                config.units_per_team = std::stoi(argv[++i]); custom_config = true;
            } else if (arg == "--resources" && i + 1 < argc) resource_root = argv[++i];
            else if (arg == "--manifest" && i + 1 < argc) manifest_path = argv[++i];
            else if (arg == "--map" && i + 1 < argc) { map_path = argv[++i]; custom_config = true; }
            else if (arg == "--session-dir" && i + 1 < argc) session_dir = argv[++i];
            else if (arg == "--record" && i + 1 < argc) record_path = argv[++i];
            else if ((arg == "--replay" || arg == "--resume") && i + 1 < argc) {
                if (!source_path.empty()) throw std::invalid_argument("choose one replay or resume source");
                playback = arg == "--replay";
                source_path = argv[++i];
            }
            else if (arg == "--view" && i + 1 < argc) {
                const std::string value = argv[++i];
                const auto x = value.find('x');
                if (x == std::string::npos) throw std::invalid_argument("view must be WIDTHxHEIGHT");
                view_width = std::stoi(value.substr(0, x));
                view_height = std::stoi(value.substr(x + 1));
            }
            else if (arg == "--frames" && i + 1 < argc) frames = std::stoi(argv[++i]);
            else {
                std::cerr << "Usage: artillery_pc [--demo|--hotseat] [--seed N] [--teams 2..6] [--units 1..4] [--frames N] [--view WxH] [--mute] [--map PICTURE] [--resources ROOT --manifest FILE|--no-resources] [--session-dir DIR] [--record FILE] [--replay FILE|--resume FILE]\n";
                return 2;
            }
        }
        if (frames < 0) throw std::invalid_argument("frame limit must be nonnegative");
        if (playback && !record_path.empty())
            throw std::invalid_argument("playback cannot record a new session");
        if (!record_path.empty() && std::filesystem::exists(record_path))
            throw std::invalid_argument("recording destination already exists");
        std::optional<Replay> tape;
        if (!source_path.empty()) {
            if (custom_config) throw std::invalid_argument("replay defines its own match configuration");
            tape = load_replay_file(source_path);
            config = tape->config();
        }
        if (resource_root.empty() != manifest_path.empty())
            throw std::invalid_argument("provide both a resource root and manifest");
        // The product plays with the user's own game files: ARTILLERY_GAME_DIR (or the usual install folders) plus the
        // default manifest that ships with the engine. Nothing is copied; without a install the engine's own art is used.
        bool automatic = false;
        if (resource_root.empty() && use_local_game) {
            namespace fs = std::filesystem;
            std::vector<fs::path> roots;
            if (const char* dir = std::getenv("ARTILLERY_GAME_DIR")) roots.push_back(dir);
            if (const char* home = std::getenv("HOME")) {
                roots.push_back(fs::path(home) / "GOG Games/Worms Armageddon");
                roots.push_back(fs::path(home) / ".local/share/worms-armageddon");
            }
            std::vector<fs::path> manifests;
            if (const char* file = std::getenv("ARTILLERY_MANIFEST")) manifests.push_back(file);
            std::error_code ignored;
            const fs::path exe = fs::read_symlink("/proc/self/exe", ignored).parent_path();
            for (const char* rel : {"tools/gog-manifest.default.txt", "../tools/gog-manifest.default.txt",
                                     "../../engine/tools/gog-manifest.default.txt", "engine/tools/gog-manifest.default.txt"}) {
                manifests.push_back(fs::path(rel));
                manifests.push_back(exe / rel);
            }
            for (const auto& root : roots) {
                if (!fs::is_directory(root / "DATA", ignored)) continue;
                for (const auto& manifest : manifests)
                    if (fs::is_regular_file(manifest, ignored)) {
                        resource_root = root.string();
                        manifest_path = manifest.string();
                        automatic = true;
                        break;
                    }
                if (automatic) break;
            }
        }
        if (resource_root.empty() && use_local_game)
            std::cerr << "game files not found: showing the engine's own art (set ARTILLERY_GAME_DIR, "
                         "or pass --resources ROOT --manifest FILE)\n";
        ResourcePack resources;
        if (!resource_root.empty()) {
            try {
                resources = load_pc_resources(resource_root, manifest_path);
            } catch (const std::exception& error) {
                if (!automatic) throw;
                std::cerr << "local game files not used: " << error.what() << '\n';
            }
        }
        const bool menu_enabled = !custom_config && source_path.empty() && record_path.empty();
        if (!session_dir.empty() && (!menu_enabled || !std::filesystem::is_directory(session_dir)))
            throw std::invalid_argument("session directory requires menu mode and an existing directory");
        std::vector<std::uint8_t> custom_map;
        if (!map_path.empty()) {
            std::ifstream map_file(map_path, std::ios::binary);
            if (!map_file) throw std::invalid_argument("cannot open map picture");
            custom_map = terrain_mask_from_image(decode_picture(map_file));
        }
        Desktop desktop(config, std::move(tape), playback, std::move(record_path), sound,
                        std::move(resources), menu_enabled, std::move(session_dir), std::move(custom_map));
        if (!desktop.ready()) {
            std::cerr << "X11 display unavailable\n";
            return 1;
        }
        desktop.set_view(view_width, view_height);
        return desktop.run(frames);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
