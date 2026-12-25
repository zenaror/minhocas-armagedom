// SPDX-License-Identifier: MPL-2.0
// Menu screens of the X11 frontend, included inside the Desktop class. Every clickable rectangle comes from
// menu_layout(), which is also what these draw, so the two cannot drift apart.

    const MenuLayout& refresh_layout() {
        if (menu_scroll_page_ != menu_.page()) {
            menu_scroll_page_ = menu_.page();
            menu_scroll_ = 0;
        }
        layout_ = menu_layout(menu_, menu_scroll_);
        menu_scroll_ = layout_.first;
        return layout_;
    }

    bool menu_dressed() const {
        return menu_art_.count("backdrop") && face("white") && face("grey") && face("message4");
    }

    // A menu picture by name, from the manifest or, for the pictures only some screens need, the installation.
    const Image* art_image(const std::string& name) {
        const auto found = menu_art_.find(name);
        if (found != menu_art_.end()) return found->second.pixels.empty() ? nullptr : &found->second;
        Image image;
        const bool thumb = name.compare(0, 5, "thumb") == 0, medal = name.compare(0, 5, "medal") == 0;
        if ((thumb || medal) && !art_root_.empty()) {
            const std::string file = art_root_ + "/graphics/MissionMenu/" +
                                     (thumb ? "Thumb" + name.substr(5) : "MissionMedal" + name.substr(5)) + ".bmp";
            std::error_code error;
            if (std::filesystem::is_regular_file(file, error)) {
                try { image = load_pc_picture(file); } catch (const std::exception&) {}
            }
        }
        const auto& stored = menu_art_[name] = std::move(image);  // an empty one remembers there is none
        return stored.pixels.empty() ? nullptr : &stored;
    }

    bool picture(const std::string& name, int x, int y, int width, int height) {
        const std::string key = name + "@" + std::to_string(width) + "x" + std::to_string(height);
        auto found = menu_pictures_.find(key);
        if (found == menu_pictures_.end()) {
            const Image* source = art_image(name);
            if (!source) return false;
            found = menu_pictures_.emplace(key, make_tile(scaled_copy(*source, width, height))).first;
        }
        XCopyArea(display_, found->second, frame_, gc_, 0, 0, width, height, x, y);
        return true;
    }

    // Menu text in the game's lettering when it is there, else in the X font; `top` is the top of the line.
    int menu_width_of(const std::string& role, const std::string& message) const {
        if (const Face* f = face(role); f && menu_dressed()) return text_width(*f, message);
        return menu_font_ ? XTextWidth(menu_font_, message.c_str(), static_cast<int>(message.size()))
                          : static_cast<int>(message.size()) * 7;
    }
    std::string menu_fit(const std::string& role, std::string message, int width) const {
        if (menu_width_of(role, message) <= width) return message;
        while (message.size() > 3 && menu_width_of(role, message + "...") > width) message.pop_back();
        return message + "...";
    }
    void menu_text(const std::string& role, int x, int top, const std::string& message, bool centred = false) {
        if (centred) x -= menu_width_of(role, message) / 2;
        if (menu_dressed()) { label(role, palette_.text, x, top, message); return; }
        if (menu_font_) XSetFont(display_, gc_, menu_font_->fid);
        text(role == "team4" ? palette_.accent : role == "grey" ? palette_.muted : palette_.text, x, top + 13, message);
    }
    // Words wrapped to `width`, at most down to `bottom`; returns where the next line would go.
    int menu_paragraphs(const std::string& message, int x, int y, int width, int bottom, const std::string& role = "white") {
        std::istringstream paragraphs(message);
        std::string paragraph;
        while (std::getline(paragraphs, paragraph)) {
            std::istringstream words(paragraph);
            std::string word, line;
            const auto flush = [&](bool more) {
                if (y + 18 > bottom) return false;
                menu_text(role, x, y, more && y + 36 > bottom ? menu_fit(role, line + " ...", width) : line);
                y += 18;
                line.clear();
                return true;
            };
            while (words >> word) {
                if (!line.empty() && menu_width_of(role, line + " " + word) > width && !flush(true)) return y;
                line += (line.empty() ? "" : " ") + word;
            }
            if (line.empty()) y += 6;
            else if (!flush(false)) return y;
        }
        return y;
    }

    void menu_frame(const MenuRect& r, bool selected) {
        if (menu_dressed()) {
            framed(selected ? team_colors_[3] : grey_, r.x, r.y, r.w, r.h);
            if (selected) {   // a second line inside makes the choice readable at a glance
                rect(frame_, team_colors_[3], r.x + 2, r.y + 2, r.w - 4, 1);
                rect(frame_, team_colors_[3], r.x + 2, r.y + r.h - 3, r.w - 4, 1);
                rect(frame_, team_colors_[3], r.x + 2, r.y + 2, 1, r.h - 4);
                rect(frame_, team_colors_[3], r.x + r.w - 3, r.y + 2, 1, r.h - 4);
            }
        } else {
            rect(frame_, selected ? palette_.soil : palette_.panel, r.x, r.y, r.w, r.h);
            if (selected) rect(frame_, palette_.accent, r.x, r.y, 5, r.h);
        }
    }

    void draw_menu() {
        const MenuLayout& layout = refresh_layout();
        if (menu_dressed()) {
            picture("backdrop", 0, 0, screen_width, screen_height);
            for (unsigned k = 0, state = 9u; k < 70; ++k) {   // a fixed sprinkle of stars
                state = state * 1664525u + 1013904223u;
                const int x = static_cast<int>((state >> 7) % screen_width);
                state = state * 1664525u + 1013904223u;
                rect(frame_, k % 3 ? grey_ : white_, x, static_cast<int>((state >> 9) % screen_height), k % 7 ? 1 : 2, k % 7 ? 1 : 2);
            }
            label("message4", palette_.text, 32, 20, "ARTILLERY LAB");
        } else {
            rect(frame_, palette_.sky, 0, 0, screen_width, screen_height);
            rect(frame_, palette_.accent, 32, 86, screen_width - 64, 3);
            if (XFontStruct* font = title_font_) XSetFont(display_, gc_, font->fid);
            text(palette_.text, 32, 47, "ARTILLERY LAB");
        }
        menu_text("white", 32, 68, menu_title());
        const auto page = menu_.page();
        if (page == MenuPage::home && themes_.empty())
            menu_text("team4", 320, 68, "Game files not found: set ARTILLERY_GAME_DIR to your installation folder");
        const auto& entries = menu_.entries();
        for (const auto& box : layout.boxes) {
            const auto& entry = entries[box.index];
            const bool selected = box.index == menu_.focused();
            const MenuRect& r = box.rect;
            const std::string role = selected ? "team4" : "white";
            menu_frame(r, selected);
            switch (box.kind) {
            case MenuBoxKind::tile: {
                const char* art = entry.label == "Quick skirmish" ? "quickstart" : entry.label == "Custom match" ? "multiplayer" :
                                  entry.label == "Missions" ? "missions" : "training";
                if (!picture(art, r.x + 4, r.y + 4, r.w - 8, 126))
                    menu_paragraphs(entry.detail, r.x + 12, r.y + 40, r.w - 24, r.y + 120, "grey");
                menu_text(role, r.x + r.w / 2, r.y + r.h - 30, entry.label, true);
                break;
            }
            case MenuBoxKind::button:
                if (page == MenuPage::home) {
                    const bool art = entry.label == "Options" && picture("options", r.x + 4, r.y + 4, 50, r.h - 8);
                    menu_text(role, art ? r.x + 66 : r.x + 16, r.y + 11, entry.label);
                } else {
                    menu_text(role, r.x + r.w / 2, r.y + 11, entry.label, true);
                }
                break;
            case MenuBoxKind::row: draw_menu_row(box, role); break;
            case MenuBoxKind::adjust:
                menu_text(role, r.x + 16, r.y + 11, entry.label);
                menu_text("grey", box.less.x + 14, r.y + 11, "<");
                menu_text("grey", box.more.x + 14, r.y + 11, ">");
                menu_text("white", (box.less.x + box.less.w + box.more.x) / 2, r.y + 11,
                          menu_fit("white", entry.detail, box.more.x - box.less.x - box.less.w - 8), true);
                break;
            }
        }
        draw_scrollbar(layout);
        draw_menu_panel(layout);
        const bool long_page = layout.total > layout.shown;
        const std::string hint = page == MenuPage::home ? "Arrows choose    Enter select    Esc leave    Click" :
                                 long_page ? "Up/Down, wheel or PageUp/PageDown move    Enter select    Esc back    Click" :
                                 "Arrows choose / adjust    Enter select    Esc back    Click";
        menu_text("grey", 32, screen_height - 22, hint);
        if (default_font_) XSetFont(display_, gc_, default_font_->fid);
        XCopyArea(display_, frame_, window_, gc_, 0, 0, screen_width, screen_height, 0, 0);
        XFlush(display_);
    }

    std::string menu_title() const {
        switch (menu_.page()) {
        case MenuPage::home: return "Choose how to play";
        case MenuPage::custom: return "Custom match: teams, terrain and rules";
        case MenuPage::replays: return "Watch a finished match, or continue one you left";
        case MenuPage::options: return "Options";
        case MenuPage::campaign: return "Own campaign: the engine's missions, one after the other";
        case MenuPage::missions:
            return basic_medal_needed_ ? "Missions: first win Bronze in Basic Training (steps 1-3)"
                                       : "Missions of your game";
        case MenuPage::trainings: return "Training";
        case MenuPage::briefing: return "Briefing";
        default: return "Challenges";
        }
    }

    void draw_menu_row(const MenuBox& box, const std::string& role) {
        const auto& entry = menu_.entries()[box.index];
        const MenuRect& r = box.rect;
        int x = r.x + 14, right = r.x + r.w - 12;
        std::string note = entry.detail;
        if (menu_.page() == MenuPage::missions || menu_.page() == MenuPage::trainings) {
            if (menu_.page() == MenuPage::missions) note = note.substr(0, note.find(" / "));  // the state is what matters
            constexpr const char* medals[] = {"medalNone", "medalBronze", "medalSilver", "medalGold"};
            if (entry.medal >= 0 && entry.medal <= 3 && !entry.locked && picture(medals[entry.medal], r.x + 6, r.y + 1, 32, 32))
                x = r.x + 46;
            const int width = std::min(r.w * 2 / 5, menu_width_of("grey", note));
            menu_text(entry.locked ? "grey" : role, x, r.y + 8, menu_fit(role, entry.label, right - width - 16 - x));
            menu_text("grey", right - width, r.y + 8, menu_fit("grey", note, width));
            return;
        }
        if (menu_.page() == MenuPage::replays && box.index < replay_notes_.size()) note = replay_notes_[box.index].state;
        const int note_width = std::min(r.w * 2 / 5, menu_width_of("grey", note));
        menu_text(role, x, r.y + 8, menu_fit(role, entry.label, right - note_width - 16 - x));
        menu_text("grey", right - note_width, r.y + 8, menu_fit("grey", note, note_width));
    }

    void draw_scrollbar(const MenuLayout& layout) {
        if (layout.scrollbar.empty()) return;
        const MenuRect& bar = layout.scrollbar;
        rect(frame_, grey_, bar.x + 4, bar.y, 2, bar.h);
        const int thumb = std::max(24, static_cast<int>(bar.h * layout.shown / layout.total));
        const int travel = bar.h - thumb;
        const int at = static_cast<int>(travel * layout.first / std::max<std::size_t>(1, layout.total - layout.shown));
        rect(frame_, team_colors_[3], bar.x + 1, bar.y + at, 8, thumb);
        const std::string count = std::to_string(layout.first + 1) + "-" + std::to_string(layout.first + layout.shown) +
                                  " of " + std::to_string(layout.total) +
                                  (layout.first + layout.shown < layout.total ? "  more below" : "");
        // Above the list when the page's title leaves room for it there; otherwise at the right edge of the screen.
        const int width = menu_width_of("grey", count);
        int left = layout.list.x + layout.list.w - width;
        if (left < 32 + menu_width_of("white", menu_title()) + 24) left = screen_width - 32 - width;
        menu_text("grey", left, 68, count);
    }

    // Pictures and details of what the focus is on.
    void draw_menu_panel(const MenuLayout& layout) {
        const MenuRect& p = layout.panel;
        if (p.empty()) return;
        const auto& entries = menu_.entries();
        const std::size_t focus = menu_.focused();
        const auto page = menu_.page();
        if (page == MenuPage::home) {
            if (focus < entries.size()) menu_text("grey", p.x + p.w / 2, p.y + 8, entries[focus].detail, true);
            return;
        }
        menu_frame(p, false);
        const int x = p.x + 14, width = p.w - 28, bottom = p.y + p.h - 10;
        if (page == MenuPage::briefing) { draw_briefing(p); return; }
        if (page == MenuPage::custom) { draw_custom_panel(p); return; }
        if (focus + 1 >= entries.size() || entries[focus].adjustable) {  // on "Back" or the team
            if (page == MenuPage::missions || page == MenuPage::trainings)
                draw_team_summary(p, page == MenuPage::trainings);
            return;
        }
        if (page == MenuPage::missions || page == MenuPage::trainings) {
            const MissionEntry* entry = listed_mission(page == MenuPage::trainings, focus);
            if (!entry) return;
            int y = p.y + 10;
            if (page == MenuPage::missions &&
                picture("thumb" + std::to_string(entry->mission.title), p.x + 8, y, p.w - 16, 122)) y += 132;
            else if (picture("training", p.x + p.w / 2 - 96, y, 192, 120)) y += 130;
            y = menu_paragraphs(entry->name, x, y, width, bottom, "team4") + 4;
            const auto& detail = entries[focus].detail;
            y = menu_paragraphs(detail, x, y, width, bottom, "grey") + 6;
            menu_paragraphs(entry->briefing, x, y, width, bottom);
            return;
        }
        if (page == MenuPage::replays && focus < replay_notes_.size()) {
            const ReplayNote& note = replay_notes_[focus];
            int y = menu_paragraphs(note.title, x, p.y + 12, width, bottom, "team4") + 8;
            y = menu_paragraphs(note.details, x, y, width, bottom) + 10;
            menu_paragraphs(note.finished ? "Finished: Enter watches it again."
                                          : "Not finished: Enter continues from where you left.", x, y, width, bottom, "grey");
            return;
        }
        const int y = menu_paragraphs(entries[focus].label, x, p.y + 12, width, bottom, "team4") + 8;
        menu_paragraphs(entries[focus].detail, x, y, width, bottom);
    }

    // Where the chosen team stands, shown while the team row (or Back) has the focus.
    void draw_team_summary(const MenuRect& p, bool training) {
        const int x = p.x + 14, width = p.w - 28, bottom = p.y + p.h - 10;
        const TeamProgress& team = team_progress();
        constexpr const char* medals[] = {"none yet", "Bronze", "Silver", "Gold"};
        int campaign = 0;
        for (const auto& entry : missions_) campaign += !entry.training;
        int y = menu_paragraphs(menu_fit("team4", "Team " + current_team(), width), x, p.y + 12, width, bottom, "team4") + 8;
        y = menu_paragraphs(std::string("Basic Training medal: ") + medals[static_cast<int>(team.basic_medal())],
                            x, y, width, bottom) + 6;
        if (training) {
            int steps = 0, events = 0;
            for (const auto& [number, value] : team.trainings) ++(number <= 9 ? steps : events);
            y = menu_paragraphs("Basic steps cleared: " + std::to_string(steps) + " of 9\nTimed events tried: " +
                                std::to_string(events) + " of 5", x, y, width, bottom) + 10;
            menu_paragraphs("Clearing steps 1 to 3 earns Bronze, 1 to 6 Silver, all nine Gold.", x, y, width, bottom, "grey");
            return;
        }
        y = menu_paragraphs("Missions won: " + std::to_string(team.missions_won()) + " of " + std::to_string(campaign),
                            x, y, width, bottom) + 10;
        std::string next;
        if (basic_medal_needed_)
            next = "Missions are locked for this team. Clear steps 1 to 3 of Basic Training, on the Training page, "
                   "to earn Bronze and open the first one.";
        else
            for (int number = 1; number <= campaign; ++number)
                if (team.mission_medal(number) == Medal::none) {
                    if (const MissionEntry* entry = listed_mission(false, static_cast<std::size_t>(number - 1)))
                        next = "Next: " + std::to_string(number) + ". " + entry->name;
                    break;
                }
        menu_paragraphs(next, x, y, width, bottom, "grey");
    }

    // The entry of the missions or trainings list at `place`.
    const MissionEntry* listed_mission(bool training, std::size_t place) const {
        for (const auto& entry : missions_)
            if (entry.training == training && place-- == 0) return &entry;
        return nullptr;
    }

    void draw_briefing(const MenuRect& p) {
        const std::size_t chosen = menu_.chosen_mission();
        std::size_t missions = 0;
        for (const auto& entry : missions_) missions += !entry.training;
        const MissionEntry* entry = chosen < missions ? listed_mission(false, chosen) : listed_mission(true, chosen - missions);
        if (!entry) return;
        const int left = p.x + 12, right = p.x + 448, bottom = p.y + p.h - 10;
        int y = p.y + 10;
        if (!entry->training && picture("thumb" + std::to_string(entry->mission.title), left, y, 420, 152)) y += 164;
        else if (picture("training", left + 90, y, 240, 150)) y += 162;
        if (entry->mission.scenario) {
            const auto& scenario = *entry->mission.scenario;
            menu_text("team4", left, y, "Teams");
            y += 22;
            for (std::size_t t = 0; t < scenario.teams.size() && y + 18 <= bottom; ++t, y += 18) {
                const auto& team = scenario.teams[t];
                int health = 0;
                for (const auto& unit : team.units) health += unit.energy;
                std::string name = t < entry->team_names.size() && !entry->team_names[t].empty()
                                       ? entry->team_names[t] : std::string(team.cpu ? "Computer" : "You");
                rect(frame_, team_colors_[t % 6], left, y + 4, 8, 8);
                menu_text("white", left + 16, y, menu_fit("white", name, 190));
                menu_text("grey", left + 216, y, std::to_string(team.units.size()) + (team.units.size() == 1 ? " worm, " : " worms, ") +
                                                 std::to_string(health) + " health" + (team.cpu ? ", computer" : ""));
            }
        }
        const int title_end = menu_paragraphs(entry->name, right, p.y + 12, p.x + p.w - right - 12, bottom, "team4");
        menu_paragraphs(entry->briefing, right, title_end + 8, p.x + p.w - right - 12, bottom);
    }

    // The map the custom match would be played on, painted with its theme's soil.
    void draw_custom_panel(const MenuRect& p) {
        const Config config = menu_.custom();
        constexpr int w = 360, h = 203;
        const std::uint64_t key = (static_cast<std::uint64_t>(config.seed) << 8) | static_cast<std::uint64_t>(config.arena);
        if (key != preview_key_ || !preview_) {
            preview_key_ = key;
            std::vector<std::uint8_t> cells;
            const bool drawn = config.arena == Arena::custom || config.arena == Arena::cavern;
            if (drawn && game_maps()) cells = land_cells(draw_land(config), config.arena == Arena::cavern);
            else cells = Terrain(config.seed, drawn ? Arena::rolling : config.arena).cells();
            const Theme* theme = themes_.empty() ? nullptr : &theme_for(config.seed);
            Image out;
            out.width = w; out.height = h; out.pixels.resize(static_cast<std::size_t>(w) * h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const int wx = x * world_width / w, wy = y * world_height / h;
                    Pixel pixel{24, 34, 58, 255};
                    if (theme && !theme->sky.pixels.empty())
                        pixel = theme->sky.pixels[static_cast<std::size_t>(y * theme->sky.height / h) * theme->sky.width];
                    if (cells[static_cast<std::size_t>(wy) * world_width + wx]) {
                        pixel = {176, 134, 82, 255};
                        if (theme && !theme->land.pixels.empty())
                            pixel = theme->land.pixels[static_cast<std::size_t>(wy % theme->land.height) * theme->land.width +
                                                       wx % theme->land.width];
                    }
                    out.pixels[static_cast<std::size_t>(y) * w + x] = pixel;
                }
            if (preview_) XFreePixmap(display_, preview_);
            preview_ = make_tile(out);
        }
        const int x = p.x + 12;
        XCopyArea(display_, preview_, frame_, gc_, 0, 0, w, h, x, p.y + 10);
        int y = p.y + 10 + h + 8;
        for (int t = 0; t < config.teams; ++t) {
            const int column = x + (t % 3) * 122, line = y + (t / 3) * 18;
            rect(frame_, team_colors_[static_cast<std::size_t>(t)], column, line + 4, 8, 8);
            const bool cpu = config.ai_opponents && t > 0;
            menu_text("white", column + 14, line,
                      cpu ? "CPU " + std::to_string(t) : std::to_string(config.ai_opponents ? 1 : t + 1) + "-UP");
        }
        y += 18 * ((config.teams + 2) / 3) + 6;
        const Scheme& scheme = config.scheme;
        menu_text("grey", x, y, "Turn " + std::to_string(scheme.turn_seconds) + " s   Retreat " +
                                std::to_string(scheme.retreat_seconds) + " s   Health " + std::to_string(scheme.energy));
        y += 18;
        menu_text("grey", x, y, (scheme.round_minutes ? "Sudden death after " + std::to_string(scheme.round_minutes) + " min"
                                                      : std::string("No sudden death")) +
                                (scheme.fall_damage ? "" : "   No fall damage"));
        y += 20;
        const int left = x;
        int column = left;
        for (int k = 0; k < selectable_weapons(current_rules_version); ++k) {
            const Weapon weapon = selectable_weapon(current_rules_version, k);
            const int ammo = scheme.ammo[static_cast<std::size_t>(weapon)];
            const auto& icon = full_icon_[static_cast<std::size_t>(weapon)];
            if (!ammo || icon.empty()) continue;
            if (column + 24 > p.x + p.w - 8) column = left, y += 24;
            if (y + 22 > p.y + p.h - 4) break;
            draw_full(icon[0], column + 11, y + 11, 22.0 / std::max(1, icon[0].width));
            column += 24;
        }
    }

    void menu_pointer(int x, int y, bool click) {
        const MenuHit hit = menu_hit(refresh_layout(), x, y);
        if (!hit.found) return;
        menu_.focus(hit.index);
        if (click) apply_menu(menu_.activate(hit.index, hit.adjustment));
    }

    // Arrows move by position where the entries are side by side, else in order.
    void menu_arrow(MenuKey key) {
        const MenuLayout& layout = refresh_layout();
        const std::size_t focus = menu_.focused();
        const MenuBox* box = layout.box_of(focus);
        const bool adjusting = box && box->kind == MenuBoxKind::adjust && (key == MenuKey::left || key == MenuKey::right);
        if (!adjusting && (layout.grid || key == MenuKey::left || key == MenuKey::right)) {
            menu_.focus(menu_step(layout, focus, key));
            return;
        }
        apply_menu(menu_.press(key));
    }

    // The mouse wheel and the page keys move through a long list without wrapping around it.
    void menu_scroll(int rows) {
        const MenuLayout& layout = refresh_layout();
        if (layout.list.empty() || !layout.total) return;
        const auto at = static_cast<long>(std::min(menu_.focused(), layout.total - 1));
        menu_.focus(static_cast<std::size_t>(std::clamp<long>(at + rows, 0, static_cast<long>(layout.total) - 1)));
    }
