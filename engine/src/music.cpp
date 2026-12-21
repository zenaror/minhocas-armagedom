// SPDX-License-Identifier: MPL-2.0
#include "music.hpp"
#include "audio.hpp"

#include <algorithm>
#include <istream>
#include <stdexcept>

namespace artillery {
namespace {
std::uint32_t le(const unsigned char* p, unsigned bytes) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i) value |= static_cast<std::uint32_t>(p[i]) << (8 * i);
    return value;
}
}

MusicStream::MusicStream(std::unique_ptr<std::istream> input) : input_(std::move(input)) {
    if (!input_) throw std::runtime_error("music stream unavailable");
    unsigned char head[12];
    input_->read(reinterpret_cast<char*>(head), 12);
    if (input_->gcount() != 12 || std::string(reinterpret_cast<char*>(head), 4) != "RIFF" ||
        std::string(reinterpret_cast<char*>(head) + 8, 4) != "WAVE")
        throw std::runtime_error("music is not a RIFF/WAVE file");
    input_->seekg(0, std::ios::end);
    const std::uint64_t file_size = static_cast<std::uint64_t>(input_->tellg());
    std::uint64_t offset = 12;
    bool have_format = false;
    while (offset + 8 <= file_size) {
        unsigned char chunk[8];
        input_->seekg(static_cast<std::streamoff>(offset));
        input_->read(reinterpret_cast<char*>(chunk), 8);
        if (input_->gcount() != 8) break;
        const std::string id(reinterpret_cast<char*>(chunk), 4);
        const std::uint64_t size = le(chunk + 4, 4);
        const std::uint64_t body = offset + 8;
        if (id == "fmt ") {
            unsigned char fmt[16];
            if (size < 16) throw std::runtime_error("music format chunk too small");
            input_->read(reinterpret_cast<char*>(fmt), 16);
            if (input_->gcount() != 16) throw std::runtime_error("truncated music format");
            channels_ = le(fmt + 2, 2);
            rate_ = le(fmt + 4, 4);
            const unsigned bits = le(fmt + 14, 2);
            if (le(fmt, 2) != 1 || bits != 16 || (channels_ != 1 && channels_ != 2) ||
                rate_ < 8000 || rate_ > 96000)
                throw std::runtime_error("unsupported music format (PCM16 mono/stereo, 8-96 kHz)");
            have_format = true;
        } else if (id == "data") {
            if (!have_format) throw std::runtime_error("music data before format");
            // Some writers leave the size stale; never trust it past the file.
            const std::uint64_t available = file_size - body;
            const std::uint64_t bytes = std::min<std::uint64_t>(size, available);
            data_offset_ = body;
            total_ = bytes / (2 * channels_);
            break;
        }
        offset = body + size + (size & 1u);
    }
    if (!have_format || total_ < 2) throw std::runtime_error("music has no usable audio data");
    window_.assign(window_frames * 2, 0);
    rewind();
}

MusicStream::~MusicStream() = default;

void MusicStream::load_window(std::uint64_t first) {
    const std::uint64_t count = std::min<std::uint64_t>(window_frames, total_ - first);
    std::vector<std::int16_t> raw(count * channels_);
    input_->clear();
    input_->seekg(static_cast<std::streamoff>(data_offset_ + first * channels_ * 2));
    input_->read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size() * 2));
    const std::uint64_t got = static_cast<std::uint64_t>(input_->gcount()) / (2 * channels_);
    if (got < count) failed_ = true;
    for (std::uint64_t i = 0; i < count; ++i) {
        const bool ok = i < got;
        const std::int16_t l = ok ? raw[i * channels_] : 0;
        const std::int16_t r = ok ? raw[i * channels_ + (channels_ - 1)] : 0;
        window_[2 * i] = l;
        window_[2 * i + 1] = r;
    }
    window_start_ = first;
    window_count_ = count;
}

void MusicStream::fetch(std::uint64_t index, int& left, int& right) {
    if (index >= total_) {  // one past the end is the first frame of the next loop
        left = first_[0];
        right = first_[1];
        return;
    }
    if (index < window_start_ || index >= window_start_ + window_count_) load_window(index);
    left = window_[2 * (index - window_start_)];
    right = window_[2 * (index - window_start_) + 1];
}

void MusicStream::rewind() {
    accumulator_ = 0;
    window_count_ = 0;
    load_window(0);
    first_[0] = window_[0];
    first_[1] = window_[1];
}

void MusicStream::render(std::int16_t* stereo, std::size_t frames) {
    const std::uint64_t loop = total_ * audio_sample_rate;
    for (std::size_t i = 0; i < frames; ++i) {
        const std::uint64_t position = accumulator_ / audio_sample_rate;
        int l0, r0, l1, r1;
        fetch(position, l0, r0);
        fetch(position + 1, l1, r1);
        const int f = static_cast<int>((accumulator_ % audio_sample_rate) * 256 / audio_sample_rate);
        stereo[2 * i] = static_cast<std::int16_t>((l0 * (256 - f) + l1 * f) / 256);
        stereo[2 * i + 1] = static_cast<std::int16_t>((r0 * (256 - f) + r1 * f) / 256);
        accumulator_ += rate_;
        if (accumulator_ >= loop) accumulator_ -= loop;
    }
}

}
