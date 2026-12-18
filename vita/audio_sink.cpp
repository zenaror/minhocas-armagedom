#include "host/audio/sink.h"
#include "audio_lanczos_cache.h"
#include "perf_log_export.h"
#include "performance.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <utility>
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>

namespace {
thread_local bool cached_audio_block;

class VitaAudioSink final : public AudioSink {
public:
    ~VitaAudioSink() override { stop(); }

    bool start(double rate, std::function<void(float *, float *, uint32_t)> render) override
    {
        if (running())
            return true;
        stop();
        if (rate != sample_rate || !render)
            return false;

        port_ = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, block_frames, sample_rate,
                                    SCE_AUDIO_OUT_MODE_STEREO);
        report("open", port_);
        if (port_ < 0)
            return false;
        render_ = std::move(render);
        async_perf_ = false;
        if (vita_perf.enabled) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-async-audio-log", "r")) {
                async_perf_ = fgetc(option) == '1';
                fclose(option);
            }
        }
        paused_ = false;
        running_ = true;
        thread_ = sceKernelCreateThread("wa_audio", thread_entry, audio_thread_priority,
                                       SCE_KERNEL_64KiB, 0, 0, nullptr);
        if (thread_ >= 0) {
            VitaAudioSink *sink = this;
            const int result = sceKernelStartThread(thread_, sizeof sink, &sink);
            if (result >= 0)
                return true;
            report("start_thread_failed", result);
            sceKernelDeleteThread(thread_);
            thread_ = -1;
        } else {
            report("create_thread_failed", thread_);
        }
        stop();
        return false;
    }

    void stop() override
    {
        running_ = false;
        if (thread_ >= 0) {
            sceKernelWaitThreadEnd(thread_, nullptr, nullptr);
            sceKernelDeleteThread(thread_);
            thread_ = -1;
        }
        if (port_ >= 0) {
            sceAudioOutReleasePort(port_);
            port_ = -1;
        }
        render_ = {};
    }

    bool running() const override { return running_.load(); }
    void pause(bool paused) override { paused_ = paused; }

private:
    static constexpr int audio_thread_priority = 0x10000100;
    static constexpr int sample_rate = 48000;
    static constexpr unsigned block_frames = 512;
    static constexpr unsigned output_block_count = 4;
    using OutputBlock = std::array<int16_t, block_frames * 2>;
    static_assert(sizeof(OutputBlock) % 64 == 0);

    static int16_t to_pcm(float sample)
    {
        if (!std::isfinite(sample))
            return 0;
        return (int16_t)std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767.0f);
    }

    static void report(const char *event, int rc)
    {
        FILE *log = fopen("ux0:data/WormsArmageddon/audio-device.log", "a");
        if (log) {
            fprintf(log, "%s result=%d\n", event, rc);
            fclose(log);
        }
    }

    static int thread_entry(SceSize, void *argument)
    {
        auto *sink = *static_cast<VitaAudioSink **>(argument);
        sink->process();
        return 0;
    }

    void process()
    {
        std::array<float, block_frames> left{}, right{};
        unsigned output_slot = 0;
        unsigned queued_slots = 0;
        bool first = true;
        FILE *perf = vita_perf.enabled ? vita_open_perf_log(VitaPerfLog::audio, async_perf_) : nullptr;
        const bool log_async = vita_perf_log_is_async(VitaPerfLog::audio, perf);
        VitaPerfMetric mix, convert, output, interval, cached_mix, scalar_mix;
        unsigned cached_blocks = 0, scalar_blocks = 0;
        uint64_t previous = 0;
        uint64_t window_start = 0;
        uint64_t previous_report_us = 0, previous_report_flush_us = 0;
        uint64_t interval_after_report_us = 0;
        unsigned samples = 0;
        unsigned gaps = 0;
        unsigned near_clip = 0;
        unsigned identical = 0;
        uint32_t previous_pcm = 0;
        while (running()) {
            cached_audio_block = false;
            const uint64_t entry = perf ? sceKernelGetSystemTimeWide() : 0;
            // A successful submit can leave AudioOut reading from the submitted block.
            if (queued_slots == output_block_count) {
                const int remaining = sceAudioOutGetRestSample(port_);
                constexpr int newer_frames = (output_block_count - 1) * block_frames;
                if (remaining < 0 || remaining > newer_frames) {
                    const int drained = sceAudioOutOutput(port_, nullptr);
                    if (drained < 0) {
                        report("drain_before_reuse_failed", drained);
                        break;
                    }
                    queued_slots = 0;
                }
            }
            auto &pcm = output_blocks_[output_slot];
            uint64_t mixed = entry;
            if (paused_) {
                pcm.fill(0);
            } else {
                // The shared mixer adds voices into a fresh block.
                left.fill(0.0f);
                right.fill(0.0f);
                render_(left.data(), right.data(), block_frames);
                if (perf)
                    mixed = sceKernelGetSystemTimeWide();
                for (unsigned i = 0; i < block_frames; ++i) {
                    pcm[2 * i] = to_pcm(left[i]);
                    pcm[2 * i + 1] = to_pcm(right[i]);
                }
            }
            const uint64_t converted = perf ? sceKernelGetSystemTimeWide() : 0;
            if (perf) {
                uint32_t hash = 2166136261u;
                for (auto sample : pcm) {
                    hash = (hash ^ (uint16_t)sample) * 16777619u;
                    near_clip += sample > 32000 || sample < -32000;
                }
                identical += !first && hash == previous_pcm;
                previous_pcm = hash;
                if (vita_perf.silent_output)
                    pcm.fill(0);
            }
            const uint64_t submitting = perf ? sceKernelGetSystemTimeWide() : 0;
            const int rc = sceAudioOutOutput(port_, pcm.data());
            if (perf) {
                const uint64_t done = sceKernelGetSystemTimeWide();
                if (!window_start)
                    window_start = entry;
                mix.add(mixed - entry);
                if (cached_audio_block) {
                    cached_mix.add(mixed - entry);
                    ++cached_blocks;
                } else if (mixed != entry) {
                    scalar_mix.add(mixed - entry);
                    ++scalar_blocks;
                }
                convert.add(converted - mixed);
                output.add(done - submitting);
                const uint64_t period = previous ? entry - previous : 0;
                interval.add(period);
                if (!samples)
                    interval_after_report_us = period;
                gaps += period > 16000;
                previous = entry;
                ++samples;
                if (done - window_start >= 2000000 || rc < 0) {
                    fprintf(perf, "t_us=%llu blocks=%u window_us=%llu mute=%d gaps=%u identical=%u near_clip=%u rc=%d",
                        (unsigned long long)done, samples, (unsigned long long)(done - window_start),
                        vita_perf.silent_output, gaps, identical, near_clip, rc);
                    fprintf(perf, " audio_log_async=%d previous_audio_report_us=%llu"
                        " previous_audio_report_flush_us=%llu interval_after_audio_report_us=%llu",
                        log_async, (unsigned long long)previous_report_us,
                        (unsigned long long)previous_report_flush_us,
                        (unsigned long long)interval_after_report_us);
                    mix.print(perf, "mix", samples);
                    fprintf(perf, " mix_cached_blocks=%u mix_scalar_blocks=%u", cached_blocks, scalar_blocks);
                    if (cached_blocks)
                        cached_mix.print(perf, "mix_cached", cached_blocks);
                    if (scalar_blocks)
                        scalar_mix.print(perf, "mix_scalar", scalar_blocks);
                    convert.print(perf, "convert", samples);
                    output.print(perf, "output", samples);
                    interval.print(perf, "interval", samples);
                    fputc('\n', perf);
                    const uint64_t flush_start = sceKernelGetSystemTimeWide();
                    fflush(perf);
                    const uint64_t report_end = sceKernelGetSystemTimeWide();
                    previous_report_us = report_end - done;
                    previous_report_flush_us = report_end - flush_start;
                    window_start = done;
                    mix = convert = output = interval = cached_mix = scalar_mix = {};
                    cached_blocks = scalar_blocks = 0;
                    samples = gaps = near_clip = identical = 0;
                }
            }
            if (first || rc < 0)
                report(first ? "first_submit" : "submit_failed", rc);
            if (rc < 0)
                break;
            output_slot = (output_slot + 1) % output_block_count;
            if (queued_slots < output_block_count)
                ++queued_slots;
            first = false;
        }
        if (queued_slots != 0) {
            const int drained = sceAudioOutOutput(port_, nullptr);
            if (drained < 0)
                report("shutdown_drain_failed", drained);
        }
        if (perf)
            vita_close_perf_log(VitaPerfLog::audio, perf);
        running_ = false;
    }

    alignas(64) std::array<OutputBlock, output_block_count> output_blocks_{};
    std::function<void(float *, float *, uint32_t)> render_;
    SceUID thread_ = -1;
    bool async_perf_ = false;
    int port_ = -1;
    std::atomic<bool> paused_{false};
    std::atomic<bool> running_{false};
};
} // namespace

void vita_note_cached_audio_block()
{
    cached_audio_block = true;
}

// The shared mixer names its default sink after its desktop implementation.
std::unique_ptr<AudioSink> make_sdl_sink()
{
    return std::make_unique<VitaAudioSink>();
}
