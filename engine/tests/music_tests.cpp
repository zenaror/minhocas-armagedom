// SPDX-License-Identifier: MPL-2.0
#include "audio.hpp"
#include "music.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace artillery;

namespace {
void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

void put(std::string& s, std::uint32_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 255));
}

std::string wav(unsigned rate, unsigned channels, const std::vector<std::int16_t>& samples,
                std::uint32_t declared = 0xffffffffu, unsigned bits = 16, bool extra_chunk = false) {
    std::string s = "RIFF";
    put(s, 0, 4);
    s += "WAVEfmt ";
    put(s, 16, 4); put(s, 1, 2); put(s, channels, 2); put(s, rate, 4);
    put(s, rate * channels * bits / 8, 4); put(s, channels * bits / 8, 2); put(s, bits, 2);
    if (extra_chunk) { s += "LIST"; put(s, 3, 4); s += "abc"; s.push_back(0); }  // odd size, padded
    s += "data";
    put(s, declared == 0xffffffffu ? static_cast<std::uint32_t>(samples.size() * 2) : declared, 4);
    for (auto v : samples) put(s, static_cast<std::uint16_t>(v), 2);
    return s;
}

std::unique_ptr<std::istream> stream(const std::string& bytes) {
    return std::make_unique<std::istringstream>(bytes, std::ios::binary);
}

std::vector<std::int16_t> ramp(unsigned frames, bool stereo) {
    std::vector<std::int16_t> v;
    for (unsigned i = 0; i < frames; ++i) {
        v.push_back(static_cast<std::int16_t>(i * 7));
        if (stereo) v.push_back(static_cast<std::int16_t>(-static_cast<int>(i) * 7));
    }
    return v;
}

void resampling() {
    const unsigned frames = 6000;  // larger than the 2048-frame window
    MusicStream music(stream(wav(16000, 2, ramp(frames, true))));
    check(music.source_rate() == 16000 && music.source_frames() == frames, "format parsed");
    std::vector<std::int16_t> out(2 * 3 * 40);
    music.render(out.data(), 3 * 40);
    for (unsigned k = 0; k < 40; ++k) {  // 16 kHz -> 48 kHz: every third output is a source frame
        check(out[2 * 3 * k] == static_cast<std::int16_t>(k * 7), "source frame on the grid (left)");
        check(out[2 * 3 * k + 1] == static_cast<std::int16_t>(-static_cast<int>(k) * 7), "source frame on the grid (right)");
    }
    // Between frames the value rises linearly: 1/3 and 2/3 of the way.
    check(out[0] < out[2] && out[2] < out[4] && out[4] < out[6], "interpolated samples lie between neighbours");
    check(std::abs(out[2] - 7 / 3) <= 1 && std::abs(out[4] - 14 / 3) <= 1, "interpolation is linear");
}

void independence_of_block_size() {
    const auto bytes = wav(22050, 2, ramp(5000, true));
    MusicStream whole(stream(bytes));
    std::vector<std::int16_t> expect(2 * 20000);
    whole.render(expect.data(), 20000);
    MusicStream split(stream(bytes));
    std::vector<std::int16_t> got;
    const std::size_t sizes[] = {1, 7, 800, 1023, 2, 4000, 33};
    std::size_t at = 0, i = 0;
    while (at < 20000) {
        const std::size_t n = std::min<std::size_t>(sizes[i++ % 7], 20000 - at);
        std::vector<std::int16_t> block(2 * n);
        split.render(block.data(), n);
        got.insert(got.end(), block.begin(), block.end());
        at += n;
    }
    check(got == expect, "output does not depend on how frames are split");
}

void looping_and_rewind() {
    MusicStream music(stream(wav(16000, 2, ramp(3000, true))));
    const std::size_t one_loop = 3000 * 3;  // output frames for one pass at 16 kHz -> 48 kHz
    std::vector<std::int16_t> first(2 * 100), again(2 * 100), skip(2 * one_loop - 2 * 100);
    music.render(first.data(), 100);
    music.render(skip.data(), one_loop - 100);
    music.render(again.data(), 100);
    check(first == again, "music loops seamlessly");
    // The loop point interpolates toward frame 0 instead of jumping.
    std::vector<std::int16_t> tail(2 * 6);
    MusicStream edge(stream(wav(16000, 2, ramp(3000, true))));
    std::vector<std::int16_t> pass(2 * (one_loop - 3));
    edge.render(pass.data(), one_loop - 3);
    edge.render(tail.data(), 6);
    check(tail[0] == static_cast<std::int16_t>(2999 * 7), "last source frame before the loop");
    check(tail[2 * 3] == 0, "loop restarts at the first frame");
    check(tail[2] < 2999 * 7 && tail[2] > 0, "loop point is interpolated");
    music.rewind();
    std::vector<std::int16_t> after(2 * 100);
    music.render(after.data(), 100);
    check(after == first, "rewind restarts the track");
}

void mono_and_chunks() {
    MusicStream mono(stream(wav(48000, 1, ramp(3000, false), 0xffffffffu, 16, true)));
    std::vector<std::int16_t> out(2 * 50);
    mono.render(out.data(), 50);
    for (unsigned i = 0; i < 50; ++i)
        check(out[2 * i] == static_cast<std::int16_t>(i * 7) && out[2 * i + 1] == out[2 * i],
              "mono duplicated to both channels; unknown chunk skipped");
    // A stale data size larger than the file is clamped to what exists.
    MusicStream stale(stream(wav(16000, 2, ramp(100, true), 0x7fffff00u)));
    check(stale.source_frames() == 100, "stale data size clamped to the file");
}

void rejects() {
    auto reject = [](const std::string& bytes, const char* reason) {
        try { MusicStream m(stream(bytes)); }
        catch (const std::exception&) { return; }
        throw std::runtime_error(reason);
    };
    const auto good = wav(16000, 2, ramp(200, true));
    reject("", "empty file accepted");
    reject(good.substr(0, 20), "truncated header accepted");
    auto bad = good; bad[0] = 'X';
    reject(bad, "bad magic accepted");
    reject(wav(16000, 2, ramp(200, true), 0xffffffffu, 8), "8-bit accepted");
    reject(wav(4000, 2, ramp(200, true)), "rate below 8 kHz accepted");
    reject(wav(16000, 6, ramp(200, true)), "six channels accepted");
    reject(wav(16000, 2, {}), "empty data accepted");
    bad = good; bad[20] = 3;  // not PCM
    reject(bad, "non-PCM accepted");
}

void in_the_mixer() {
    const auto bytes = wav(16000, 2, ramp(4000, true));
    AudioMixer silent;
    std::vector<std::int16_t> base(2 * 800), withmusic(2 * 800);
    silent.render(base.data(), 800);
    AudioMixer mixer;
    mixer.set_music(std::make_shared<MusicStream>(stream(bytes)), 50);
    mixer.render(withmusic.data(), 800);
    MusicStream reference(stream(bytes));
    std::vector<std::int16_t> raw(2 * 800);
    reference.render(raw.data(), 800);
    for (std::size_t i = 0; i < 800; ++i)
        check(withmusic[2 * i] == base[2 * i] + raw[2 * i] / 2, "music bed at 50% gain");
    // Consecutive ticks continue the track without gaps or repeats.
    std::vector<std::int16_t> next(2 * 800), ref_next(2 * 800);
    mixer.render(next.data(), 800);
    reference.render(ref_next.data(), 800);
    for (std::size_t i = 0; i < 800; ++i)
        check(next[2 * i] == ref_next[2 * i] / 2, "music continues across ticks");
    // Effects over the bed still stay inside the limiter.
    mixer.consume({{EventKind::explosion, 0, {100, 100}, Weapon::shell, 0, -1}});
    std::vector<std::int16_t> loud(2 * 800);
    mixer.render(loud.data(), 800);
    for (auto v : loud) check(v > -32768 && v < 32767, "mix does not clip");
}
}

int main() {
    try {
        resampling();
        independence_of_block_size();
        looping_and_rewind();
        mono_and_chunks();
        rejects();
        in_the_mixer();
        std::cout << "music streaming, resampling, looping and mixer integration passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
