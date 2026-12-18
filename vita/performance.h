#pragma once

#include <cstdint>
#include <cstdio>

#include <psp2/kernel/threadmgr.h>

struct VitaPerfOptions {
    bool enabled;
    bool fast_present;
    bool silent_output;
    bool direct_surface;
};

extern VitaPerfOptions vita_perf;
extern "C" int vita_audio_play_peak_mode;
extern "C" int vita_audio_decode_pan;
extern "C" int vita_audio_render_spans;
void vita_read_perf_options(const char *writable_profile);
void vita_configure_mmio_buffer(FILE *file, const char *path);

struct X86;
extern bool vita_probe_indexed_present;
void vita_capture_indexed_input(const X86 &cpu);

struct VitaPerfMetric {
    uint64_t total = 0;
    uint64_t maximum = 0;

    void add(uint64_t value)
    {
        total += value;
        if (value > maximum)
            maximum = value;
    }

    void print(FILE *log, const char *name, unsigned samples) const
    {
        fprintf(log, " %s_avg_us=%llu %s_max_us=%llu", name,
            (unsigned long long)(total / samples), name, (unsigned long long)maximum);
    }
};

enum class VitaPerfPhase : unsigned {
    blit, lock, unlock, flip, recorder, sleep, wait, palette, sprite, audio_play, audio_peak_scan, audio_prepare, audio_decode_pan, audio_publish, audio_render_wait,
    scheduler, file_read, native_delay,
    file_write, file_sync, surface_diff, surface_baseline,
    probe_peek, probe_dispatch, probe_input, probe_window_timers, probe_host_timers, probe_gdi,
    probe_message_tail, probe_message_call,
    probe_timer_display, probe_timer_mixer, probe_timer_file_audio, probe_timer_input,
    probe_timer_winmm, probe_mmio_read, probe_mmio_seek, probe_dsound_stream, count
};

extern thread_local bool vita_perf_main;

class VitaPerfScope {
public:
    explicit VitaPerfScope(VitaPerfPhase phase, bool enabled = true);
    ~VitaPerfScope();

private:
    VitaPerfPhase phase_;
    unsigned gap_parent_ = 0;
    uint64_t start_ = 0;
};

void vita_perf_report_guest(FILE *log, uint64_t now);

extern bool vita_write_trace_enabled;
void vita_trace_write(int fd, size_t requested, int64_t result, int error, uint64_t elapsed);
