// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <vector>

namespace artillery {

// Streaming PCM16 WAV music. Only a small window of the file is held in
// memory (a Vita can not keep 16 MB tracks resident); output is resampled to
// 48 kHz stereo with linear interpolation and loops forever. Reads happen on
// the caller's thread, so adapters run render() in a worker, never in the tick.
// Anything that can supply 48 kHz stereo music frames. The mixer calls it from
// the audio tick, so adapters that read files put a prefetching worker behind it.
class MusicSource {
public:
    virtual ~MusicSource() = default;
    virtual void render(std::int16_t* stereo, std::size_t frames) = 0;
};

class MusicStream : public MusicSource {
public:
    static constexpr std::size_t window_frames = 2048;
    // Takes a seekable stream positioned at the start of the file; the stream
    // stays open for the lifetime of the object. Throws on unsupported files.
    explicit MusicStream(std::unique_ptr<std::istream> input);
    ~MusicStream() override;
    MusicStream(const MusicStream&) = delete;
    MusicStream& operator=(const MusicStream&) = delete;

    unsigned source_rate() const { return rate_; }
    std::uint64_t source_frames() const { return total_; }
    double duration_seconds() const { return static_cast<double>(total_) / rate_; }
    bool failed() const { return failed_; }  // a read error produced silence

    // Write `frames` stereo frames at 48 kHz. Output does not depend on how a
    // run of frames is split into calls.
    void render(std::int16_t* stereo, std::size_t frames) override;
    void rewind();

private:
    void load_window(std::uint64_t first);
    void fetch(std::uint64_t index, int& left, int& right);

    std::unique_ptr<std::istream> input_;
    unsigned rate_ = 0, channels_ = 0;
    std::uint64_t data_offset_ = 0, total_ = 0;
    std::uint64_t accumulator_ = 0;    // source position in 1/48000 of a source frame (exact, no drift)
    std::uint64_t window_start_ = 0, window_count_ = 0;
    std::vector<std::int16_t> window_;
    std::int16_t first_[2] = {0, 0};   // frame 0, needed to interpolate across the loop point
    bool failed_ = false;
};

}
