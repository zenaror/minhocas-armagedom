#include "host/audio/sink.h"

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
        alignas(64) std::array<int16_t, block_frames * 2> pcm{};
        bool first = true;
        while (running()) {
            if (paused_) {
                pcm.fill(0);
            } else {
                // The shared mixer adds voices into a fresh block.
                left.fill(0.0f);
                right.fill(0.0f);
                render_(left.data(), right.data(), block_frames);
                for (unsigned i = 0; i < block_frames; ++i) {
                    pcm[2 * i] = to_pcm(left[i]);
                    pcm[2 * i + 1] = to_pcm(right[i]);
                }
            }
            const int rc = sceAudioOutOutput(port_, pcm.data());
            if (first || rc < 0)
                report(first ? "first_submit" : "submit_failed", rc);
            if (rc < 0)
                break;
            first = false;
        }
        running_ = false;
    }

    std::function<void(float *, float *, uint32_t)> render_;
    SceUID thread_ = -1;
    int port_ = -1;
    std::atomic<bool> paused_{false};
    std::atomic<bool> running_{false};
};
} // namespace

// The shared mixer names its default sink after its desktop implementation.
std::unique_ptr<AudioSink> make_sdl_sink()
{
    return std::make_unique<VitaAudioSink>();
}
