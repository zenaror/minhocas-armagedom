// SPDX-License-Identifier: MPL-2.0
#include "audio.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace artillery;
void check(bool value, const char* reason) { if (!value) throw std::runtime_error(reason); }

int main() {
    try {
        AudioMixer a, b;
        std::array<std::int16_t, audio_frames_per_tick * 2> left{}, right{};
        a.render(left.data(), audio_frames_per_tick);
        check(std::all_of(left.begin(), left.end(), [](auto x) { return x == 0; }), "silent mixer");
        std::vector<Event> events{{EventKind::explosion, 19, {100, 250}, Weapon::fragment}};
        a.consume(events);
        b.consume(events);
        a.render(left.data(), audio_frames_per_tick);
        b.render(right.data(), audio_frames_per_tick);
        check(left == right, "same events produce same PCM");
        long long energy_left = 0, energy_right = 0;
        for (std::size_t i = 0; i < left.size(); i += 2) {
            energy_left += std::abs(static_cast<int>(left[i]));
            energy_right += std::abs(static_cast<int>(left[i + 1]));
        }
        check(energy_left > 2 * energy_right && energy_right > 0, "left pan");

        // Stress many explosions at once and compare complete drain.
        a.reset(); b.reset();
        events.assign(32, {EventKind::explosion, 20, {480, 250}, Weapon::fragment});
        a.consume(events); b.consume(events);
        check(a.active_voices() == 16, "voice pool budget");
        int peak = 0;
        for (int block = 0; block < 32; ++block) {
            a.render(left.data(), audio_frames_per_tick);
            b.render(right.data(), audio_frames_per_tick);
            check(left == right, "dense event mix deterministic");
            for (auto sample : left) peak = std::max(peak, std::abs(static_cast<int>(sample)));
        }
        check(peak > 1000 && peak < 32767, "sound audible and no hard clipping");
        check(a.active_voices() == 0, "voices drained");
        check(std::all_of(left.begin(), left.end(), [](auto x) { return x == 0; }), "silence after tails");
        std::cout << "32 simultaneous explosions / 16 voices, peak=" << peak << " of 32767; tail drained\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
