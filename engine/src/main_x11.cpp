// SPDX-License-Identifier: MPL-2.0
#include "world.hpp"
#include "sprites.hpp"
#include "replay_file.hpp"
#include "audio_pc.hpp"
#include "resources_pc.hpp"

#include <sstream>
#include "menu.hpp"
#include "menu_layout.hpp"
#include "progress.hpp"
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
// The window is 960x540 like the reference capture. The simulation's world is 960x540 units at half the reference's
// scale, so a match is drawn at two picture pixels per unit (`zoom`) and the camera follows the action; the
// reference's own pictures then appear at their original pixel size. Presentation only: the simulation is untouched.
constexpr int screen_width = world_width;
constexpr int screen_height = world_height;   // no text strip above the map: the picture is the playfield, like the reference
constexpr int offset_y = 0;
constexpr double ground_depth = 9.0;  // world units from a unit's position down to the ground it stands on
constexpr int sky_above = 128;        // how far above the map the camera may look (256 reference pixels)
constexpr double pi = 3.14159265358979323846;

struct Palette {
    unsigned long sky, star, soil, rock, grass, water, panel, text, muted, accent;
    std::array<unsigned long, 6> teams;
    unsigned long soil_dark = 0, soil_light = 0, edge = 0;   // render-only terrain shading
};

// The scheme a match starts with: the game's Intermediate when installed, else our own.
std::size_t default_scheme(const std::vector<NamedScheme>& schemes) {
    for (std::size_t i = 0; i < schemes.size(); ++i)
        if (schemes[i].name == "Intermediate") return i;
    return schemes.empty() ? 0 : schemes.size() - 1;
}

class Desktop {
public:
    Desktop(Config config, std::optional<Replay> tape, bool playback, std::string record_path, bool sound, ResourcePack resources, bool menu_enabled, std::string session_dir, std::vector<std::uint8_t> custom_map, int zoom)
        : config_(custom_map.empty() ? config : [&] { config.arena = Arena::custom; return config; }()),
          zoom_(std::clamp(zoom, 1, 4)), themes_(resources.themes), custom_map_(std::move(custom_map)), match_(make_match()), tape_(std::move(tape)), record_path_(std::move(record_path)), audio_(sound),
          menu_(static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count())),
          menu_enabled_(menu_enabled), in_menu_(menu_enabled), session_dir_(std::move(session_dir)) {
        for (std::size_t i = 0; i < resources.sounds.size(); ++i) {
            if (resources.sounds[i].empty()) continue;
            audio_.replace_effect(static_cast<EventKind>(i), std::move(resources.sounds[i]));
            ++external_sounds_;
        }
        for (auto& [name, samples] : resources.cue_sounds) {
            const int ticks = static_cast<int>(samples.size() / audio_frames_per_tick) + 1;
            const int id = audio_.add_cue(std::move(samples));
            if (name == "step") cue_step_ = id;
            else if (name == "tick") cue_tick_ = id;
            else if (name == "select") cue_select_ = id;
            else if (name == "splash") cue_splash_ = id;
            else cues_[name] = {id, ticks};
            ++external_sounds_;
        }
        for (auto& [key, samples] : resources.weapon_sounds) {   // `<event>.<weapon>`: sounds that belong to one weapon
            const auto dot = key.find('.');
            const std::string event = key.substr(0, dot), name = key.substr(dot + 1);
            static const char* const events[] = {"launch", "bounce", "split", "explosion", "damage"};
            int kind = -1;
            for (int e = 0; e < 5; ++e) if (event == events[e]) kind = e;   // matches the first five EventKind values
            for (int w = 0; w < weapon_count && kind >= 0; ++w) {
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
        else if (!record_path_.empty()) { tape_.emplace(config_); tape_->set_map(match_map_); }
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
        scene_ = XCreatePixmap(display_, window_, world_width * zoom_, world_height * zoom_, depth);
        palette_ = {color("#182b43"), color("#7fadc4"), color("#426957"), color("#243a3e"),
                    color("#9abc81"), color("#315976"), color("#10202f"), color("#f2f0e9"),
                    color("#a9c1cb"), color("#f4ce7c"),
                    {color("#ffc660"), color("#83c9ed"), color("#e7827a"),
                     color("#a2d694"), color("#c6a1ef"), color("#e5a2ce")}};
        shades_ = {color("#b27a2c"), color("#3f84a8"), color("#a8443d"), color("#5d9a4e"), color("#7c5ab0"), color("#a95b8c")};
        black_ = color("#000000"); white_ = color("#f4f4f4"); red_ = color("#d83a3a"); grey_ = color("#9c9c9c");
        // The reference's team colours, in team order, as read from its labels.
        team_colors_ = {color("#ff8080"), color("#9c9cff"), color("#80ff80"), color("#ffff80"), color("#ff80ff"), color("#80ffff")};
        if (resources.background) prepare_background(*resources.background, resources.background_mode);
        if (!resources.unit_frames.empty() || !resources.blast_frames.empty() || !resources.walk_frames.empty())
            prepare_full_sprites(resources);
        for (const auto& [name, image] : resources.menu_images) menu_art_[name] = image;
        for (const auto& frame : resources.smoke_frames) full_smoke_.push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.ring_frames) full_ring_.push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.flame_frames) full_flame_.push_back(make_full(frame, 1.0, false));
        for (std::size_t i = 0; i < 4; ++i)
            for (const auto& frame : resources.word_frames[i]) full_word_[i].push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.barrel_frames) full_barrel_.push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.target_frames) full_target_.push_back(make_full(frame, 1.0, false));
        for (std::size_t kind = 0; kind < 3; ++kind) {
            for (const auto& frame : resources.crate_frames[kind]) full_crate_[kind].push_back(make_full(frame, 1.0, false));
            for (const auto& frame : resources.crate_fall_frames[kind]) full_crate_fall_[kind].push_back(make_full(frame, 1.0, false));
        }
        for (int c = 0; c < 3; ++c)
            if (!resources.cloud_frames[c].empty()) full_cloud_[c].push_back(make_full(resources.cloud_frames[c].front(), 1.0, false));
        for (int t = 0; t < 6; ++t)
            if (resources.flags[t]) full_flag_[t].push_back(make_full(*resources.flags[t], std::min(1.0, 18.0 / resources.flags[t]->width), false));
        for (int t = 0; t < 6; ++t) {
            for (const auto& frame : resources.arrow_frames[t]) full_arrow_[t].push_back(make_full(frame, 1.0, false));
            for (const auto& frame : resources.crosshair_frames[t]) full_crosshair_[t].push_back(make_full(frame, 1.0, false));
            for (const auto& frame : resources.grave_frames[t]) full_grave_[t].push_back(make_full(frame, 1.0, false));
        }
        for (const auto& frame : resources.charge_frames) full_charge_.push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.mine_frames) full_mine_.push_back(make_full(frame, 1.0, false));
        for (const auto& frame : resources.mine_on_frames) full_mine_on_.push_back(make_full(frame, 1.0, false));
        if (resources.soil) soil_ = texture(*resources.soil);
        menu_.set_game_maps(game_maps());
        rosters_ = resources.teams;
        menu_.set_schemes(resources.schemes, default_scheme(resources.schemes));
        for (const auto& frame : resources.water_frames) full_water_.push_back(make_full(frame, 1.0, false));
        if (!full_water_.empty()) water_fill_ = packed_pixel(resources.water_fill);
        prepare_shot_sprites(resources.shot_frames, full_shot_);
        prepare_shot_sprites(resources.hold_frames, full_hold_, true);
        // Pictures of the later weapons that are not one per weapon: walkers and worms face both ways.
        for (const auto& [key, frames] : resources.shot_frames) {
            const bool both = key == "mad_cow" || key == "cow_jump" || key == "frozen";
            if (!both && key != "ming_shard" && key != "mole_dig") continue;
            for (int facing = 0; facing < (both ? 2 : 1); ++facing)
                for (const auto& frame : frames) full_extra_[key].push_back(make_full(frame, 1.0, facing == 1));
        }
        prepare_icons(resources.icons);
        for (const auto& [role, font] : resources.fonts) {
            Face& f = faces_[role];
            f.index = font.index;
            f.line = font.line;
            for (const auto& glyph : font.glyphs) {
                f.glyphs.push_back(make_full(glyph.picture, 1.0, false));
                f.drop.push_back(glyph.drop);
            }
        }
        for (const char* name : {"wind_left", "wind_right"}) {
            const auto found = resources.icons.find(name);
            if (found != resources.icons.end()) wind_[name[5] == 'r'] = make_full(found->second, 1.0, false);
        }
        XMapWindow(display_, window_);
    }

    ~Desktop() {
        if (!display_) return;
        if (scene_image_) XDestroyImage(scene_image_);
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
    // The game's own text, for the names it shows.
    void set_strings(std::map<std::string, std::string> strings) { strings_ = std::move(strings); }
    // Where the installation keeps its speech banks (its DATA folder).
    void set_speech_root(std::string root) { speech_root_ = std::move(root); }
    // The installation itself, for pictures only some menu screens use.
    void set_art_root(std::string root) { art_root_ = std::move(root); }
    // A recording named on the command line belongs to the team its note records.
    void adopt_session(const std::string& recording) { session_ = SessionNote(read_replay_note(recording)); }
    // The installation's missions, and whether all of them may be chosen from the start.
    void set_missions(std::vector<MissionEntry> missions, bool unlocked) {
        missions_ = std::move(missions);
        unlocked_ = unlocked;
    }
    // Starts one mission at once, without the menu.
    bool start_mission(int number, bool training) {
        std::size_t index = 0;
        while (index < missions_.size() &&
               (missions_[index].mission.number != number || missions_[index].training != training)) ++index;
        if (index == missions_.size()) return false;
        load_options();  // the team and its progress decide the hints, and get the result
        load_missions();
        mission_ = index;
        configure_mission(index);
        begin_session(std::nullopt);
        match_ = make_match();
        in_menu_ = false;
        scene_revision_ = std::numeric_limits<std::uint64_t>::max();
        return true;
    }
    int run(int frame_limit) {
        using clock = std::chrono::steady_clock;
        auto previous = clock::now();
        double accumulator = 0;
        load_options();
        refresh_replays();
        load_campaign();
        load_missions();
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
                    tick_input.charging = tick_input.release = false;  // no shot with a weapon that is only passing by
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
                    tick_input.has_target = true;  // steer toward the pointer
                    tick_input.target_x = world_under_x(mouse_x_);
                    tick_input.target_y = world_under_y(mouse_y_);
                }
                if (in_menu_) {
                    audio_.tick({});
                } else {
                    const int before = visible_match().tick();
                    if (player_) player_->advance();
                    else if (!record_path_.empty()) tape_->advance(match_, tick_input);
                    else match_.step(tick_input);
                    record_campaign_result();
                    record_mission_result();
                    const auto& after = visible_match();
                    if (after.tick() != before && menu_.effects_enabled() && !player_) play_cues(after);
                    if (after.tick() != before) note_damage(after);
                    if (after.tick() != before) audio_.tick(menu_.effects_enabled() ? after.events() : std::vector<Event>{});
                    else audio_.tick({});
                }
                accumulator -= tick_seconds;
            }
            draw();
            ++frames;
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
        if (!record_path_.empty()) save_replay_file(record_path_, *tape_, match_, record_replaces_), write_replay_note();
        const auto& match = visible_match();
        std::cout << "PC frames=" << frames << " ticks=" << match.tick()
                  << " state=" << std::hex << match.state_hash() << std::dec;
        if (player_) std::cout << " replay=" << (player_->finished() ? "verified" : "partial");
        if (!record_path_.empty()) std::cout << " saved=" << record_path_;
        std::cout << " audio=" << (audio_.enabled() ? "on" : "off")
                  << " blocks=" << audio_.blocks() << " drops=" << audio_.drops()
                  << " external_sounds=" << external_sounds_ << " external_music=" << external_music_ << " external_sprites=" << external_sprites_ << " music_underruns=" << audio_.music_underruns()
                  << " external_background=" << !background_pixels_.empty()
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
    struct Texture {
        unsigned width = 0, height = 0;
        std::vector<unsigned long> pixels;
        std::vector<std::uint8_t> opaque;
        bool empty() const { return pixels.empty(); }
    };
    // The game's bitmap fonts. `top` is the top of the text line.
    struct Face { std::array<std::uint8_t, 256> index{}; int line = 0; std::vector<FullSprite> glyphs; std::vector<int> drop; };
    const Face* face(const std::string& role) const {
        const auto found = faces_.find(role);
        return found == faces_.end() ? nullptr : &found->second;
    }
    static int text_width(const Face& f, const std::string& message) {
        int width = 0;
        for (const unsigned char c : message) width += f.index[c] ? f.glyphs[f.index[c] - 1].width + 1 : f.line / 4;
        return std::max(0, width - 1);
    }
    void blit(const FullSprite& picture, int left, int top) {
        std::vector<XRectangle> moved;
        for (const auto& group : picture.groups) {
            moved.clear();
            for (const auto& r : group.rects)
                moved.push_back({static_cast<short>(left + r.x), static_cast<short>(top + r.y), r.width, r.height});
            XSetForeground(display_, gc_, group.color);
            XFillRectangles(display_, frame_, gc_, moved.data(), static_cast<int>(moved.size()));
        }
    }
    void write(const Face& f, int left, int top, const std::string& message) {
        for (const unsigned char c : message) {
            const unsigned glyph = f.index[c];
            if (!glyph) { left += f.line / 4; continue; }
            blit(f.glyphs[glyph - 1], left, top + f.drop[glyph - 1]);
            left += f.glyphs[glyph - 1].width + 1;
        }
    }
    // A HUD line in the game's font when there is one (centred on x if asked), else outlined in the X font.
    void label(const std::string& role, unsigned long ink, int x, int top, const std::string& message, bool centred = false) {
        if (const Face* f = face(role)) { write(*f, centred ? x - text_width(*f, message) / 2 : x, top, message); return; }
        outlined(ink, centred ? x - static_cast<int>(message.size()) * 3 : x, top + 12, message);
    }
    // A black box with a one pixel rounded border, the frame of every HUD element of the reference.
    void framed(unsigned long border, int left, int top, int width, int height) {
        rect(frame_, border, left + 1, top, width - 2, height);
        rect(frame_, border, left, top + 1, width, height - 2);
        rect(frame_, black_, left + 1, top + 1, width - 2, height - 2);
    }

    unsigned long packed_pixel(const Pixel& p) const {
        const Visual* visual = DefaultVisual(display_, DefaultScreen(display_));
        return visual_channel(p.red, visual->red_mask) | visual_channel(p.green, visual->green_mask) |
               visual_channel(p.blue, visual->blue_mask);
    }
    Texture texture(const Image& source) const {
        Texture out;
        out.width = source.width;
        out.height = source.height;
        out.pixels.reserve(source.pixels.size());
        out.opaque.reserve(source.pixels.size());
        for (const auto& p : source.pixels) {
            out.pixels.push_back(packed_pixel(p));
            out.opaque.push_back(p.alpha >= 128);
        }
        return out;
    }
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

    // The stored unit pictures look left: index 1 is the mirrored set for units facing right.
    void prepare_full_sprites(const ResourcePack& resources) {
        Visual* visual = DefaultVisual(display_, DefaultScreen(display_));
        if (!(visual->red_mask && visual->green_mask && visual->blue_mask))
            throw std::runtime_error("external images require a TrueColor X11 visual");
        for (const auto& frame : resources.blast_frames) full_blast_.push_back(make_full(frame, 1.0, false));
        for (int facing = 0; facing < 2; ++facing) {
            for (const auto& frame : resources.unit_frames) full_idle_[facing].push_back(make_full(frame, 1.0, facing > 0));
            for (const auto& frame : resources.walk_frames) full_walk_[facing].push_back(make_full(frame, 1.0, facing > 0));
            for (const auto& frame : resources.jump_frames) full_jump_[facing].push_back(make_full(frame, 1.0, facing > 0));
            for (const auto& frame : resources.fall_frames) full_fall_[facing].push_back(make_full(frame, 1.0, facing > 0));
            for (const auto& [name, frames] : resources.pose_frames)
                for (const auto& frame : frames) full_pose_[facing][name].push_back(make_full(frame, 1.0, facing > 0));
            for (const auto& frame : resources.fly_frames) full_fly_[facing].push_back(make_full(frame, 1.0, facing > 0));
            for (const auto& frame : resources.winner_frames) full_winner_[facing].push_back(make_full(frame, 1.0, facing > 0));
            for (std::size_t k = 0; k < 4; ++k)
                for (const auto& frame : resources.fidget_frames[k])
                    full_fidget_[k][facing].push_back(make_full(frame, 1.0, facing > 0));
        }
        external_sprites_ = true;
    }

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
        for (int w = 0; w < weapon_count; ++w) {
            std::string key = weapon_name(static_cast<Weapon>(w));
            for (auto& c : key) c = c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const auto found = shots.find(key);
            if (found == shots.end()) continue;
            for (int facing = 0; facing < (mirrored ? 2 : 1); ++facing)
                for (const auto& frame : found->second)
                    out[w].push_back(make_full(frame, 1.0, mirrored && facing == 1));
            external_sprites_ = true;
        }
    }

    void prepare_icons(const std::map<std::string, Image>& icons) {
        for (int w = 0; w < weapon_count; ++w) {
            std::string key = weapon_name(static_cast<Weapon>(w));
            for (auto& c : key) c = c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const auto found = icons.find(key);
            if (found != icons.end()) full_icon_[w].push_back(make_full(found->second, 1.0, false));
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

    // The backdrop is kept client side at picture resolution: the terrain is composed over it pixel by pixel.
    void prepare_background(const Image& source, BackgroundMode mode) {
        Visual* visual = DefaultVisual(display_, DefaultScreen(display_));
        if (!(visual->red_mask && visual->green_mask && visual->blue_mask))
            throw std::runtime_error("external images require a TrueColor X11 visual");
        const int width = world_width * zoom_, height = world_height * zoom_;
        background_pixels_.resize(static_cast<std::size_t>(width) * height);
        const double scale = std::max(width / static_cast<double>(source.width), height / static_cast<double>(source.height));
        const double crop_x = (source.width - width / scale) / 2;
        const double crop_y = (source.height - height / scale) / 2;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto sx = mode == BackgroundMode::tile ? static_cast<unsigned>(x) % source.width :
                    std::min(source.width - 1, static_cast<unsigned>(std::max(0.0, crop_x + x / scale)));
                const auto sy = mode == BackgroundMode::tile ? static_cast<unsigned>(y) % source.height :
                    std::min(source.height - 1, static_cast<unsigned>(std::max(0.0, crop_y + y / scale)));
                background_pixels_[static_cast<std::size_t>(y) * width + x] =
                    packed_pixel(source.pixels[static_cast<std::size_t>(sy) * source.width + sx]);
            }
        }
    }

    // The reference's scenery, rebuilt once per match from the chosen level theme: the sky gradient with the
    // theme's strip on the horizon, and the land exactly as the game lays it over a new map.
    void bake_scenery(const Match& match) {
        if (themes_.empty() || scenery_key_ == match.initial_cells()) return;
        scenery_key_ = match.initial_cells();
        const Theme& theme = theme_for(match.config().seed);
        const int z = zoom_, width = world_width * z, height = world_height * z;
        const std::size_t size = static_cast<std::size_t>(width) * height;

        background_pixels_.assign(size, 0);
        for (int y = 0; y < height; ++y) {
            const auto row = static_cast<std::size_t>(y) * theme.sky.height / height;
            const unsigned long colour = packed_pixel(theme.sky.pixels[row * theme.sky.width]);
            std::fill_n(background_pixels_.begin() + static_cast<std::ptrdiff_t>(y) * width, width, colour);
        }
        if (!theme.back.empty()) {
            const Image& back = theme.back.front();
            const int top = (world_height - 24) * z - static_cast<int>(back.height);
            for (int y = std::max(0, top); y < std::min(height, top + static_cast<int>(back.height)); ++y)
                for (int x = 0; x < width; ++x) {
                    const Pixel& p = back.pixels[static_cast<std::size_t>(y - top) * back.width + x % back.width];
                    if (p.alpha >= 128) background_pixels_[static_cast<std::size_t>(y) * width + x] = packed_pixel(p);
                }
        }

        // A map drawn the game's way is rebuilt at the game's resolution (a replay carries only its cells).
        std::optional<Land> drawn;
        const bool cave = match.config().arena == Arena::cavern;
        // A mission's land is its own coloured picture.
        std::optional<Image> painted;
        if (const MissionEntry* mission = mission_of(match); mission && mission->cells == *scenery_key_) {
            try {
                painted = load_pc_picture(mission->land_file);
            } catch (const std::exception& error) {
                std::cerr << "mission land not drawn: " << error.what() << '\n';
            }
        }
        if (given_map(match.config().arena) && game_maps() && !painted) {
            drawn = draw_land(match.config());
            if (land_cells(*drawn, cave) != *scenery_key_) drawn.reset();
        }
        exact_land_ = drawn.has_value() || painted.has_value();
        // Index into the drawn land for a picture pixel, or -1 outside it.
        const auto land_at = [&](int x, int y) -> long {
            const int px = x * 2 / z, py = y * 2 / z - 2 * land_top_row();
            return px < land_width && py >= 0 && py < land_height ? static_cast<long>(py) * land_width + px : -1;
        };
        const Terrain start(*scenery_key_);
        fill_fine(start, {0, 0, world_width, world_height});
        initial_fine_ = fine_;
        const Texture land = texture(theme.land), edges = texture(theme.edges);
        const int cap = static_cast<int>(edges.height);
        int first[128], last[128];  // opaque extent of each column of the two edge strips
        for (int c = 0; c < 128; ++c) {
            first[c] = cap; last[c] = -1;
            for (int y = 0; y < cap; ++y)
                if (edges.opaque[static_cast<std::size_t>(y) * edges.width + c]) { first[c] = std::min(first[c], y); last[c] = y; }
        }
        const int highest = *std::min_element(first, first + 64), lowest = *std::max_element(last + 64, last + 128);
        rim_colour_ = edges.pixels[128];
        land_.assign(size, 0);
        land_opaque_.assign(size, 0);
        const auto lay = [&](std::size_t at, int column, int row) {
            const std::size_t from = static_cast<std::size_t>(row) * edges.width + column;
            land_opaque_[at] = edges.opaque[from];
            land_[at] = edges.pixels[from];
        };
        for (int x = 0; x < width; ++x) {
            const int c = x & 63;
            const auto at = [&](int y) { return static_cast<std::size_t>(y) * width + x; };
            const auto ground = [&](int y) {
                if (!drawn) return initial_fine_[at(y)] != 0;
                const long i = land_at(x, y);
                if (i < 0) return cave && y * 2 / z < 2 * land_top_row();  // the rock above a cave
                return drawn->filled[static_cast<std::size_t>(i)] != 0;
            };
            for (int y = height - 1; y >= 0; --y) {
                if (!ground(y)) continue;
                const int bottom = y;
                while (y > 0 && ground(y - 1)) --y;
                const int top = y, length = bottom - top + 1;
                for (int row = top; row <= bottom; ++row) {
                    const std::size_t from = static_cast<std::size_t>(row % land.height) * land.width + x % land.width;
                    land_[at(row)] = land.pixels[from];
                    land_opaque_[at(row)] = land.opaque[from];
                }
                // Both edge strips reach at most half way into the run.
                if (top > 0)
                    for (int i = 0; i < std::min(cap, (length + 1) / 2); ++i) {
                        if (i < first[c] - highest) land_opaque_[at(top + i)] = 0;
                        else if (i < last[c] - highest) lay(at(top + i), c, i + highest);
                    }
                if (bottom < height - 1)
                    for (int k = 0; k < std::min(cap, length / 2) && lowest - k >= 0; ++k) {
                        if (lowest - k > last[64 + c]) land_opaque_[at(bottom - k)] = 0;
                        else if (lowest - k > first[64 + c]) lay(at(bottom - k), 64 + c, lowest - k);
                    }
            }
        }
        if (drawn) {
            // Bridges and objects go over the ground, then only what the game counts as solid stays visible.
            for (const auto& piece : drawn->pieces) {
                const Image& image = piece.kind == 3 ? theme.objects[static_cast<std::size_t>(piece.object)]
                                                     : theme.bridge[static_cast<std::size_t>(piece.kind)];
                const int w = static_cast<int>(image.width), h = static_cast<int>(image.height);
                for (int row = 0; row < h * z / 2; ++row)
                    for (int column = 0; column < w * z / 2; ++column) {
                        const int sx = column * 2 / z, sy = row * 2 / z;
                        const Pixel& p = image.pixels[static_cast<std::size_t>(sy) * w + (piece.mirrored ? w - 1 - sx : sx)];
                        const int dx = piece.x * z / 2 + column, dy = (piece.y / 2 + land_top_row()) * z + row;
                        if (p.alpha >= 128 && dx >= 0 && dx < width && dy >= 0 && dy < height)
                            land_[static_cast<std::size_t>(dy) * width + dx] = packed_pixel(p);
                    }
            }
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const long i = land_at(x, y);
                    land_opaque_[static_cast<std::size_t>(y) * width + x] =
                        i >= 0 ? drawn->mask[static_cast<std::size_t>(i)] != 0 : cave && y * 2 / z < 2 * land_top_row();
                }
        }
        if (painted) {
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const long i = land_at(x, y);
                    const std::size_t at = static_cast<std::size_t>(y) * width + x;
                    if (i < 0 || static_cast<std::size_t>(i) >= painted->pixels.size()) {
                        land_opaque_[at] = cave && y * 2 / z < 2 * land_top_row();
                        continue;
                    }
                    const Pixel& p = painted->pixels[static_cast<std::size_t>(i)];
                    land_opaque_[at] = p.alpha >= 128;
                    if (land_opaque_[at]) land_[at] = packed_pixel(p);
                }
        }
        added_ = land;  // girders laid during the match show the plain texture

        full_debris_.clear();
        for (const auto& frame : theme.debris) full_debris_.push_back(make_full(frame, 1.0, false));
    }

    // Damage events of this step, kept for the rising numbers (several hits in one blast add up).
    void note_damage(const Match& match) {
        while (!damage_notes_.empty() && (match.tick() - damage_notes_.front().tick > 90 || damage_notes_.front().tick > match.tick()))
            damage_notes_.erase(damage_notes_.begin());
        for (const auto& event : match.events()) {
            if (event.kind != EventKind::damage || event.amount <= 0 || event.team < 0) continue;
            const auto same = std::find_if(damage_notes_.begin(), damage_notes_.end(), [&](const DamageNote& n) {
                return n.tick == match.tick() && n.team == event.team && std::fabs(n.x - event.position.x) < 1.0;
            });
            if (same != damage_notes_.end()) same->amount += event.amount;
            else damage_notes_.push_back({event.position.x, event.position.y, event.amount, event.team, match.tick()});
        }
    }

    // The rim the reference paints around every hole: solid picture pixels within 5 of removed land.
    void mark_rims(int x0, int y0, int x1, int y1) {
        const int width = world_width * zoom_, height = world_height * zoom_;
        const int radius = std::max(1, static_cast<int>(std::lround(2.5 * zoom_)));
        rim_.resize(static_cast<std::size_t>(width) * height);
        for (int y = y0; y < y1; ++y) std::fill_n(rim_.begin() + static_cast<std::ptrdiff_t>(y) * width + x0, x1 - x0, 0);
        for (int y = std::max(0, y0 - radius); y < std::min(height, y1 + radius); ++y)
            for (int x = std::max(0, x0 - radius); x < std::min(width, x1 + radius); ++x) {
                const std::size_t at = static_cast<std::size_t>(y) * width + x;
                if (fine_[at] || !initial_fine_[at]) continue;
                const bool border = (x > 0 && fine_[at - 1]) || (x + 1 < width && fine_[at + 1]) ||
                                    (y > 0 && fine_[at - width]) || (y + 1 < height && fine_[at + width]);
                if (!border) continue;
                for (int dy = -radius; dy <= radius; ++dy)
                    for (int dx = -radius; dx <= radius; ++dx) {
                        const int px = x + dx, py = y + dy;
                        if (px >= x0 && px < x1 && py >= y0 && py < y1 && dx * dx + dy * dy <= radius * radius + radius)
                            rim_[static_cast<std::size_t>(py) * width + px] = 1;
                    }
            }
    }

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

    // The terrain at picture resolution, for the cells in `cells`: each simulation cell is zoom x zoom pixels, and at
    // 2x the diagonal steps are rounded (EPX) so edges read like pixel art instead of blocks.
    void fill_fine(const Terrain& terrain, Rect cells) {
        const int z = zoom_, width = world_width * z;
        fine_.resize(static_cast<std::size_t>(width) * world_height * z);
        const int cx0 = std::max(0, cells.x), cx1 = std::min(world_width, cells.x + cells.w);
        const int cy0 = std::max(0, cells.y), cy1 = std::min(world_height, cells.y + cells.h);
        for (int cy = cy0; cy < cy1; ++cy)
            for (int cx = cx0; cx < cx1; ++cx) {
                const bool p = terrain.solid(cx, cy);
                auto* out = &fine_[static_cast<std::size_t>(cy * z) * width + cx * z];
                if (z != 2 || exact_land_) {  // a drawn map has its own outline at picture resolution
                    for (int y = 0; y < z; ++y)
                        for (int x = 0; x < z; ++x) out[static_cast<std::size_t>(y) * width + x] = p;
                    continue;
                }
                const bool a = terrain.solid(cx, cy - 1), b = terrain.solid(cx + 1, cy),
                           c = terrain.solid(cx - 1, cy), d = terrain.solid(cx, cy + 1);
                out[0] = c == a && c != d && a != b ? a : p;
                out[1] = a == b && a != c && b != d ? b : p;
                out[width] = d == c && d != b && c != a ? c : p;
                out[width + 1] = b == d && b != a && d != c ? d : p;
            }
    }

    // Paint the world picture (world size times the zoom) into dst, limited to the world rectangle r.
    void render_scene(Drawable dst, Rect r) {
        const auto& match = visible_match();
        apply_theme(match.config().seed);
        const int z = zoom_, width = world_width * z, height = world_height * z;
        const int x0 = std::max(0, r.x) * z, x1 = std::min(world_width, r.x + r.w) * z;
        const int y0 = std::max(0, r.y) * z, y1 = std::min(world_height, r.y + r.h) * z;
        if (x0 >= x1 || y0 >= y1) return;
        const auto& terrain = match.terrain();
        const bool themed = !themes_.empty();
        bake_scenery(match);
        const int cap_depth = 3 * z, under_depth = z;  // own art
        const int reach = 6;  // world cells the shading and the crater rims look beyond r
        fill_fine(terrain, {r.x - reach, r.y - reach, r.w + 2 * reach, r.h + 2 * reach});
        if (themed) mark_rims(x0, y0, x1, y1);
        const auto solid = [&](int x, int y) {
            x = std::clamp(x, 0, width - 1);  // the map's side borders are not edges
            if (y < 0 || y >= height) return false;
            return fine_[static_cast<std::size_t>(y) * width + x] != 0;
        };
        if (!scene_image_) {
            const int screen = DefaultScreen(display_);
            scene_image_ = XCreateImage(display_, DefaultVisual(display_, screen), DefaultDepth(display_, screen), ZPixmap,
                                        0, nullptr, width, height, 32, 0);
            if (!scene_image_) throw std::runtime_error("cannot create X11 scene image");
            scene_image_->data = static_cast<char*>(std::calloc(height, scene_image_->bytes_per_line));
            if (!scene_image_->data) throw std::runtime_error("cannot allocate X11 scene image");
        }
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const std::size_t at = static_cast<std::size_t>(y) * width + x;
                unsigned long pixel;
                if (!fine_[at]) {
                    pixel = background_pixels_.empty() ? palette_.sky : background_pixels_[at];
                } else if (themed) {
                    const bool original = initial_fine_[at];
                    if (original && !land_opaque_[at]) pixel = background_pixels_[at];  // cut by the edge strip
                    else if (rim_[at]) pixel = rim_colour_;
                    else if (original) pixel = land_[at];
                    else pixel = added_.pixels[static_cast<std::size_t>(y % added_.height) * added_.width + x % added_.width];
                } else {
                    int up = 1, down = 1;  // distance to the first open pixel above and below
                    while (up <= cap_depth && solid(x, y - up)) ++up;
                    while (down <= under_depth && solid(x, y + down)) ++down;
                    const auto soil = [&] {
                        if (!soil_.empty()) return soil_.pixels[(y % soil_.height) * soil_.width + x % soil_.width];
                        if (y > 455 * z) return palette_.rock;
                        const int band = ((y / z + x / z / 28) / 9) % 3;  // soft diagonal bands
                        return band == 0 ? palette_.soil : band == 1 ? palette_.soil_dark : palette_.soil_light;
                    };
                    if (up <= cap_depth) {
                        pixel = palette_.grass;
                    } else if (down <= under_depth || !solid(x - z, y) || !solid(x + z, y)) {
                        pixel = palette_.edge;
                    } else {
                        pixel = soil();
                    }
                }
                XPutPixel(scene_image_, x, y, pixel);
            }
        XPutImage(display_, dst, gc_, scene_image_, x0, y0, x0, y0, x1 - x0, y1 - y0);
        if (background_pixels_.empty())
            for (int i = 0; i < 70; ++i) {  // own stars, only in the open sky
                const int x = ((i * 143 + 73) % world_width) * z, y = ((i * 89 + 31) % 230) * z;
                if (x >= x0 && x < x1 && y >= y0 && y < y1 && !solid(x, y)) rect(dst, palette_.star, x, y, i % 8 ? 1 : 2, i % 8 ? 1 : 2);
            }
        if (soil_.empty() && !themed) {
            // Seeded scenery for the engine's own art (render only): small crystals and rocks standing on the surface.
            std::uint32_t prop_state = match.config().seed * 2654435761u + 17u;
            for (int i = 0; i < 18; ++i) {
                prop_state = prop_state * 1664525u + 1013904223u;
                const int px = static_cast<int>((prop_state >> 8) % world_width);
                prop_state = prop_state * 1664525u + 1013904223u;
                const int tall = 5 + static_cast<int>((prop_state >> 12) % 9);
                const bool crystal = (prop_state >> 4) % 2 == 0;
                const int base = terrain.surface(px);
                if (base <= 20 || base >= world_height - 14) continue;
                for (int row = 0; row < tall; ++row) {
                    const int half = crystal ? (tall - row) / 3 : std::min(row + 1, 4);
                    const int py = (base - 1 - row) * z;
                    const int left = std::max(x0, (px - half) * z), right = std::min(x1, (px + half + 1) * z);
                    if (py < y0 || py >= y1 || left >= right) continue;
                    rect(dst, crystal ? palette_.star : palette_.rock, left, py, right - left, z);
                }
            }
        }
        const int water_top = std::max(y0, (world_height - 12) * z);
        if (water_top < y1) rect(dst, full_water_.empty() ? palette_.water : water_fill_, x0, water_top, x1 - x0, y1 - water_top);
    }

    // Repaint only what the last blasts changed (plus a one pixel margin for
    // the grass edge), or everything when the scene is new.
    void refresh_scene() {
        const auto& terrain = visible_match().terrain();
        Rect area{0, 0, world_width, world_height};
        const Rect dirty = terrain.dirty_rect();
        const bool partial = scene_revision_ != std::numeric_limits<std::uint64_t>::max() && !dirty.empty();
        if (partial) area = {dirty.x - 6, dirty.y - 6, dirty.w + 12, dirty.h + 12};  // shading looks a few units around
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
        const unsigned width = world_width * zoom_, height = world_height * zoom_;
        if (!verify_) verify_ = XCreatePixmap(display_, window_, width, height, DefaultDepth(display_, DefaultScreen(display_)));
        render_scene(verify_, {0, 0, world_width, world_height});
        XImage* a = XGetImage(display_, scene_, 0, 0, width, height, AllPlanes, ZPixmap);
        XImage* b = XGetImage(display_, verify_, 0, 0, width, height, AllPlanes, ZPixmap);
        if (a && b) {
            for (unsigned y = 0; y < height; ++y)
                if (std::memcmp(a->data + y * a->bytes_per_line, b->data + y * b->bytes_per_line,
                                static_cast<std::size_t>(width) * (a->bits_per_pixel / 8)) != 0)
                    ++scene_mismatch_rows_;
        }
        if (a) XDestroyImage(a);
        if (b) XDestroyImage(b);
    }

    // With the installation the menu wears the game's own backdrop, lettering and pictures.
    struct ReplayNote : SessionNote { std::string state, details; };
#include "menu_x11.inc"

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
        for (const auto& event : match.events())   // a unit lost at the bottom of the map went into the water
            if (cue_splash_ >= 0 && event.kind == EventKind::lost_unit && event.position.y >= match.water_level() - 8)
                audio_.play_cue(cue_splash_, static_cast<int>(event.position.x));
        const double x = units[active].position.x;
        if (cue_step_ >= 0 && units[active].grounded && std::fabs(x - cue_last_x_) > 0.05 && match.tick() - cue_step_tick_ >= 14) {
            audio_.play_cue(cue_step_, static_cast<int>(x));
            cue_step_tick_ = match.tick();
        }
        cue_last_x_ = x;
        const auto cue = [&](const char* name, double at) {
            const auto found = cues_.find(name);
            if (found != cues_.end()) audio_.play_cue(found->second.first, static_cast<int>(at));
            return found == cues_.end() ? 0 : found->second.second;
        };
        if (match.tick() < tool_sound_until_ - 600) tool_sound_until_ = 0;  // a new match
        if ((match.jetting() && !units[active].grounded) || match.digging()) {   // a tool's noise repeats while it works
            if (match.tick() >= tool_sound_until_) {
                const int length = cue(match.jetting() ? "jet" : (match.digging_with() == Weapon::drill ? "drill" : "torch"), x);
                tool_sound_until_ = match.tick() + std::max(1, length - 1);
            }
        }
        if (match.last_pickup().tick == match.tick() && match.tick()) cue("collect", match.last_pickup().position.x);
        if (match.sudden_death() && !heard_sudden_) cue("sudden", x);
        heard_sudden_ = match.sudden_death();
        int falling = 0;
        for (const auto& crate : match.crates()) falling += !match.terrain().solid(static_cast<int>(crate.position.x),
                                                                                static_cast<int>(crate.position.y) + 7);
        if (falling < crates_falling_ && !match.crates().empty()) cue("crate", match.crates().back().position.x);
        crates_falling_ = falling;
        play_speech(match);
        const int second = (match.turn_ticks() + 59) / 60;
        if (cue_tick_ >= 0 && match.config().mode != MatchMode::practice && match.phase() == Phase::aiming && second <= 5 &&
            second != cue_last_second_) {
            audio_.play_cue(cue_tick_, static_cast<int>(x));
            cue_last_second_ = second;
        }
    }

    // The teams' voices. Only reactions to what the simulation shows; one line at a time, the more urgent wins.
    void play_speech(const Match& match) {
        if (speech_root_.empty()) return;
        if (speech_match_ != match_serial_) {
            speech_match_ = match_serial_;
            voice_until_ = 0;
            blood_ = false;
            speech_turn_ = -1;
            bank_of_.clear();
            for (int team = 0; team < match.config().teams; ++team) {
                const std::string wanted = team_name(match, team);
                std::string bank;
                for (const auto& roster : rosters_)
                    if (roster.name == wanted) bank = roster.speech_bank;
                bank_of_.push_back(bank);
                if (voices_.count(bank)) continue;
                auto& cues = voices_[bank];
                for (auto& [name, samples] : load_pc_speech(speech_root_, bank)) {
                    const int length = static_cast<int>(samples.size() / audio_frames_per_tick) + 1;
                    try {
                        cues[name] = {audio_.add_cue(std::move(samples)), length};
                    } catch (const std::exception&) {
                        break;  // no room for more lines
                    }
                }
            }
        }
        const std::uint64_t tick = match.tick();
        const auto say = [&](int team, int urgency, std::initializer_list<const char*> choices, double x) {
            if (team < 0 || team >= static_cast<int>(bank_of_.size())) return;
            if (tick < voice_until_ && urgency <= voice_urgency_) return;
            const auto found = voices_.find(bank_of_[static_cast<std::size_t>(team)]);
            if (found == voices_.end()) return;
            const char* line = *(choices.begin() + (tick / 7 + static_cast<std::uint64_t>(team)) % choices.size());
            const auto cue = found->second.find(line);
            if (cue == found->second.end()) return;
            audio_.play_cue(cue->second.first, static_cast<int>(x));
            voice_until_ = tick + static_cast<std::uint64_t>(cue->second.second);
            voice_urgency_ = urgency;
        };
        const auto& unit = match.units()[match.active_unit()];
        const long turn = static_cast<long>(match.turns_taken()) * 64 + static_cast<long>(match.active_unit());
        if (turn != speech_turn_ && match.phase() == Phase::aiming) {
            speech_turn_ = turn;
            say(match.active_team(), 1, {"YESSIR", "HELLO", "ORDERS"}, unit.position.x);
        }
        for (const auto& event : match.events()) {
            const double x = event.position.x;
            switch (event.kind) {
            case EventKind::launch:
                if (event.weapon == Weapon::airstrike || event.weapon == Weapon::napalm || event.weapon == Weapon::mailstrike ||
                    event.weapon == Weapon::minestrike || event.weapon == Weapon::carpetbomb ||
                    event.weapon == Weapon::sheepstrike || event.weapon == Weapon::molesquadron || event.weapon == Weapon::mbbomb)
                    say(match.active_team(), 2, {"INCOMING", "TAKECOVER"}, x);
                else if (event.weapon == Weapon::charge || event.weapon == Weapon::cluster || event.weapon == Weapon::banana ||
                         event.weapon == Weapon::holy)
                    say(match.active_team(), 2, {"GRENADE", "WATCHTHIS"}, x);
                else if (event.weapon == Weapon::dynamite)
                    say(match.active_team(), 2, {"RUNAWAY", "LAUGH"}, x);
                else if (event.weapon == Weapon::shell || event.weapon == Weapon::missile || event.weapon == Weapon::mortar)
                    say(match.active_team(), 2, {"FIRE", "WATCHTHIS", "FIRE"}, x);
                else if (event.weapon == Weapon::firepunch) say(match.active_team(), 2, {"FIREBALL"}, x);
                else if (event.weapon == Weapon::dragonball) say(match.active_team(), 2, {"DRAGONPUNCH"}, x);
                else if (event.weapon == Weapon::kamikaze) say(match.active_team(), 2, {"KAMIKAZE"}, x);
                break;
            case EventKind::damage:
                if (event.team == match.active_team()) {
                    say(event.team, 3, {"OOPS", "BUMMER", "STUPID"}, x);
                } else if (!blood_) {
                    blood_ = true;
                    say(match.active_team(), 4, {"FIRSTBLOOD"}, x);
                } else if (match.friendly(event.team, match.active_team())) {
                    say(event.team, 3, {"TRAITOR"}, x);
                } else {
                    say(event.team, 3, {"OUCH", "OW1", "OW2", "OW3", "OOFF1", "REVENGE", "YOULLREGRETTHAT"}, x);
                }
                break;
            case EventKind::lost_unit:
                say(event.team, 5, {"BYEBYE", "OHDEAR", "NOOO", "UH-OH"}, x);
                break;
            case EventKind::jump: say(event.team, 0, {"JUMP1", "JUMP2"}, x); break;
            case EventKind::match_finished:
                if (match.winner() >= 0) say(match.winner(), 6, {"VICTORY", "PERFECT", "EXCELLENT"}, unit.position.x);
                break;
            default: break;
            }
        }
        if (tick && static_cast<std::uint64_t>(match.last_pickup().tick) == tick) say(match.last_pickup().team, 3, {"COLLECT"}, match.last_pickup().position.x);
    }

    // What an explosion leaves behind for a second or two, from the game's own pictures and only for show: a shock ring,
    // sparks falling, a shouted word and lingering smoke. Ages count drawn frames.
    template <typename X, typename Y> void draw_effects(const X& wx, const Y& wy, double art) {
        const auto frame_at = [](const std::vector<FullSprite>& frames, double along) -> const FullSprite& {
            return frames[std::min(frames.size() - 1, static_cast<std::size_t>(std::max(0.0, along) * frames.size()))];
        };
        for (auto& effect : effects_) {
            const double x = effect[0], y = effect[1], radius = effect[2], age = effect[3];
            const double size = std::clamp(radius / 25.0, 0.4, 2.0);
            if (!full_smoke_.empty())
                for (int k = 0; k < 14; ++k) {
                    const double progress = std::min(1.0, age / 95.0);
                    const double angle = k * 0.8976 + std::fmod(x * 0.013, 6.283);
                    const double reach = radius * (0.15 + 0.6 * std::min(1.0, progress * 2.0)) * (0.4 + 0.07 * k);
                    if (age < 6) break;  // the flash comes first
                    draw_full(frame_at(full_smoke_, progress * (0.7 + 0.05 * k)), wx(x + std::cos(angle) * reach * 1.1),
                              wy(y + std::sin(angle) * reach * 0.8 - radius * (0.35 + 0.9 * progress)), art * std::max(1.0, size));
                }
            if (!full_ring_.empty() && age < 20) draw_full(frame_at(full_ring_, age / 20.0), wx(x), wy(y), art * size);
            if (!full_flame_.empty() && age < 36)
                for (int k = 0; k < 7; ++k) {
                    const double angle = -3.14159 * (0.08 + 0.84 * ((k * 3) % 7) / 6.0);
                    const double speed = radius * (0.05 + 0.008 * (k % 4));
                    const double fx = x + std::cos(angle) * speed * age;
                    const double fy = y + std::sin(angle) * speed * age + radius * 0.0022 * age * age;
                    draw_full(full_flame_[(static_cast<std::size_t>(age) + static_cast<std::size_t>(k) * 5) % full_flame_.size()],
                              wx(fx), wy(fy), art * std::min(1.0, size));
                }
            const auto& word = full_word_[(static_cast<unsigned>(x) * 7u + static_cast<unsigned>(y) * 13u) % 4u];
            if (radius >= 14.0 && !word.empty() && age < 36)
                draw_full(frame_at(word, age / 36.0), wx(x), wy(y - radius * 0.3), art * std::clamp(size, 0.8, 1.4));
            effect[3] += 1.0;
        }
        effects_.erase(std::remove_if(effects_.begin(), effects_.end(),
                                      [](const std::array<double, 5>& e) { return e[3] >= 100.0; }),
                       effects_.end());
    }

    // A weapon as the game calls it, or by the engine's own name without its text file.
    std::string shown_name(Weapon weapon) const {
        static constexpr std::pair<Weapon, const char*> keys[] = {
            {Weapon::shell, "BAZOOKA"}, {Weapon::mortar, "MORTAR"}, {Weapon::charge, "GRENADE"},
            {Weapon::dynamite, "DYNAMITE"}, {Weapon::airstrike, "AIR_STRIKE"}, {Weapon::missile, "HOMING_MISSILE"},
            {Weapon::cluster, "CLUSTER_BOMB"}, {Weapon::banana, "BANANA_BOMB"}, {Weapon::holy, "HOLY_GRENADE"},
            {Weapon::superbanana, "SUPER_BANANA"}, {Weapon::mine, "MINE"}, {Weapon::sheep, "SHEEP"},
            {Weapon::supersheep, "SUPER_SHEEP"}, {Weapon::molotov, "PETROL_BOMB"}, {Weapon::oldwoman, "OLD_WOMAN"},
            {Weapon::donkey, "DONKEY"}, {Weapon::longbow, "LONGBOW"}, {Weapon::pigeon, "HOMING_PIGEON"},
            {Weapon::sheeplauncher, "SHEEP_LAUNCHER"}, {Weapon::shotgun, "SHOTGUN"}, {Weapon::handgun, "HANDGUN"},
            {Weapon::uzi, "UZI"}, {Weapon::minigun, "MINIGUN"}, {Weapon::firepunch, "FIRE_PUNCH"},
            {Weapon::dragonball, "DRAGON_BALL"}, {Weapon::kamikaze, "KAMIKAZE"}, {Weapon::prod, "PROD"},
            {Weapon::bat, "BASEBALL_BAT"}, {Weapon::axe, "AXE"}, {Weapon::napalm, "NAPALM_STRIKE"},
            {Weapon::mailstrike, "POSTAL_STRIKE"}, {Weapon::minestrike, "MINE_STRIKE"}, {Weapon::girder, "GIRDER"},
            {Weapon::blowtorch, "BLOW_TORCH"}, {Weapon::drill, "PNEUMATIC_DRILL"}, {Weapon::teleport, "TELEPORT"},
            {Weapon::jetpack, "JET_PACK"}, {Weapon::rope, "NINJA_ROPE"}, {Weapon::bungee, "BUNGEE"},
            {Weapon::parachute, "PARACHUTE"}, {Weapon::earthquake, "EARTH_QUAKE"}, {Weapon::armageddon, "ARMAGEDDON"},
            {Weapon::nuclear, "NUCLEAR_BOMB"}, {Weapon::scales, "SCALES"}, {Weapon::sanctuary, "SALLY_ARMY"},
            {Weapon::skip, "SKIP_GO"}, {Weapon::surrender, "SURRENDER"}, {Weapon::selectworm, "SELECT_WORM"},
            {Weapon::lowgravity, "LOWGRAVITY"}, {Weapon::fastwalk, "FASTWALK"}, {Weapon::laser, "LASERSIGHT"},
            {Weapon::invisible, "INVISIBILITY"}, {Weapon::suicidebomber, "SUICIDE_BOMBER"},
            {Weapon::molebomb, "MOLE_BOMB"}, {Weapon::flamethrower, "FLAME_THROWER"}, {Weapon::gascanister, "SKUNK"},
            {Weapon::magicbullet, "MAGIC_BULLET"}, {Weapon::madcow, "MAD_COW"}, {Weapon::mingvase, "MING_VASE"},
            {Weapon::carpetbomb, "CARPET_BOMB"}, {Weapon::sheepstrike, "SHEEP_STRIKE"},
            {Weapon::molesquadron, "MOLE_SQUADRON"}, {Weapon::mbbomb, "MB_BOMB"}, {Weapon::girderpack, "BRIDGEKIT"},
            {Weapon::freeze, "FREEZE"}, {Weapon::doubledamage, "DAMAGEX2"}};
        for (const auto& [which, key] : keys)
            if (which == weapon) {
                const auto found = strings_.find(std::string("GAME_LONG_") + key);
                if (found != strings_.end() && !found->second.empty()) return found->second;
            }
        return weapon_name(weapon);
    }

    // With the game's team file, players are its "N-UP" teams and the computer its "CPU N" ones.
    std::string unit_name(const Match& match, std::size_t i) const {
        const auto& units = match.units();
        static const char* const names[] = {"Pip", "Moss", "Ember", "Quill", "Brindle", "Nettle", "Tarn", "Wick",
                                           "Sorrel", "Fable", "Cobb", "Ash", "Larch", "Mote", "Rue", "Thistle",
                                           "Juno", "Bram", "Sedge", "Plover", "Vane", "Kestrel", "Dill", "Onyx"};
        int slot = 0;
        for (std::size_t j = 0; j < i; ++j) slot += units[j].team == units[i].team;
        const int team = units[i].team;
        if (const MissionEntry* mission = mission_of(match)) {
            const auto& names = mission->unit_names[static_cast<std::size_t>(team)];
            if (static_cast<std::size_t>(slot) < names.size() && !names[static_cast<std::size_t>(slot)].empty())
                return names[static_cast<std::size_t>(slot)];
        }
        const std::string wanted = team_name(match, team);
        for (const auto& roster : rosters_)
            if (roster.name == wanted && static_cast<std::size_t>(slot) < roster.worms.size() && !roster.worms[slot].empty())
                return roster.worms[static_cast<std::size_t>(slot)];
        return names[(team * 4 + slot) % 24];
    }

    // "1-UP", "2-UP" for the players and "CPU 1" onward for the computer's teams.
    std::string team_name(const Match& match, int team) const {
        const bool cpu = match.team_is_cpu(team);
        if (const MissionEntry* mission = mission_of(match))
            if (!mission->team_names[static_cast<std::size_t>(team)].empty())
                return mission->team_names[static_cast<std::size_t>(team)];
        int order = 1;  // this team's place among the teams of its kind
        for (int other = 0; other < team; ++other) order += match.team_is_cpu(other) == cpu;
        if (cpu) return "CPU " + std::to_string(order);
        // The players are the team that started the session and the ones after it in the file. An older save does
        // not say which team that was, so it gets no team's name.
        const std::string lead = session_team();
        if (lead.empty()) return "Player " + std::to_string(order);
        const auto found = std::find(players_.begin(), players_.end(), lead);
        if (found != players_.end())
            return players_[(static_cast<std::size_t>(found - players_.begin()) + static_cast<std::size_t>(order - 1)) % players_.size()];
        return order == 1 ? lead : std::to_string(order) + "-UP";
    }

    void outlined(unsigned long color, int x, int y, const std::string& message) {
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                if (dx || dy) text(black_, x + dx, y + dy, message);
        text(color, x, y, message);
    }

    // One of the small framed boxes over a unit (reference layout: 17 px high, grey border, black fill).
    void plate(int centre_x, int top, const std::string& message, int team) {
        const unsigned long ink = team_colors_[team % 6];
        if (const Face* f = face("team" + std::to_string(team % 6 + 1))) {
            const int width = text_width(*f, message) + 8;
            framed(grey_, centre_x - width / 2, top, width, 17);
            write(*f, centre_x - width / 2 + 4, top, message);
            return;
        }
        if (menu_font_) XSetFont(display_, gc_, menu_font_->fid);
        const int width = (menu_font_ ? XTextWidth(menu_font_, message.c_str(), static_cast<int>(message.size()))
                                      : static_cast<int>(message.size()) * 7) + 4;
        const int left = centre_x - width / 2;
        rect(frame_, grey_, left, top, width, 17);
        rect(frame_, black_, left + 1, top + 1, width - 2, 15);
        text(ink, left + 2, top + 13, message);
        if (default_font_) XSetFont(display_, gc_, default_font_->fid);
    }

    void draw() {
        if (in_menu_) { draw_menu(); return; }
        const auto& match = visible_match();
        if (scene_revision_ != match.terrain().revision()) refresh_scene();
        const int z = zoom_;
        const double art = z / 2.0;  // the reference's pictures are drawn at two picture pixels per world unit
        const int view_left = 0, view_width = screen_width, view_height = screen_height;
        const int cam_x = static_cast<int>(std::lround(camera_.origin().x * z));
        const int cam_y = static_cast<int>(std::lround(camera_.origin().y * z));
        const int above = std::max(0, -cam_y);  // open sky over the top of the map
        if (above) rect(frame_, background_pixels_.empty() ? palette_.sky : background_pixels_.front(), 0, 0, screen_width, above);
        XCopyArea(display_, scene_, frame_, gc_, cam_x, std::max(0, cam_y), screen_width, screen_height - above, 0, above);
        const auto wx = [&](double x) { return static_cast<int>(std::lround(x * z)) - cam_x; };
        const auto wy = [&](double y) { return static_cast<int>(std::lround(y * z)) - cam_y; };
        const auto px = [&](double length) { return static_cast<int>(std::lround(length * art)); };  // reference pixels
        const bool finished = match.phase() == Phase::finished;
        if (!full_debris_.empty()) {   // the theme's specks, falling and drifting with the wind behind the land
            std::uint32_t state = match.config().seed * 3266489917u + 11u;
            for (int i = 0; i < 45; ++i) {
                state = state * 1664525u + 1013904223u;
                const double x0 = static_cast<double>((state >> 7) % world_width);
                state = state * 1664525u + 1013904223u;
                const double y0 = static_cast<double>((state >> 7) % world_height);
                const double x = std::fmod(std::fmod(x0 + match.tick() * (0.04 + 0.03 * match.wind()), world_width) + world_width, world_width);
                const double y = std::fmod(y0 + match.tick() * (0.08 + 0.02 * (i % 4)), world_height);
                if (match.terrain().solid(static_cast<int>(x), static_cast<int>(y))) continue;
                draw_full(full_debris_[(match.tick() / 5 + i) % full_debris_.size()], wx(x), wy(y), art);
            }
        }
        if (!full_cloud_[0].empty() || !full_cloud_[1].empty() || !full_cloud_[2].empty()) {   // drifting clouds (render only)
            std::uint32_t cloud_state = match.config().seed * 2246822519u + 5u;
            for (int c = 0; c < 7; ++c) {
                cloud_state = cloud_state * 1664525u + 1013904223u;
                const int kind = static_cast<int>((cloud_state >> 10) % 3);
                const double base = static_cast<double>((cloud_state >> 8) % (world_width + 300));
                cloud_state = cloud_state * 1664525u + 1013904223u;
                const double height = -40.0 + static_cast<double>((cloud_state >> 9) % 140);
                if (full_cloud_[kind].empty()) continue;
                const double drift = match.tick() * (0.05 + 0.012 * match.wind());
                double cx = std::fmod(base + drift, world_width + 300.0);
                if (cx < 0) cx += world_width + 300.0;
                cx -= 150.0;
                if (match.terrain().solid(static_cast<int>(cx), static_cast<int>(height))) continue;
                draw_full(full_cloud_[kind][0], wx(cx), wy(height), art);
            }
        }
        std::string status;
        const auto& units = match.units();
        if (last_unit_x_.size() != units.size()) {
            last_unit_x_.assign(units.size(), -1e9);
            air_since_.assign(units.size(), -1);
            last_health_.assign(units.size(), 0);
            thrown_.assign(units.size(), 0);
        }
        for (std::size_t i = 0; i < units.size(); ++i) {
            const auto& u = units[i];
            if (u.health <= 0) {   // a gravestone stands where the unit fell, on whatever ground is left under it
                const auto& grave = full_grave_[u.team % 6];
                if (grave.empty()) continue;
                const int gx = static_cast<int>(u.position.x);
                for (int gy = std::max(0, static_cast<int>(u.position.y) - 6); gy < world_height - 30; ++gy)
                    if (match.terrain().solid(gx, gy)) {
                        // The picture's foot is 3 pixels below the middle of its canvas.
                        draw_full(grave[static_cast<std::size_t>(match.tick() / 4) % grave.size()], wx(u.position.x), wy(gy) - px(3), art);
                        break;
                    }
                continue;
            }
            const int x = wx(u.position.x);
            const auto team_color = team_colors_[u.team % 6];
            const bool active = i == match.active_unit() && match.phase() == Phase::aiming;
            const int facing = u.facing > 0 ? 1 : 0;
            const bool moved = last_unit_x_[i] > -1e8 && std::fabs(u.position.x - last_unit_x_[i]) > 0.01;
            const bool still = u.grounded && !moved;
            if (active && moved) acted_turn_ = match.turns_taken();  // the arrow goes once the player walks or jumps
            int centre = wy(u.position.y);  // the middle of the unit's picture
            if (!full_idle_[0].empty()) {
                centre = wy(u.position.y + ground_depth) - px(7);  // measured: 7 reference pixels above the ground
                const int tick = match.tick();
                if (u.grounded) air_since_[i] = -1;
                else if (air_since_[i] < 0 || tick < air_since_[i]) air_since_[i] = tick;
                if (u.health < last_health_[i]) thrown_[i] = tick + 1;  // a blow sends it tumbling until it lands
                else if (u.grounded && tick > thrown_[i] + 6) thrown_[i] = 0;
                last_health_[i] = u.health;
                const auto& pose = full_hold_[static_cast<int>(match.weapon())];
                const FullSprite* picture = nullptr;
                const bool won = match.phase() == Phase::finished && match.winner() >= 0 && match.friendly(u.team, match.winner());
                if (!u.grounded && thrown_[i] && !full_fly_[facing].empty())
                    picture = &full_fly_[facing][static_cast<std::size_t>(tick / 2 + static_cast<int>(i) * 9) % full_fly_[facing].size()];
                else if (won && u.grounded && !full_winner_[facing].empty())
                    picture = &full_winner_[facing][static_cast<std::size_t>(tick / 4 + static_cast<int>(i) * 3) % full_winner_[facing].size()];
                else if (!u.grounded && u.vertical_velocity < 0 && !full_jump_[facing].empty())
                    picture = &full_jump_[facing][std::min<std::size_t>(full_jump_[facing].size() - 1,
                                                  static_cast<std::size_t>((tick - air_since_[i]) / 3))];
                else if (!u.grounded && !full_fall_[facing].empty())
                    picture = &full_fall_[facing][static_cast<std::size_t>(tick / 6) % full_fall_[facing].size()];
                else if (moved && !full_walk_[facing].empty())
                    picture = &full_walk_[facing][static_cast<std::size_t>(std::fabs(u.position.x)) % full_walk_[facing].size()];
                else if (active && !pose.empty()) {  // aiming frames run from straight down to straight up
                    const std::size_t per_side = pose.size() / 2;
                    const double along = std::clamp((u.angle + 90.0) / 180.0, 0.0, 1.0);
                    picture = &pose[facing * per_side + static_cast<std::size_t>(std::lround(along * (per_side - 1)))];
                } else {  // breathing, forwards and back, each unit on its own beat
                    const std::size_t count = full_idle_[facing].size();
                    const std::size_t span = count > 1 ? 2 * count - 2 : 1;
                    const std::size_t beat = (static_cast<std::size_t>(tick) * 25 / 60 + i * 7) % span;
                    picture = &full_idle_[facing][beat < count ? beat : span - beat];
                    // Now and then a waiting unit blinks, scratches or looks around.
                    const int period = 420, since = (tick + static_cast<int>(i) * 137) % period;
                    const auto& fidget = full_fidget_[((tick + static_cast<int>(i) * 137) / period + static_cast<int>(i)) % 4][facing];
                    if (!fidget.empty() && since / 3 < static_cast<int>(fidget.size()))
                        picture = &fidget[static_cast<std::size_t>(since / 3)];
                }
                if (i == match.active_unit() && (match.jetting() || match.digging())) {   // at work with a tool
                    std::string name = "jet";
                    if (match.digging())
                        name = match.digging_with() == Weapon::drill ? "drill" :
                               (match.dig_direction().y < -0.2 ? "torch_up" : (match.dig_direction().y > 0.2 ? "torch_down" : "torch"));
                    const auto found = full_pose_[facing].find(name);
                    if (found != full_pose_[facing].end() && !found->second.empty())
                        picture = &found->second[static_cast<std::size_t>(tick / 3) % found->second.size()];
                    const auto flame = full_pose_[facing].find("jet_flame");
                    if (match.jetting() && !u.grounded && flame != full_pose_[facing].end() && !flame->second.empty())
                        draw_full(flame->second[static_cast<std::size_t>(tick / 3) % flame->second.size()], x - u.facing * px(5),
                                  centre + px(6), art);
                }
                if (const auto ice = full_extra_.find("frozen"); u.frozen && ice != full_extra_.end()) {
                    const std::size_t count = ice->second.size() / 2;
                    if (count) picture = &ice->second[static_cast<std::size_t>(facing) * count];
                }
                draw_full(*picture, x, centre, art);
                if (u.frozen && !full_extra_.count("frozen")) label("white", white_, x, centre - px(30), "frozen", true);
            } else {
                sprite(sprites_.unit_sprite(u.facing, (match.tick() / 9 + static_cast<int>(i) * 5) % 64 == 0), x, centre,
                       team_color, shades_[u.team], z);
            }
            last_unit_x_[i] = u.position.x;
            const int plates = centre - px(16);  // reference layout: name over health, just above the head
            plate(x, plates - 34, unit_name(match, i), u.team);
            plate(x, plates - 17, std::to_string(u.health), u.team);
            if (active && acted_turn_ != match.turns_taken() && match.charge() <= 0.0 && !full_arrow_[u.team % 6].empty()) {
                const auto& arrow = full_arrow_[u.team % 6];   // bobbing team-colour arrow over the name tag
                const int bob = px(4.0 * std::sin(match.tick() / 8.0));
                draw_full(arrow[static_cast<std::size_t>(match.tick() / 3) % arrow.size()], x, plates - 34 - px(29) + bob, art);
            }
            if (active && still && !weapon_needs_target(match.weapon())) {
                const double a = u.angle * pi / 180.0;
                const int tx = x + px(std::cos(a) * 94 * u.facing);  // measured: the sight sits 94 px from the unit
                const int ty = centre - px(std::sin(a) * 94);
                const auto& sight = full_crosshair_[u.team % 6];
                if (!sight.empty()) {
                    draw_full(sight[static_cast<std::size_t>(match.tick() / 3) % sight.size()], tx, ty, art);
                } else {  // ring with a cross, dark outline for contrast
                    for (const auto& [ink, thickness] : {std::pair<unsigned long, int>{black_, 4}, {red_, 2}}) {
                        XSetForeground(display_, gc_, ink);
                        XSetLineAttributes(display_, gc_, thickness, LineSolid, CapButt, JoinMiter);
                        XDrawArc(display_, frame_, gc_, tx - 9, ty - 9, 18, 18, 0, 360 * 64);
                        XDrawLine(display_, frame_, gc_, tx - 13, ty, tx + 13, ty);
                        XDrawLine(display_, frame_, gc_, tx, ty - 13, tx, ty + 13);
                    }
                    XSetLineAttributes(display_, gc_, 0, LineSolid, CapButt, JoinMiter);
                }
            }
        }
        for (const auto& mine : match.map_mines()) {  // rules 32: map mine drawing (blinks once armed)
            const int mx = wx(mine.position.x), my = wy(mine.position.y);
            const auto& pictures = mine.fuse >= 0 && !full_mine_on_.empty() ? full_mine_on_ : full_mine_;
            if (!pictures.empty()) {  // resting on the ground, 3 units below the simulated centre
                draw_full(pictures[static_cast<std::size_t>(match.tick() / 6) % pictures.size()], mx,
                          wy(mine.position.y + 3.0) - px(3), art);
                continue;
            }
            rect(frame_, palette_.muted, mx - 5 * z, my - 2 * z, 10 * z, 4 * z);
            if (mine.fuse < 0 || (mine.fuse / 6) % 2) rect(frame_, palette_.accent, mx - z, my - 4 * z, 3 * z, 3 * z);
        }
        for (const auto& crate : match.crates()) {   // rules 55: crates, under a parachute while they fall
            const auto kind = static_cast<std::size_t>(crate.kind);
            const auto& frames = !crate.landed && !full_crate_fall_[kind].empty() ? full_crate_fall_[kind] : full_crate_[kind];
            const int cx = wx(crate.position.x), cy = wy(crate.position.y);
            if (!frames.empty()) {  // the box sits low in its picture; its foot is 7 units below the centre
                draw_full(frames[static_cast<std::size_t>(match.tick() / 4) % frames.size()], cx, wy(crate.position.y + 7.0) - px(8), art);
                continue;
            }
            rect(frame_, kind == 1 ? white_ : palette_.muted, cx - 6 * z, cy - 6 * z, 12 * z, 12 * z);
            rect(frame_, palette_.accent, cx - 6 * z, cy - 2 * z, 12 * z, 3 * z);
        }
        if (const Pickup& taken = match.last_pickup(); taken.tick >= 0 && match.tick() - taken.tick < 90) {
            const std::string what = taken.kind == CrateKind::health
                ? "+" + std::to_string(match.config().scheme.crate_health) : shown_name(taken.content);
            label("team" + std::to_string(taken.team % 6 + 1), team_colors_[taken.team % 6], wx(taken.position.x),
                  wy(taken.position.y) - px(24) - (match.tick() - taken.tick) / 3, what, true);
        }
        for (const auto& target : match.targets()) {
            const int tx = wx(target.position.x), ty = wy(target.position.y);
            if (!full_target_.empty()) {  // the canvas centre is the object's position
                const FullSprite& sprite = full_target_[static_cast<std::size_t>(match.tick() / 4) % full_target_.size()];
                draw_full(sprite, tx, ty, art);
                continue;
            }
            for (int ring = 3; ring > 0; --ring) {
                const int r = px(ring * 5);
                XSetForeground(display_, gc_, ring % 2 ? red_ : white_);
                XFillArc(display_, frame_, gc_, tx - r, ty - r, static_cast<unsigned>(2 * r), static_cast<unsigned>(2 * r), 0, 360 * 64);
            }
        }
        for (const auto& barrel : match.barrels()) {  // rules 31: explosive barrel drawing
            const int bx = wx(barrel.position.x), by = wy(barrel.position.y);
            if (!full_barrel_.empty()) {  // the ground is one barrel radius (6 units) below the simulated centre
                draw_full(full_barrel_[static_cast<std::size_t>(match.tick() / 3) % full_barrel_.size()], bx,
                          wy(barrel.position.y + 6.0) - px(12), art);
                continue;
            }
            rect(frame_, palette_.muted, bx - 6 * z, by - 7 * z, 12 * z, 14 * z);
            rect(frame_, palette_.accent, bx - 6 * z, by - 3 * z, 12 * z, 3 * z);
            rect(frame_, palette_.accent, bx - 6 * z, by + 3 * z, 12 * z, 2 * z);
            rect(frame_, palette_.text, bx - 2 * z, by - z, 4 * z, 5 * z);
        }
        for (const auto& shot : match.projectiles()) {
            const auto& own = full_shot_[static_cast<int>(shot.weapon)];
            const char* extra = shot.weapon == Weapon::madcow ? (shot.part == 1 ? "cow_jump" : "mad_cow")
                              : shot.weapon == Weapon::mingvase && shot.part == 1 ? "ming_shard"
                              : shot.weapon == Weapon::molesquadron && shot.part == 1 ? "mole_dig" : nullptr;
            if (const auto found = extra ? full_extra_.find(extra) : full_extra_.end(); found != full_extra_.end()) {
                const bool walker = shot.weapon == Weapon::madcow;
                const std::size_t count = found->second.size() / (walker ? 2 : 1);
                if (count) {
                    const std::size_t first = walker && shot.walk_dir > 0 ? count : 0;
                    draw_full(found->second[first + static_cast<std::size_t>(shot.age / 3) % count], wx(shot.position.x),
                              wy(shot.position.y) - (walker ? px(8) : 0), art);
                    continue;
                }
            }
            if (!own.empty()) {
                std::size_t frame = static_cast<std::size_t>(shot.age / 2) % own.size();
                if (shot.weapon == Weapon::shell || shot.weapon == Weapon::mortar || shot.weapon == Weapon::missile) {
                    // one picture per heading, clockwise from straight up
                    const double turn = std::atan2(shot.velocity.x, -shot.velocity.y) / (2 * pi);
                    frame = static_cast<std::size_t>(std::lround((turn + 1.0) * own.size())) % own.size();
                }
                draw_full(own[frame], wx(shot.position.x), wy(shot.position.y), art);
                continue;
            }
            sprite(sprites_.projectile_sprite(shot.weapon), wx(shot.position.x), wy(shot.position.y), palette_.accent,
                   palette_.muted, z);
        }
        for (const auto& blast : match.blasts()) {
            if (!full_blast_.empty()) {
                // The flash and its orange rim; the stored disc is drawn for a 50 px crater.
                if (blast.ticks >= 18 && (effects_.empty() || effects_.back()[4] != static_cast<double>(match.tick())))
                    effects_.push_back({blast.position.x, blast.position.y, blast.radius, 0.0, static_cast<double>(match.tick())});
                const auto& frame = full_blast_[std::min<std::size_t>(full_blast_.size() - 1,
                                                  static_cast<std::size_t>(std::max(0, 19 - blast.ticks)) * full_blast_.size() / 19)];
                draw_full(frame, wx(blast.position.x), wy(blast.position.y), std::max(0.2, blast.radius * z / 50.0));
                continue;
            }
            const int radius = static_cast<int>(blast.radius * z * (19 - blast.ticks) / 18);
            circle(palette_.accent, wx(blast.position.x), wy(blast.position.y), std::max(1, radius));
            const double progress = (19 - blast.ticks) / 18.0;
            const int puff = std::max(2, static_cast<int>(blast.radius * z * 0.34 * (1.1 - 0.6 * progress)));
            for (int k = 0; k < 14; ++k) {
                const double angle = k * 0.4488 + std::fmod(blast.position.x * 0.013, 6.283);
                const double reach = blast.radius * (0.2 + 0.75 * progress) * (0.45 + 0.11 * (k % 5));
                circle(palette_.text, wx(blast.position.x + std::cos(angle) * reach),
                       wy(blast.position.y + std::sin(angle) * reach - blast.radius * 0.5 * progress), puff);
            }
            sprite(sprites_.blast_sprite(std::min(3, (19 - blast.ticks) / 5)), wx(blast.position.x), wy(blast.position.y),
                   palette_.accent, palette_.muted, std::max(1, static_cast<int>(blast.radius * z / 7)));
        }
        draw_effects(wx, wy, art);
        if (!player_ && !match.is_ai_turn() &&
            ((match.phase() == Phase::aiming && weapon_needs_target(match.weapon())) ||
             (match.phase() == Phase::projectile && weapon_steered(match.weapon())))) {
            if (match.weapon() == Weapon::girder && match.config().rules_version >= 56) {
                // The girder as it would be laid: green where it fits, red where it does not.
                const int gx = world_under_x(mouse_x_), gy = world_under_y(mouse_y_);
                const Vec2 along{std::cos(match.girder_angle()), std::sin(match.girder_angle())};
                const double half = match.girder_length() / 2.0, side = Match::girder_thickness / 2.0;
                XPoint corners[5];
                for (int i = 0; i < 4; ++i) {
                    const double a = (i == 1 || i == 2) ? half : -half, b = i >= 2 ? side : -side;
                    corners[i] = {static_cast<short>(wx(gx + along.x * a - along.y * b)),
                                  static_cast<short>(wy(gy + along.y * a + along.x * b))};
                }
                corners[4] = corners[0];
                XSetLineAttributes(display_, gc_, 2, LineSolid, CapRound, JoinRound);
                XSetForeground(display_, gc_, match.girder_fits(gx, gy) ? 0x40e040 : red_);
                XDrawLines(display_, frame_, gc_, corners, 5, CoordModeOrigin);
                XSetLineAttributes(display_, gc_, 0, LineSolid, CapButt, JoinMiter);
            } else {
                rect(frame_, palette_.accent, mouse_x_ - 1, 0, 3, screen_height);   // strike line
                rect(frame_, palette_.accent, mouse_x_ - 12, mouse_y_ - 1, 25, 3);
            }
        }
        if (match.parachuting() || match.on_bungee()) {   // own drawing of the canopy and the cord
            const Unit& u = match.units()[match.active_unit()];
            const int x = wx(u.position.x), y = wy(u.position.y);
            XSetLineAttributes(display_, gc_, 2, LineSolid, CapRound, JoinRound);
            if (match.on_bungee()) {
                XSetForeground(display_, gc_, 0xd0d0d0);
                XDrawLine(display_, frame_, gc_, wx(match.bungee_anchor().x), wy(match.bungee_anchor().y), x, y - px(6));
            } else {
                const int w = px(46), h = px(34), top = y - px(62);
                XSetForeground(display_, gc_, team_colors_[u.team % 6]);
                XFillArc(display_, frame_, gc_, x - w / 2, top, static_cast<unsigned>(w), static_cast<unsigned>(h), 0, 180 * 64);
                XSetForeground(display_, gc_, 0xd0d0d0);
                for (const int foot : {-w / 2, -w / 6, w / 6, w / 2})
                    XDrawLine(display_, frame_, gc_, x + foot, top + h / 2, x, y - px(10));
            }
            XSetLineAttributes(display_, gc_, 0, LineSolid, CapButt, JoinMiter);
        }
        const double risen = world_height - match.water_level();  // sudden death lifts the sea
        if (!full_water_.empty()) {   // the game's wave strip, four staggered rows and its fill colour below
            int bottom = view_height;
            for (int layer = 0; layer < 4; ++layer) {
                const auto& strip = full_water_[(match.tick() / 3 + layer * 3) % full_water_.size()];
                const int top = wy(world_height - 22.0 - risen) + px(layer * 20.0);
                const int width = std::max(1, px(strip.width));
                const int shift = static_cast<int>(((cam_x + layer * px(67)) % width + width) % width);
                for (int x = -shift; x < view_width; x += width)
                    draw_full(strip, x + width / 2, top + px(15), art);  // the wave starts 9 rows into the picture
                bottom = top + px(30);
            }
            if (bottom < view_height) rect(frame_, water_fill_, view_left, std::max(0, bottom), view_width, view_height - std::max(0, bottom));
        } else {   // Layered blue water in front of the playfield bottom, moving with the camera (own drawing, no game art).
            const unsigned long water_color[3] = {0x6470d2, 0x5058c0, 0x3c44a4};
            const double phase = match.tick() * 0.035;
            for (int layer = 0; layer < 3; ++layer) {
                const int base_y = wy(world_height - 22.0 - risen + layer * 14.0);
                for (int x = view_left; x < view_left + view_width; x += 3) {
                    const double wave = std::sin((x + cam_x) * 0.045 / art + phase * (layer % 2 ? -1.0 : 1.0) + layer * 1.7) * 3.5 * art;
                    const int top = std::max(0, base_y + static_cast<int>(std::lround(wave)));
                    if (top < view_height) rect(frame_, water_color[layer], x, top, 3, view_height - top);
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
            if (!match.sudden_death()) sudden_key_ = -1;
            else if (sudden_key_ < 0) sudden_key_ = turn_key;
            if (!finished && match.tick() - message_tick_ < 180 && match.phase() == Phase::aiming) {
                const std::string line = turn_key == sudden_key_ ? std::string("Sudden death!")
                    : unit_name(match, match.active_unit()) + " is ready to rumble";
                label("message" + std::to_string(match.active_team() % 6 + 1), team_colors_[match.active_team() % 6],
                      screen_width / 2, offset_y + 8, line, true);
            }
            // A mission's own messages, when their turn comes.
            if (const MissionEntry* mission = mission_of(match); mission && !finished && match.tick() - message_tick_ < 360) {
                int y = offset_y + 34;
                for (const auto& [turn, text_line] : story_)
                    if (turn == match.turns_taken() && y < offset_y + 110) {
                        label("white", palette_.text, screen_width / 2, y, text_line, true);
                        y += 18;
                    }
            }
        }
        if (session_ && session_->team.empty() && match.config().scenario && !player_ &&
            (finished || match.tick() - message_tick_ < 360))
            label("white", palette_.text, screen_width / 2, offset_y + 52, "Old save without a team: no medals", true);
        if (match.second_shot() && !finished)
            label("white", palette_.text, screen_width / 2, offset_y + 70, "1 Shot Remaining", true);
        if (finished) {
            status = match.winner() < 0 ? "Draw" : "Team " + std::to_string(match.winner() + 1) + " wins";
            if (match.config().scenario) status = match.winner() == 0 ? "Mission successful!" : "Mission failed";
            if (const MissionEntry* mission = mission_of(match); mission && match.winner() == 0 && !mission->success.empty())
                label("white", palette_.text, screen_width / 2, offset_y + 34, mission->success, true);
            if (const auto& scenario = match.config().scenario; scenario && scenario->time_limit) {
                const int tenths = match.elapsed_ticks() / 6;
                if (scenario->scored) status = "Time up: " + std::to_string(match.taken()) + " taken";
                else status = match.winner() == 0 ? "Completed in " + std::to_string(tenths / 10) + "." +
                                                        std::to_string(tenths % 10) + " s"
                                                  : "Training failed";
            }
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
        if (!finished && !debug_hud) {   // weapon name, beside the turn clock
            std::string name = shown_name(match.weapon());
            const Weapon current = match.weapon();
            if (match.config().rules_version >= 49 && (current == Weapon::charge || current == Weapon::cluster || current == Weapon::banana))
                name += "  " + std::to_string(match.fuse_choice() ? match.fuse_choice() : 3) + " sec";   // keys 1-5 set the fuse
            if (current == Weapon::madcow)
                name += "  herd of " + std::to_string(match.fuse_choice() ? match.fuse_choice() : 3);
            if (match.doubled()) name += "  damage x2";
            if (current == Weapon::jetpack && match.jet_fuel() > 0)
                name += "  fuel " + std::to_string(match.jet_tank() == 600 ? (match.jet_fuel() + 11) / 12 : (match.jet_fuel() + 9) / 10);
            label("white", palette_.text, 74, screen_height - 26, name);
        }
        // Damage taken rises from the unit and fades out of the way.
        for (const auto& note : damage_notes_) {
            const int age = match.tick() - note.tick;
            if (age < 0 || age > 90) continue;
            label("team" + std::to_string(note.team % 6 + 1), team_colors_[note.team % 6], wx(note.x),
                  wy(note.y) - px(60) - px(std::min(age, 45)), std::to_string(note.amount), true);
        }
        if (match.charge() > 0.0 && match.phase() == Phase::aiming && !full_charge_.empty()) {   // strength blobs along the aim
            const auto& u = match.units()[match.active_unit()];
            const double a = u.angle * pi / 180.0;
            const int cx = wx(u.position.x), cy = wy(u.position.y);
            const int blobs = static_cast<int>(std::ceil(match.charge() * static_cast<double>(full_charge_.size())));
            for (int i = 0; i < std::min<int>(blobs, static_cast<int>(full_charge_.size())); ++i) {
                const int away = 20 + i * 5;
                draw_full(full_charge_[static_cast<std::size_t>(i)], cx + px(std::cos(a) * away * u.facing), cy - px(std::sin(a) * away), art);
            }
        } else if (debug_hud || match.charge() > 0.0) {  // own power bar
            rect(frame_, palette_.rock, 16, 12, 160, 10);
            rect(frame_, palette_.accent, 16, 12, static_cast<int>(160 * match.charge()), 10);
        }
        {   // Team bars, clocks and wind gauge, placed as in the reference; render only.
            const int teams = match.config().teams;
            for (int t = 0; t < teams; ++t) {
                int total = 0;
                for (const auto& unit : match.units()) if (unit.team == t) total += std::max(0, unit.health);
                int full = std::max(1, match.config().units_per_team * match.config().scheme.energy);
                if (const auto& scenario = match.config().scenario) {   // the strongest team fills a whole bar
                    full = 1;
                    for (const auto& side : scenario->teams) {
                        int total = 0;
                        for (const auto& unit : side.units) total += unit.energy;
                        full = std::max(full, total);
                    }
                }
                const int y = screen_height - 19 - (teams - 1 - t) * 19;
                const int left = screen_width / 2 - 41;
                // The name's box grows to the left for the longer names of a mission's teams.
                int name_width = 37;
                for (int other = 0; other < teams; ++other)
                    if (const Face* f = face("team" + std::to_string(other % 6 + 1)))
                        name_width = std::max(name_width, text_width(*f, team_name(match, other)) + 8);
                framed(grey_, left + 37 - name_width, y, name_width, 16);
                label("team" + std::to_string(t % 6 + 1), team_colors_[t], left + 37 - name_width / 2, y, team_name(match, t), true);
                if (!full_flag_[t % 6].empty()) draw_full(full_flag_[t % 6][0], left + 49, y + 8, 1.0);
                framed(grey_, left + 61, y, 100, 16);
                rect(frame_, team_colors_[t], left + 63, y + 2, 96 * std::min(total, full) / full, 12);
            }
            if (match.config().mode != MatchMode::practice && !finished) {   // turn clock box, bottom left
                // While retreating the box counts the time left to get away.
                const int seconds = ((match.retreat_ticks() ? match.retreat_ticks() : match.turn_ticks()) + 59) / 60;
                const std::string digits = std::to_string(seconds);
                const int top = screen_height - 51;
                framed(team_colors_[match.active_team() % 6], 10, top, 56, 42);
                if (const Face* f = face(seconds <= 5 ? "timer_low" : "timer")) {
                    write(*f, 38 - text_width(*f, digits) / 2, top + 6, digits);
                } else {
                    if (title_font_) XSetFont(display_, gc_, title_font_->fid);
                    text(white_, seconds < 10 ? 32 : 26, top + 28, digits);
                    if (default_font_) XSetFont(display_, gc_, default_font_->fid);
                }
            }
            if (!finished) {   // match clock (mm:ss) above it
                // With a round time the clock counts down to sudden death, else up.
                const int total_seconds = match.round_ticks() >= 0 ? (match.round_ticks() + 59) / 60 : match.tick() / 60;
                char clock_text[16];
                std::snprintf(clock_text, sizeof clock_text, "%02d:%02d", total_seconds / 60 % 100, total_seconds % 60);
                framed(grey_, 15, screen_height - 73, 46, 17);
                label("grey", white_, 38, screen_height - 73, clock_text, true);
            }
            if (!finished) {   // wind gauge, bottom right: one half for each direction, filled from the middle
                const int left = screen_width - 190, top = screen_height - 20, mid = left + 90;
                framed(white_, left, top, 181, 17);
                rect(frame_, white_, mid, top + 1, 1, 15);
                const int length = static_cast<int>(std::lround(std::min(12.0, std::abs(match.wind())) * 88.0 / 12.0));
                const bool east = match.wind() >= 0;
                if (length > 0) {
                    const int x0 = east ? mid + 2 : mid - 1 - length;
                    const FullSprite& arrows = wind_[east];
                    if (!arrows.groups.empty()) {   // the game's arrow strip, sliding with the wind
                        XRectangle clip{static_cast<short>(x0), static_cast<short>(top + 2), static_cast<unsigned short>(length), 13};
                        XSetClipRectangles(display_, gc_, 0, 0, &clip, 1, Unsorted);
                        const int slide = static_cast<int>(match.tick() / 4 % 8);
                        blit(arrows, x0 - 8 + (east ? slide : 7 - slide), top + 2);
                        XSetClipMask(display_, gc_, None);
                    } else {
                        rect(frame_, red_, x0, top + 2, length, 13);
                    }
                }
            }
        }
        if (!finished && match.config().mode != MatchMode::practice) {   // turn announcement: "N-UP" plate for the first seconds of a turn
            if (match.turn_ticks() > announce_last_remaining_ || match.active_unit() != announce_unit_) announce_until_ = match.tick() + 120;
            announce_last_remaining_ = match.turn_ticks();
            announce_unit_ = match.active_unit();
            if (match.tick() < announce_until_ && !match.is_ai_turn()) {
                const int team = match.active_team();
                const std::string name = team_name(match, team);
                const int w = 150, x = screen_width / 2 - w / 2, y = offset_y + 40;
                rect(frame_, white_, x - 2, y - 2, w + 4, 28);
                rect(frame_, black_, x, y, w, 24);
                if (const Face* f = face("message" + std::to_string(team % 6 + 1))) {
                    write(*f, screen_width / 2 - text_width(*f, name) / 2, y, name);
                } else {
                    if (title_font_) XSetFont(display_, gc_, title_font_->fid);
                    text(team_colors_[team], x + 54, y + 18, name);
                    if (default_font_) XSetFont(display_, gc_, default_font_->fid);
                }
            }
        }
        if (arsenal_open_ && !finished) draw_arsenal(match);
        if (finished) {
            framed(grey_, 290, 200, 380, 52);
            label("white", palette_.accent, screen_width / 2, 208, status, true);
            label("grey", palette_.muted, screen_width / 2, 228, player_ ? "Replay complete" :
                  (record_path_.empty() ? "R restarts the match" : "Esc saves the recording"), true);
        }
        XCopyArea(display_, frame_, window_, gc_, 0, 0, screen_width, screen_height, 0, 0);
        XFlush(display_);
    }

    static std::filesystem::path note_path(std::filesystem::path replay) { return replay.replace_extension(".txt"); }
    // What a saved session was and whether it is over, so the list can say it without replaying every file.
    void write_replay_note() const {
        std::string title;
        if (const MissionEntry* entry = mission_of(match_)) title = (entry->training ? "Training: " : "Mission: ") + entry->name;
        else if (match_.config().mode == MatchMode::practice) title = "Practice range";
        else if (match_.config().mode == MatchMode::challenge) title = "Challenge";
        else title = std::to_string(match_.config().teams) + " teams, " + std::to_string(match_.config().units_per_team) +
                     " a side, " + (match_.config().ai_opponents ? "against the computer" : "local players");
        SessionNote note = session_ ? *session_ : SessionNote{};
        if (!session_) note.team = current_team();
        note.finished = match_.phase() == Phase::finished;
        note.title = title;
        std::ofstream(note_path(record_path_)) << note.write();
    }
    static ReplayNote read_replay_note(const std::filesystem::path& replay) {
        return ReplayNote{SessionNote::read(read_file_text(note_path(replay))), {}, {}};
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
        if (found.size() > 30) found.resize(30);  // the page shows the thirty most recent
        replay_notes_.clear();
        for (const auto& item : found) {
            try {
                const Replay replay = load_replay_file(item.second.string());
                ReplayNote note = read_replay_note(item.second);
                const Config& config = replay.config();
                if (note.title.empty())
                    note.title = std::string(mode_name(config.mode)) + ", " + std::to_string(config.teams) + " teams";
                const auto seconds = replay.ticks() / 60;
                char clock[16];
                std::snprintf(clock, sizeof clock, "%u:%02u", static_cast<unsigned>(seconds / 60), static_cast<unsigned>(seconds % 60));
                const auto written = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    item.first - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
                const std::time_t when = std::chrono::system_clock::to_time_t(written);
                char date[32] = "";
                if (const std::tm* local = std::localtime(&when)) std::strftime(date, sizeof date, "%d/%m %H:%M", local);
                note.state = std::string(note.finished ? "watch" : "continue") + "  " + date;
                note.details = std::to_string(config.teams) + " teams, " + clock + " played, saved " + date +
                               ", rules " + std::to_string(config.rules_version);
                if (!note.team.empty()) note.details += ". Started by " + note.team + ".";
                else if (config.scenario && !note.finished)
                    note.details += ". Its team was not recorded: finishing it gives no medals to any team.";
                items.push_back({note.title, note.state});
                replay_notes_.push_back(std::move(note));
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
            session_ = SessionNote(read_replay_note(path));  // names and medals follow who started it
            if (restored.phase() != Phase::finished) {
                tape_.emplace(std::move(tape));
                match_ = std::move(restored);
                config_ = tape_->config();
                record_path_ = path;
                record_replaces_ = true;
                campaign_mission_.reset();
                if (session_->campaign >= 0) campaign_mission_ = static_cast<std::size_t>(session_->campaign);
                mission_.reset();
                if (const MissionEntry* entry = mission_of(match_)) {
                    mission_ = static_cast<std::size_t>(entry - missions_.data());
                    config_entry_ = *mission_;
                    read_story(*entry, session_->failures);
                }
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
    std::filesystem::path progress_path() const { return std::filesystem::path(session_dir_) / "progress.txt"; }
    std::string current_team() const { return menu_.team() < players_.size() ? players_[menu_.team()] : "1-UP"; }
    // Who the match on screen belongs to: fixed when the session starts, empty when an older save does not say.
    std::string session_team() const { return session_ ? session_->team : current_team(); }
    void begin_session(std::optional<std::size_t> campaign) {
        SessionNote note;
        note.team = current_team();
        if (mission_ && !missions_[*mission_].training) note.failures = team_progress().failures(missions_[*mission_].mission.number);
        if (campaign) note.campaign = static_cast<int>(*campaign);
        session_ = note;
    }
    TeamProgress& team_progress() { return progress_.teams[current_team()]; }
    static std::string read_file_text(const std::filesystem::path& path) {
        std::ifstream in(path);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }
    void save_progress() {
        if (!session_dir_.empty()) std::ofstream(progress_path()) << progress_.write();
    }
    void load_missions() {
        players_.clear();
        for (const auto& roster : rosters_)
            if (!roster.cpu_level) players_.push_back(roster.name);
        std::size_t chosen = 0;
        for (std::size_t i = 0; i < players_.size(); ++i)
            if (players_[i] == saved_team_) chosen = i;
        menu_.set_teams(players_, chosen);
        campaign_size_ = 0;
        for (const auto& mission : missions_) campaign_size_ += !mission.training;
        if (!session_dir_.empty()) {
            progress_ = Progress::read(read_file_text(progress_path()));
            if (progress_.teams.empty()) adopt_old_records();
        }
        shown_team_ = menu_.team();
        show_missions();
    }
    // What the previous delivery kept (a count of missions won and the trainings' records) goes to the chosen team.
    void adopt_old_records() {
        const std::filesystem::path folder(session_dir_);
        std::ifstream won(folder / "missions.txt"), records(folder / "trainings.txt");
        std::size_t cleared = 0;
        if (won >> cleared)
            for (std::size_t i = 0; i < std::min<std::size_t>(cleared, 33); ++i) team_progress().mission_result(static_cast<int>(i) + 1, true);
        int number = 0, value = 0;
        while (records >> number >> value)
            if (number >= 1 && number <= 9) team_progress().trainings[number] = value;
    }
    void show_missions() {
        const TeamProgress& team = team_progress();
        const int open = team.missions_open(static_cast<int>(campaign_size_));
        basic_medal_needed_ = !unlocked_ && team.basic_medal() == Medal::none;
        std::vector<MenuEntry> missions, trainings;
        for (const auto& mission : missions_) {
            const int number = mission.mission.number;
            MenuEntry entry;
            entry.label = mission.name;
            if (!mission.training) {
                entry.detail = "difficulty " + std::to_string(mission.mission.difficulty);
                if (const int failures = team.failures(number))
                    entry.detail += ", " + std::to_string(failures) + (failures == 1 ? " defeat" : " defeats");
                entry.medal = static_cast<int>(team.mission_medal(number));
                entry.locked = !unlocked_ && number > open;
                missions.push_back(std::move(entry));
                continue;
            }
            const auto found = team.trainings.find(number);
            entry.locked = !unlocked_ && !team.training_open(number);
            if (number <= 9) {
                entry.detail = found == team.trainings.end() ? (entry.locked ? "Locked" : "Not completed")
                    : "Best " + std::to_string(found->second / 10) + "." + std::to_string(found->second % 10) + " s";
                const int block = (number - 1) / 3 + 1;  // a medal covers three steps
                entry.medal = static_cast<int>(team.basic_medal()) >= block ? block : 0;
            } else {
                entry.detail = found == team.trainings.end() ? "Not tried" : "Lasted " + std::to_string(found->second) + " s";
                entry.medal = static_cast<int>(team.training_medal(number));
            }
            trainings.push_back(std::move(entry));
        }
        menu_.set_missions(std::move(missions));
        menu_.set_trainings(std::move(trainings));
    }
    // A mission as this team meets it: after enough defeats the game adds hints and help.
    void configure_mission(std::size_t index) {
        const MissionEntry& entry = missions_[index];
        const Mission mission = parse_mission(entry.source, entry.training ? all_attempts
                                                                          : team_progress().failures(entry.mission.number));
        config_ = mission_config(mission, entry.cavern);
        config_entry_ = index;
        read_story(entry, team_progress().failures(entry.mission.number));
    }
    void read_story(const MissionEntry& entry, int failures) {
        story_.clear();
        if (entry.training) return;
        const Mission mission = parse_mission(entry.source, failures);
        for (const auto& [turn, number] : mission.story) {
            const auto found = strings_.find("EVENTTEXT_" + std::to_string(number));
            if (found != strings_.end()) story_.emplace_back(turn, found->second);
        }
    }
    void record_mission_result() {
        if (!mission_ || player_ || match_.phase() != Phase::finished) return;
        const MissionEntry& entry = missions_[*mission_];
        mission_.reset();
        const std::string owner = session_team();
        if (owner.empty()) {
            std::cout << "no medals: this save does not record which team started it" << std::endl;
            return;
        }
        TeamProgress& team = progress_.teams[owner];
        if (entry.training) {
            const int number = entry.mission.number;
            // A basic step counts when cleared, by its time; a timed event by how long it was survived.
            if (number <= 9 ? match_.winner() != 0 : match_.taken() == 0) return;
            if (!team.training_result(number, number <= 9 ? match_.elapsed_ticks() / 6 : match_.elapsed_ticks() / 60)) return;
        } else {
            team.mission_result(entry.mission.number, match_.winner() == 0);
            std::cout << "mission " << entry.mission.number << (match_.winner() == 0 ? " won by " : " lost by ") << owner << std::endl;
        }
        save_progress();
        show_missions();
    }
    // The same map setup, whatever the hints and help added after defeats.
    static bool same_setup(const Scenario& a, const Scenario& b) {
        if (a.time_limit != b.time_limit || a.teams.size() != b.teams.size()) return false;
        for (std::size_t t = 0; t < a.teams.size(); ++t) {
            if (a.teams[t].units.size() != b.teams[t].units.size()) return false;
            for (std::size_t n = 0; n < a.teams[t].units.size(); ++n) {
                const auto &x = a.teams[t].units[n], &y = b.teams[t].units[n];
                if (x.x != y.x || x.y != y.y || x.energy != y.energy) return false;
            }
        }
        return true;
    }
    // The mission a match was made from, also when it comes from a replay.
    const MissionEntry* mission_of(const Match& match) const {
        const auto& scenario = match.config().scenario;
        if (!scenario) return nullptr;
        for (const auto& entry : missions_)
            if (entry.mission.scenario == scenario || same_setup(*entry.mission.scenario, *scenario)) return &entry;
        return nullptr;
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

    std::filesystem::path options_path() const { return std::filesystem::path(session_dir_) / "options.txt"; }
    void load_options() {
        if (session_dir_.empty()) return;
        std::ifstream in(options_path());
        int volume = 0, effects = 0;
        if (in >> volume >> effects) menu_.set_options(volume, effects != 0);
        in.ignore();
        std::getline(in, saved_team_);
        saved_options_ = {menu_.music_volume(), menu_.effects_enabled()};
        apply_options();
    }

    void apply_options() {
        const std::pair<int, bool> now{menu_.music_volume(), menu_.effects_enabled()};
        const bool other_team = shown_team_ < players_.size() && menu_.team() != shown_team_;
        if (other_team) {
            shown_team_ = menu_.team();
            saved_team_ = current_team();
            show_missions();
        }
        if (!session_dir_.empty() && (now != saved_options_ || other_team)) {
            saved_options_ = now;
            std::ofstream(options_path()) << now.first << ' ' << (now.second ? 1 : 0) << '\n' << saved_team_ << '\n';
        }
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
        } else if (result.start || result.mission) {
            campaign_mission_ = result.campaign_mission;
            mission_ = result.mission;
            if (result.mission) configure_mission(*result.mission);
            else config_ = *result.start;
            begin_session(campaign_mission_);
            match_ = make_match();
            if (!session_dir_.empty()) {
                tape_.emplace(config_);
                tape_->set_map(match_map_);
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

    void key(KeySym key, bool down) {
        if (in_menu_) {
            if (!down) return;
            switch (key) {
            case XK_Up: menu_arrow(MenuKey::up); break;
            case XK_Down: menu_arrow(MenuKey::down); break;
            case XK_Left: menu_arrow(MenuKey::left); break;
            case XK_Right: menu_arrow(MenuKey::right); break;
            case XK_Prior: menu_scroll(-10); break;
            case XK_Next: menu_scroll(10); break;
            case XK_Home: menu_scroll(-1000); break;
            case XK_End: menu_scroll(1000); break;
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
                    save_replay_file(record_path_, *tape_, match_, record_replaces_), write_replay_note();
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
        // Backspace jumps straight up; pressed twice it flips backwards, as in the reference.
        case XK_BackSpace: if (down) input_.high_jump = true; break;
        case XK_Tab: set_pad(pad_r2, down); break;
        case XK_space: set_pad(pad_cross, down); break;
        case XK_w: case XK_W: if (down) input_.change_weapon = true; break;
        case XK_a: case XK_A: set_pad(pad_select, down); break;  // Select opens the arsenal
        // Enter jumps, as in the reference; in the weapon panel it confirms.
        case XK_Return: case XK_KP_Enter: set_pad(arsenal_open_ ? pad_cross : pad_triangle, down); break;
        case XK_F1: case XK_F2: case XK_F3: case XK_F4: case XK_F5: case XK_F6:
        case XK_F7: case XK_F8: case XK_F9: case XK_F10: case XK_F11: case XK_F12:
            if (down && !visible_match().is_ai_turn()) select_row(static_cast<int>(key - XK_F1) + 1);
            break;
        case XK_1: case XK_2: case XK_3: case XK_4: case XK_5:   // keyboard fuse length, 1 to 5 seconds, as in the reference
            if (down) { const int seconds = static_cast<int>(key - XK_1) + 1; mapper_.set_fuse(seconds); input_.fuse_seconds = seconds; }
            break;
        default: break;
        }
    }

    void set_pad(std::uint32_t bit, bool down) {
        pad_buttons_ = down ? (pad_buttons_ | bit) : (pad_buttons_ & ~bit);
        if (down) pad_tapped_ |= bit;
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
        pad.buttons = pad_buttons_ | pad_tapped_;  // a key pressed and released within one frame still counts
        pad_tapped_ = 0;
        if (dragging_) { pad.touches = 1; pad.touch_id = 1; pad.touch_x = mouse_x_; pad.touch_y = mouse_y_; }
        const auto out = mapper_.update(pad, ctx);
        const auto& match = visible_match();
        if (!in_menu_ && !player_ && match.phase() != Phase::finished) {
            merge_input(input_, out.input);
            if (out.fuse_seconds) input_.fuse_seconds = out.fuse_seconds;
        }
        if (!in_menu_ && !player_ && match.phase() != Phase::finished && !match.is_ai_turn()) {
            if (out.toggle_arsenal) {
                arsenal_open_ = !arsenal_open_;
                arsenal_sel_ = weapon_slot(match.weapon());
            } else if (arsenal_open_) {
                if (out.arsenal_dx || out.arsenal_dy) move_in_panel(out.arsenal_dx, out.arsenal_dy);
                if (out.click_down) choose_weapon(arsenal_sel_);
            }
        } else {
            arsenal_open_ = false;
        }
        if (air_ready) {  // Square+dpad moves the cursor, X calls the strike (same point as a click)
            mouse_x_ = std::clamp(mouse_x_ + out.cursor_dx, 0, screen_width - 1);
            mouse_y_ = std::clamp(mouse_y_ + out.cursor_dy, 0, screen_height - 1);
            if (out.target_confirm && visible_match().phase() == Phase::aiming) {
                air_target_x_ = world_under_x(mouse_x_);
                air_target_y_ = world_under_y(mouse_y_);
                air_target_pending_ = true;
            }
        }
        const double elapsed = camera_ns_ ? std::min(0.2, static_cast<double>(ctx.now_ns - camera_ns_) * 1e-9) : tick_seconds;
        camera_ns_ = ctx.now_ns;
        if (!in_menu_) camera_.pan(out.camera_dx, out.camera_dy);
        if (in_menu_) return;
        // The view stops at the rock above a cave instead of showing it.
        if (zoom_ > 1) camera_.set_sky(match.config().arena == Arena::cavern ? 24 - land_top_row() : sky_above);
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
        camera_.update(elapsed);
    }

    // Asks for the weapon in `target`; the cycle only stops on weapons the team can use.
    void choose_weapon(int target) {
        const auto& match = visible_match();
        const auto rules = match.config().rules_version;
        const int count = selectable_weapons(rules);
        arsenal_open_ = false;
        if (!match.available(selectable_weapon(rules, target))) return;
        int presses = 0;
        for (int slot = weapon_slot(match.weapon()); slot != target;) {
            slot = (slot + 1) % count;
            presses += match.available(selectable_weapon(rules, slot)) ? 1 : 0;
        }
        weapon_queue_ = presses;
        queued_slot_ = target;
    }

    // The weapon panel follows the reference: rows F1 to F12 plus an unlabelled row of utilities, five weapons a row,
    // packed to the left, in the bottom right corner. Entries are slots of the selection order, which is unchanged.
    static constexpr int panel_cell = 29, panel_columns = 6, panel_utility = 13;
    static std::vector<std::pair<int, std::vector<int>>> panel_rows(const Match& match) {
        const auto rules = match.config().rules_version;
        using W = Weapon;
        static const std::pair<W, int> order[] = {
            {W::shell, 1}, {W::missile, 1}, {W::mortar, 1}, {W::pigeon, 1}, {W::sheeplauncher, 1},
            {W::charge, 2}, {W::cluster, 2}, {W::banana, 2}, {W::axe, 2}, {W::earthquake, 2},
            {W::shotgun, 3}, {W::handgun, 3}, {W::uzi, 3}, {W::minigun, 3}, {W::longbow, 3},
            {W::firepunch, 4}, {W::dragonball, 4}, {W::kamikaze, 4}, {W::suicidebomber, 4}, {W::prod, 4},
            {W::dynamite, 5}, {W::mine, 5}, {W::sheep, 5}, {W::supersheep, 5}, {W::molebomb, 5},
            {W::airstrike, 6}, {W::napalm, 6}, {W::mailstrike, 6}, {W::minestrike, 6}, {W::molesquadron, 6},
            {W::blowtorch, 7}, {W::drill, 7}, {W::girder, 7}, {W::bat, 7}, {W::girderpack, 7},
            {W::rope, 8}, {W::bungee, 8}, {W::parachute, 8}, {W::teleport, 8}, {W::scales, 8},
            {W::superbanana, 9}, {W::holy, 9}, {W::flamethrower, 9}, {W::sanctuary, 9}, {W::mbbomb, 9},
            {W::molotov, 10}, {W::gascanister, 10}, {W::mingvase, 10}, {W::sheepstrike, 10}, {W::carpetbomb, 10},
            {W::madcow, 11}, {W::oldwoman, 11}, {W::donkey, 11}, {W::nuclear, 11}, {W::armageddon, 11},
            {W::skip, 12}, {W::surrender, 12}, {W::selectworm, 12}, {W::freeze, 12}, {W::magicbullet, 12}, {W::burst, 12},
            {W::jetpack, panel_utility}, {W::lowgravity, panel_utility}, {W::fastwalk, panel_utility},
            {W::laser, panel_utility}, {W::invisible, panel_utility}, {W::doubledamage, panel_utility}};
        std::vector<std::pair<int, std::vector<int>>> rows;
        const int count = selectable_weapons(rules);
        for (const auto& [weapon, row] : order) {
            const int slot = weapon_slot(weapon);
            if (slot >= count || selectable_weapon(rules, slot) != weapon) continue;  // not in these rules
            if (match.ammo(weapon) == 0) continue;  // the team does not have it
            if (rows.empty() || rows.back().first != row) rows.push_back({row, {}});
            rows.back().second.push_back(slot);
        }
        return rows;
    }
    // Top left corner of the panel for `rows` weapon rows (one more row below holds the name).
    static std::pair<int, int> panel_origin(std::size_t rows) {
        return {screen_width - 12 - (panel_columns + 1) * panel_cell, screen_height - 25 - static_cast<int>(rows + 1) * panel_cell};
    }
    int panel_slot_at(int x, int y) const {  // the weapon under the pointer, or -1
        const auto rows = panel_rows(visible_match());
        const auto [left, top] = panel_origin(rows.size());
        if (x < left + panel_cell || y < top) return -1;
        const std::size_t row = static_cast<std::size_t>((y - top) / panel_cell), column = static_cast<std::size_t>((x - left) / panel_cell - 1);
        return row < rows.size() && column < rows[row].second.size() ? rows[row].second[column] : -1;
    }
    void move_in_panel(int dx, int dy) {
        const auto rows = panel_rows(visible_match());
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const auto& slots = rows[r].second;
            const auto found = std::find(slots.begin(), slots.end(), arsenal_sel_);
            if (found == slots.end()) continue;
            const int size = static_cast<int>(slots.size()), total = static_cast<int>(rows.size());
            const int column = static_cast<int>(found - slots.begin());
            if (dx) arsenal_sel_ = slots[static_cast<std::size_t>(((column + dx) % size + size) % size)];
            if (dy) {
                const auto& next = rows[static_cast<std::size_t>(((static_cast<int>(r) + dy) % total + total) % total)].second;
                arsenal_sel_ = next[static_cast<std::size_t>(std::min(column, static_cast<int>(next.size()) - 1))];
            }
            return;
        }
    }
    void select_row(int key_row) {  // F1..F12: the next weapon of that row, from the one already chosen
        const auto& match = visible_match();
        const int chosen = weapon_queue_ > 0 ? queued_slot_ : weapon_slot(match.weapon());
        for (const auto& [row, slots] : panel_rows(match)) {
            if (row != key_row) continue;
            const auto found = std::find(slots.begin(), slots.end(), chosen);
            const std::size_t first = found == slots.end() ? 0 : static_cast<std::size_t>(found - slots.begin()) + 1;
            for (std::size_t n = 0; n < slots.size(); ++n) {
                const int slot = slots[(first + n) % slots.size()];
                if (!match.available(selectable_weapon(match.config().rules_version, slot))) continue;
                choose_weapon(slot);
                break;
            }
        }
    }

    void draw_arsenal(const Match& match) {
        const auto rows = panel_rows(match);
        const auto [left, top] = panel_origin(rows.size());
        const int width = (panel_columns + 1) * panel_cell;
        const int height = static_cast<int>(rows.size() + 1) * panel_cell;
        rect(frame_, grey_, left - 1, top - 1, width + 2, height + 2);
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const int y = top + static_cast<int>(r) * panel_cell;
            for (int c = 0; c <= panel_columns; ++c) rect(frame_, black_, left + c * panel_cell, y, panel_cell - 1, panel_cell - 1);
            if (rows[r].first != panel_utility) label("small_grey", grey_, left + 3, y + 3, "F" + std::to_string(rows[r].first));
            for (std::size_t c = 0; c < rows[r].second.size(); ++c) {
                const int slot = rows[r].second[c], x = left + static_cast<int>(c + 1) * panel_cell;
                const auto weapon = selectable_weapon(match.config().rules_version, slot);
                const auto& icon = full_icon_[static_cast<int>(weapon)];
                if (!icon.empty()) draw_full(icon.front(), x + panel_cell / 2, y + panel_cell / 2, 1.0);
                else text(white_, x + 3, y + 18, shown_name(weapon).substr(0, 3));
                // Turns still to wait, or how many are left.
                if (const int wait = match.delay_left(weapon)) label("small", palette_.accent, x + 2, y + 14, "+" + std::to_string(wait));
                else if (match.ammo(weapon) < unlimited_ammo)
                    label("small", white_, x + panel_cell - 9, y + 14, std::to_string(match.ammo(weapon)));
            }
        }
        for (std::size_t r = 0; r <= rows.size(); ++r)   // grid over the pictures, which are a little larger than a cell
            rect(frame_, grey_, left - 1, top + static_cast<int>(r) * panel_cell - 1, width + 1, 1);
        for (int c = 0; c <= panel_columns + 1; ++c)
            rect(frame_, grey_, left + c * panel_cell - 1, top - 1, 1, height - panel_cell + 1);
        for (std::size_t r = 0; r < rows.size(); ++r)
            for (std::size_t c = 0; c < rows[r].second.size(); ++c)
                if (rows[r].second[c] == arsenal_sel_) {
                    XSetForeground(display_, gc_, arsenal_sel_ == weapon_slot(match.weapon()) ? white_ : palette_.accent);
                    XDrawRectangle(display_, frame_, gc_, left + static_cast<int>(c + 1) * panel_cell, top + static_cast<int>(r) * panel_cell,
                                   panel_cell - 2, panel_cell - 2);
                }
        const int y = top + static_cast<int>(rows.size()) * panel_cell;
        rect(frame_, black_, left, y, width - 1, panel_cell - 1);
        const std::string name = shown_name(selectable_weapon(match.config().rules_version, arsenal_sel_));
        label("small", white_, left + width / 2, y + 9, name, true);
    }

    void arsenal_click(int x, int y) {
        const int slot = panel_slot_at(x, y);
        if (slot >= 0) { arsenal_sel_ = slot; choose_weapon(slot); return; }
        arsenal_open_ = false;
    }

    int world_under_x(int screen_x) const { return static_cast<int>(std::lround(camera_.origin().x + static_cast<double>(screen_x) / zoom_)); }
    int world_under_y(int screen_y) const { return static_cast<int>(std::lround(camera_.origin().y + static_cast<double>(screen_y) / zoom_)); }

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
                else if (arsenal_open_) {
                    const int slot = panel_slot_at(mouse_x_, mouse_y_);
                    if (slot >= 0) arsenal_sel_ = slot;
                }
            } else if (event.type == ButtonPress && in_menu_ && (event.xbutton.button == Button4 || event.xbutton.button == Button5)) {
                menu_scroll(event.xbutton.button == Button4 ? -1 : 1);
            } else if (event.type == ButtonPress && event.xbutton.button == Button1) {
                mouse_x_ = event.xbutton.x;
                mouse_y_ = event.xbutton.y;
                if (in_menu_) menu_pointer(event.xbutton.x, event.xbutton.y, true);
                else if (arsenal_open_) arsenal_click(event.xbutton.x, event.xbutton.y);
                else if (!player_ && visible_match().phase() == Phase::aiming &&
                         weapon_needs_target(visible_match().weapon()) && !visible_match().is_ai_turn()) {
                    air_target_x_ = world_under_x(event.xbutton.x);
                    air_target_y_ = world_under_y(event.xbutton.y);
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
    int zoom_ = 2;
    std::shared_ptr<MusicStream> music_;
    int applied_volume_ = 35;
    std::pair<int, bool> saved_options_{35, true};
    std::vector<Theme> themes_;
    std::vector<TeamRoster> rosters_;
    std::vector<std::string> players_;  // names of the teams in the file that a person plays
    std::optional<SessionNote> session_;  // who the current match belongs to
    std::vector<std::uint8_t> custom_map_;  // --map picture
    std::vector<std::uint8_t> match_map_;   // the map of the current match when it is not an own arena
    bool game_maps() const { return !themes_.empty() && !themes_.front().shapes.objects.empty(); }
    const Theme& theme_for(std::uint32_t seed) const { return themes_[seed % themes_.size()]; }
    Land draw_land(const Config& config) const {
        return generate_land(land_settings(game_land_seed(config.seed), config.arena == Arena::cavern),
                             theme_for(config.seed).shapes);
    }
    Match make_match() {
        match_map_ = custom_map_;
        if (config_.scenario && config_entry_ < missions_.size()) match_map_ = missions_[config_entry_].cells;
        if (match_map_.empty() && given_map(config_.arena)) {
            if (game_maps()) match_map_ = land_cells(draw_land(config_), config_.arena == Arena::cavern);
            else config_.arena = Arena::rolling;
        }
        return match_map_.empty() ? Match(config_) : Match(config_, match_map_);
    }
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
    std::vector<MissionEntry> missions_;
    std::map<std::string, std::string> strings_;
    std::string speech_root_;
    std::map<std::string, std::map<std::string, std::pair<int, int>>> voices_;  // bank, line: cue and ticks
    std::vector<std::string> bank_of_;  // by team
    unsigned speech_match_ = ~0u;
    std::uint64_t voice_until_ = 0;
    int voice_urgency_ = 0;
    long speech_turn_ = -1;
    bool blood_ = false;
    std::optional<std::size_t> mission_;
    std::size_t campaign_size_ = 0, config_entry_ = 0, shown_team_ = ~std::size_t{0};
    Progress progress_;
    std::string saved_team_;
    std::vector<std::pair<int, std::string>> story_;  // the current mission's messages by turn
    bool basic_medal_needed_ = false;
    bool unlocked_ = false;
    unsigned session_count_ = 0;
    Display* display_ = nullptr;
    Window window_{};
    GC gc_{};
    XFontStruct* default_font_ = nullptr;
    XFontStruct* menu_font_ = nullptr;
    XFontStruct* title_font_ = nullptr;
    Pixmap frame_{};
    Pixmap scene_{};
    std::vector<unsigned long> background_pixels_;  // world size times the zoom
    std::shared_ptr<const std::vector<std::uint8_t>> scenery_key_;  // the map the two layers below were baked for
    std::vector<unsigned long> land_;
    bool exact_land_ = false;
    std::vector<std::uint8_t> land_opaque_, initial_fine_, rim_;
    Texture added_;
    unsigned long rim_colour_ = 0, water_fill_ = 0;
    std::vector<FullSprite> full_water_, full_debris_;
    std::map<std::string, Face> faces_;
    struct DamageNote { double x, y; int amount, team, tick; };
    std::vector<DamageNote> damage_notes_;
    std::vector<FullSprite> full_charge_, full_grave_[6];
    FullSprite wind_[2];  // left, right
    Texture soil_;
    std::vector<std::uint8_t> fine_;                // terrain at picture resolution
    XImage* scene_image_ = nullptr;
    std::map<std::string, Image> menu_art_;        // menu pictures by name, as loaded
    std::map<std::string, Pixmap> menu_pictures_;  // and scaled, by name and size
    std::string art_root_;
    Pixmap preview_{};
    std::uint64_t preview_key_ = 0;
    MenuLayout layout_;
    MenuPage menu_scroll_page_ = MenuPage::home;
    std::size_t menu_scroll_ = 0;
    std::vector<ReplayNote> replay_notes_;  // by place in the replay list
    unsigned long black_ = 0, white_ = 0, red_ = 0, grey_ = 0;
    std::array<unsigned long, 6> team_colors_{};
    long message_key_ = -1;
    long sudden_key_ = -1;  // the turn that announces sudden death
    std::map<std::string, std::pair<int, int>> cues_;  // other cues by name: id and ticks long
    int tool_sound_until_ = 0, crates_falling_ = 0;
    bool heard_sudden_ = false;
    int cue_step_ = -1, cue_tick_ = -1, cue_select_ = -1, cue_splash_ = -1, cue_step_tick_ = 0, cue_last_second_ = 99;
    std::size_t cue_unit_ = static_cast<std::size_t>(-1);
    int cue_team_ = -1;
    double cue_last_x_ = 0;
    int message_tick_ = 0;
    Pixmap verify_{};
    bool verify_scene_ = std::getenv("ARTILLERY_VERIFY_SCENE") != nullptr;
    std::uint64_t scene_refreshes_ = 0, scene_pixels_ = 0, scene_mismatch_rows_ = 0;
    unsigned external_sounds_ = 0;
    bool external_music_ = false;
    std::vector<FullSprite> full_idle_[2], full_jump_[2], full_fall_[2], full_fly_[2], full_winner_[2], full_fidget_[4][2];
    std::map<std::string, std::vector<FullSprite>> full_pose_[2];
    std::vector<int> last_health_, thrown_;  // by unit: what it had last frame, and the tick a blow threw it
    std::vector<FullSprite> full_hold_[80];  // left-facing frames then right-facing frames
    std::map<std::string, std::vector<FullSprite>> full_extra_;
    std::vector<FullSprite> full_shot_[80], full_crosshair_[6], full_icon_[80];
    std::array<std::vector<FullSprite>, 3> full_crate_, full_crate_fall_;
    std::vector<FullSprite> full_barrel_, full_mine_, full_mine_on_, full_arrow_[6], full_cloud_[3], full_flag_[6];
    std::vector<FullSprite> full_blast_, full_smoke_, full_walk_[2];
    std::vector<FullSprite> full_target_;
    std::vector<std::array<double, 5>> effects_;  // explosions on show: x, y, radius, age in drawn frames, tick
    std::vector<FullSprite> full_ring_, full_flame_, full_word_[4];
    std::vector<double> last_unit_x_;
    std::vector<int> air_since_;
    int acted_turn_ = -1;  // turn in which the active unit already moved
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
    int arsenal_sel_ = 0, weapon_queue_ = 0, queued_slot_ = 0;
    bool air_target_pending_ = false;
    int air_target_x_ = 0, air_target_y_ = 0;
    ControlMapper mapper_;
    Camera camera_ = [this] {
        Camera camera(screen_width / zoom_, screen_height / zoom_);
        camera.set_sky(zoom_ > 1 ? sky_above : 0);
        return camera;
    }();
    std::uint64_t camera_ns_ = 0;
    std::uint32_t pad_buttons_ = 0, pad_tapped_ = 0;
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
        int zoom = 2;
        bool playback = false, custom_config = false, sound = true, use_local_game = true, arena_given = false;
        std::string map_path, scheme_name;
        int mission_number = 0, training_number = 0;
        bool unlock_missions = false;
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
            else if (arg == "--arena" && i + 1 < argc) {
                static const char* const names[] = {"rolling", "basin", "ridges", "islands", "caverns", "game", "cave"};
                const std::string name = argv[++i];
                const auto found = std::find(std::begin(names), std::end(names), name);
                if (found == std::end(names)) throw std::invalid_argument("unknown arena: " + name);
                config.arena = static_cast<Arena>(found - std::begin(names));
                arena_given = true;
                custom_config = true;
            }
            else if (arg == "--scheme" && i + 1 < argc) { scheme_name = argv[++i]; custom_config = true; }
            else if (arg == "--mission" && i + 1 < argc) mission_number = std::stoi(argv[++i]);
            else if (arg == "--training" && i + 1 < argc) training_number = std::stoi(argv[++i]);
            else if (arg == "--unlock-missions") unlock_missions = true;
            else if (arg == "--session-dir" && i + 1 < argc) session_dir = argv[++i];
            else if (arg == "--record" && i + 1 < argc) record_path = argv[++i];
            else if ((arg == "--replay" || arg == "--resume") && i + 1 < argc) {
                if (!source_path.empty()) throw std::invalid_argument("choose one replay or resume source");
                playback = arg == "--replay";
                source_path = argv[++i];
            }
            else if (arg == "--zoom" && i + 1 < argc) {
                zoom = std::stoi(argv[++i]);
                if (zoom < 1 || zoom > 4) throw std::invalid_argument("zoom must be 1 to 4");
            }
            else if (arg == "--frames" && i + 1 < argc) frames = std::stoi(argv[++i]);
            else {
                std::cerr << "Usage: artillery_pc [--demo|--hotseat] [--seed N] [--teams 2..6] [--units 1..4] [--frames N] [--zoom 1..4] [--mute] [--arena NAME|game|cave] [--scheme NAME|FILE] [--map PICTURE] [--resources ROOT --manifest FILE|--no-resources] [--session-dir DIR] [--mission N] [--training N] [--unlock-missions] [--record FILE] [--replay FILE|--resume FILE]\n";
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
                                     "../../tools/gog-manifest.default.txt", "engine/tools/gog-manifest.default.txt"}) {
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
        resources.schemes.push_back({"Standard", standard_scheme()});
        if (!tape) {
            // A scheme by name, by file, or the default one.
            std::size_t chosen = default_scheme(resources.schemes);
            if (!scheme_name.empty()) {
                const auto found = std::find_if(resources.schemes.begin(), resources.schemes.end(),
                    [&](const NamedScheme& named) { return named.name == scheme_name; });
                if (found != resources.schemes.end()) chosen = static_cast<std::size_t>(found - resources.schemes.begin());
                else {
                    std::ifstream file(scheme_name, std::ios::binary);
                    const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                    const auto parsed = parse_scheme(data);
                    if (!parsed) throw std::invalid_argument("unknown scheme: " + scheme_name);
                    resources.schemes.push_back({scheme_name, *parsed});
                    chosen = resources.schemes.size() - 1;
                }
            }
            config.scheme = resources.schemes[chosen].scheme;
        }
        if (!arena_given && !tape && map_path.empty() && !resources.themes.empty())
            config.arena = Arena::custom;  // the game's kind of map whenever its level themes are there
        const bool menu_enabled = !custom_config && source_path.empty() && record_path.empty();
        if (!session_dir.empty() && (!menu_enabled || !std::filesystem::is_directory(session_dir)))
            throw std::invalid_argument("session directory requires menu mode and an existing directory");
        // A normal launch keeps matches, mission progress and records in the user's data folder.
        if (session_dir.empty() && menu_enabled && !frames) {
            namespace fs = std::filesystem;
            const char* data = std::getenv("XDG_DATA_HOME");
            const char* home = std::getenv("HOME");
            fs::path folder = data && *data ? fs::path(data) : home ? fs::path(home) / ".local/share" : fs::path();
            if (!folder.empty()) {
                folder /= "artillery-lab";
                std::error_code error;
                fs::create_directories(folder, error);
                if (!error) session_dir = folder.string();
                else std::cerr << "matches will not be saved: " << error.message() << '\n';
            }
        }
        std::vector<std::uint8_t> custom_map;
        if (!map_path.empty()) {
            std::ifstream map_file(map_path, std::ios::binary);
            if (!map_file) throw std::invalid_argument("cannot open map picture");
            custom_map = terrain_mask_from_image(decode_picture(map_file));
        }
        Desktop desktop(config, std::move(tape), playback, std::move(record_path), sound,
                        std::move(resources), menu_enabled, std::move(session_dir), std::move(custom_map), zoom);
        if (!desktop.ready()) {
            std::cerr << "X11 display unavailable\n";
            return 1;
        }
        if (!resource_root.empty()) {
            std::filesystem::path data(resource_root);
            if (std::filesystem::is_directory(data / "DATA")) data /= "DATA";
            desktop.set_speech_root(data.string());
            desktop.set_art_root(data.parent_path().string());
            desktop.set_strings(load_pc_strings(data.string()));
            desktop.set_missions(load_pc_missions(data.string()), unlock_missions);
        }
        if (!source_path.empty()) desktop.adopt_session(source_path);
        if (mission_number || training_number) {
            if (!desktop.start_mission(mission_number ? mission_number : training_number, training_number != 0))
                throw std::invalid_argument("no such mission or training");
        }
        return desktop.run(frames);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
