// SPDX-License-Identifier: MPL-2.0
#include "audio_pc.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#ifdef ARTILLERY_HAVE_SDL3_AUDIO
#include <SDL3/SDL.h>
#endif
#ifdef __linux__
#include <dlfcn.h>
#endif

namespace artillery {

#ifdef __linux__
// Playback through PulseAudio's "simple" interface (also served by PipeWire), loaded at run time and
// declared here: an SDL built without the development packages of the sound servers has no real output,
// and this needs none of them.
class PulseOutput {
public:
    static std::unique_ptr<PulseOutput> open() {
        std::unique_ptr<PulseOutput> out(new PulseOutput);
        out->library_ = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!out->library_) return nullptr;
        const auto create = reinterpret_cast<New>(dlsym(out->library_, "pa_simple_new"));
        out->write_ = reinterpret_cast<Write>(dlsym(out->library_, "pa_simple_write"));
        out->free_ = reinterpret_cast<Free>(dlsym(out->library_, "pa_simple_free"));
        if (!create || !out->write_ || !out->free_) return nullptr;
        constexpr int signed16_little = 3, playback = 1;
        constexpr auto standard = static_cast<std::uint32_t>(-1);
        const Spec spec{signed16_little, audio_sample_rate, 2};
        const Buffer buffer{standard, 4 * block_bytes, 2 * block_bytes, standard, standard};
        out->server_ = create(nullptr, "Artillery Lab", playback, nullptr, "game", &spec, nullptr, &buffer, nullptr);
        if (!out->server_) return nullptr;
        out->worker_ = std::thread([raw = out.get()] { raw->run(); });
        return out;
    }
    ~PulseOutput() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
        if (server_) free_(server_);
        if (library_) dlclose(library_);
    }
    // One tick of stereo sound; false when the queue is full or the server stopped taking data.
    bool push(const std::int16_t* samples) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (failed_ || queued_ == queue_blocks) return false;
            std::copy(samples, samples + block_samples, queue_[(first_ + queued_) % queue_blocks].begin());
            ++queued_;
        }
        wake_.notify_one();
        return true;
    }
    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        queued_ = 0;
    }

private:
    struct Spec { int format; std::uint32_t rate; std::uint8_t channels; };
    struct Buffer { std::uint32_t maxlength, tlength, prebuf, minreq, fragsize; };
    using New = void* (*)(const char*, const char*, int, const char*, const char*, const Spec*, const void*, const Buffer*, int*);
    using Write = int (*)(void*, const void*, std::size_t, int*);
    using Free = void (*)(void*);
    static constexpr std::size_t block_samples = audio_frames_per_tick * 2, queue_blocks = 4;
    static constexpr std::uint32_t block_bytes = block_samples * sizeof(std::int16_t);
    PulseOutput() = default;
    void run() {
        std::array<std::int16_t, block_samples> block;
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return stop_ || queued_ > 0; });
                if (stop_) return;
                block = queue_[first_];
                first_ = (first_ + 1) % queue_blocks;
                --queued_;
            }
            if (write_(server_, block.data(), block_bytes, nullptr) < 0) {  // blocks while the server is full
                std::lock_guard<std::mutex> lock(mutex_);
                failed_ = true;
                return;
            }
        }
    }
    void* library_ = nullptr;
    void* server_ = nullptr;
    Write write_ = nullptr;
    Free free_ = nullptr;
    std::array<std::array<std::int16_t, block_samples>, queue_blocks> queue_{};
    std::size_t first_ = 0, queued_ = 0;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false, failed_ = false;
    std::thread worker_;
};
#endif

// One second of prefetched 48 kHz stereo music. The worker owns the file reads;
// render() never blocks: on an underrun it plays silence and counts it.
class BufferedMusic : public MusicSource {
public:
    explicit BufferedMusic(std::shared_ptr<MusicStream> source)
        : source_(std::move(source)), ring_(2 * capacity_frames) {
        worker_ = std::thread([this] { run(); });
    }
    ~BufferedMusic() override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        worker_.join();
    }
    void render(std::int16_t* stereo, std::size_t frames) override {
        std::size_t done = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            done = std::min(frames, filled_);
            for (std::size_t i = 0; i < done; ++i) {
                stereo[2 * i] = ring_[2 * read_];
                stereo[2 * i + 1] = ring_[2 * read_ + 1];
                read_ = (read_ + 1) % capacity_frames;
            }
            filled_ -= done;
        }
        wake_.notify_one();
        if (done < frames) {
            std::fill(stereo + 2 * done, stereo + 2 * frames, std::int16_t{0});
            ++underruns_;
        }
    }
    unsigned underruns() const { return underruns_; }

private:
    static constexpr std::size_t capacity_frames = audio_sample_rate;
    static constexpr std::size_t chunk_frames = 2048;
    void run() {
        std::vector<std::int16_t> chunk(2 * chunk_frames);
        for (;;) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return stop_ || capacity_frames - filled_ >= chunk_frames; });
                if (stop_) return;
            }
            source_->render(chunk.data(), chunk_frames);  // file I/O happens outside the lock
            std::lock_guard<std::mutex> lock(mutex_);
            for (std::size_t i = 0; i < chunk_frames; ++i) {
                ring_[2 * write_] = chunk[2 * i];
                ring_[2 * write_ + 1] = chunk[2 * i + 1];
                write_ = (write_ + 1) % capacity_frames;
            }
            filled_ += chunk_frames;
        }
    }
    std::shared_ptr<MusicStream> source_;
    std::vector<std::int16_t> ring_;
    std::size_t read_ = 0, write_ = 0, filled_ = 0;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    std::atomic<unsigned> underruns_{0};
    std::thread worker_;
};

struct PcAudio::Device {
#ifdef __linux__
    std::unique_ptr<PulseOutput> pulse;
#endif
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    SDL_AudioStream* stream = nullptr;
    bool initialized = false;
    ~Device() {
        if (stream) SDL_DestroyAudioStream(stream);
        if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
#endif
};

PcAudio::PcAudio(bool requested) {
    if (!requested) return;
    auto device = std::make_unique<Device>();
    std::string reason = "build with SDL3 for PC playback";
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    // The program's window is not SDL's, so SDL must not take over Ctrl+C and termination: nobody reads its events.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    device->initialized = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (device->initialized) {
        SDL_AudioSpec spec{};
        spec.format = SDL_AUDIO_S16;
        spec.channels = 2;
        spec.freq = audio_sample_rate;
        device->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (device->stream && SDL_ResumeAudioStreamDevice(device->stream)) {
            device_ = std::move(device);
            return;
        }
    }
    reason = SDL_GetError();
    // A driver asked for by name (tests use "disk" and "dummy") is not replaced by another output.
    if (SDL_getenv("SDL_AUDIO_DRIVER")) {
        std::cerr << "Audio unavailable: " << reason << '\n';
        return;
    }
#endif
#ifdef __linux__
    device->pulse = PulseOutput::open();
    if (device->pulse) {
        device_ = std::move(device);
        return;
    }
#endif
    std::cerr << "Audio unavailable: " << reason << '\n';
}

PcAudio::~PcAudio() = default;

void PcAudio::set_music(std::shared_ptr<MusicStream> music, int gain_percent) {
    music_ = std::make_shared<BufferedMusic>(std::move(music));
    mixer_.set_music(music_, gain_percent);
}

unsigned PcAudio::music_underruns() const { return music_ ? music_->underruns() : 0; }
bool PcAudio::enabled() const { return device_ != nullptr; }

void PcAudio::replace_weapon_effect(EventKind kind, Weapon weapon, std::vector<std::int16_t> samples) {
    mixer_.replace_weapon_effect(kind, weapon, std::move(samples));
}

int PcAudio::add_cue(std::vector<std::int16_t> samples) { return mixer_.add_cue(std::move(samples)); }

void PcAudio::play_cue(int cue, int x) { mixer_.play_cue(cue, x); }

void PcAudio::replace_effect(EventKind kind, std::vector<std::int16_t> samples) {
    mixer_.replace_effect(kind, std::move(samples));
}

void PcAudio::tick(const std::vector<Event>& events) {
    if (!device_) return;
    mixer_.consume(events);
    mixer_.render(pcm_.data(), audio_frames_per_tick);
#ifdef __linux__
    if (device_->pulse) {
        ++(device_->pulse->push(pcm_.data()) ? blocks_ : drops_);
        return;
    }
#endif
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    // Never block simulation on a full device queue. Keep a bounded latency
    // budget and count missed submissions rather than retaining stale audio.
    const auto queued = SDL_GetAudioStreamQueued(device_->stream);
    if (queued < 0 || queued >= static_cast<int>(pcm_.size() * sizeof(std::int16_t) * 8) ||
        !SDL_PutAudioStreamData(device_->stream, pcm_.data(), static_cast<int>(pcm_.size() * sizeof(std::int16_t)))) {
        ++drops_;
    } else {
        ++blocks_;
    }
#endif
}

void PcAudio::reset() {
    mixer_.reset();
#ifdef __linux__
    if (device_ && device_->pulse) {
        device_->pulse->clear();
        return;
    }
#endif
#ifdef ARTILLERY_HAVE_SDL3_AUDIO
    if (device_) SDL_ClearAudioStream(device_->stream);
#endif
}
}
