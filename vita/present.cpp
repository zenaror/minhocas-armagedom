#include "hang_watch.h"
#include "audio_lanczos_cache.h"
#include "controls.h"
#include "display_mode.h"
#include "menu_keyboard.h"
#include "frame_trace.h"
#include "indexed_present.h"
#include "palette_pixels.h"
#include "perf_log_export.h"
#include "performance.h"
#include "present_gxm.h"
#include "dx/host_api.h"
#include "dx/coherence.h"
#include "runtime/display_seam.h"
#include "runtime/win32.h"
#include "runtime/x86.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <arm_neon.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <memory>
#include <new>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

bool vita_probe_indexed_present;

namespace {
constexpr int screen_width = 960;
constexpr int screen_height = 544;
constexpr unsigned frame_bytes = 2 * 1024 * 1024;
constexpr uint32_t black = 0xff000000;
static_assert(frame_bytes >= screen_width * screen_height * sizeof(uint32_t));

uint8_t *display_memory;
unsigned back_buffer;
bool reported_frame;
bool defer_display_wait;
bool alternate_display_wait;
bool gxm_requested, gxm_alternate, gxm_available, gxm_selected;
bool gxm_queue_selected, gxm_queue_alternate;
bool gxm_audio_factorial;
bool normal_indexed_present;
bool normal_queue_requested;
thread_local bool indexed_present_owner;
unsigned factorial_window;
// Each four-window block covers all conditions. Within a full cycle,
// every condition occupies every position and precedes every other one.
constexpr unsigned factorial_order[] = {
    0, 1, 3, 2,
    1, 2, 0, 3,
    2, 3, 1, 0,
    3, 0, 2, 1,
};

int gxm_init_rc, gxm_copy_rc;
std::atomic<bool> p8_requested{};
bool p8_alternate, p8_selected, p8_failed;
std::atomic<uint32_t> p8_handoff_epoch{};
struct GxmWindow {
    VitaPerfMetric staging, draw, finish, queue_completion;
    unsigned frames = 0;
    unsigned failures = 0;
    unsigned retries = 0;
    unsigned p8_frames = 0, p8_retries = 0, p8_failures = 0, p8_ineligible = 0;
    unsigned queued = 0, completed = 0, queue_failures = 0;
} gxm_window;
constexpr int indexed_width = VITA_GAME_WIDTH;
constexpr int indexed_height = VITA_GAME_HEIGHT;
struct P8Frame {
    enum class Stage { empty, palette_call, unlock_call, present };
    Stage stage = Stage::empty;
    const X86 *owner = nullptr;
    uint32_t epoch = 0, target = 0, target_pitch = 0;
    VitaGxmIndexedInput input{};
    uint32_t palette[256];
};
P8Frame p8_frame;
bool audit_p8_surface;
unsigned audit_p8_target;
struct P8SurfaceAudit {
    unsigned presented = 0;
    unsigned locks = 0, full_locks = 0;
    unsigned lock_flags = 0, lock_caller = 0;
    bool mixed_lock_flags = false, mixed_lock_callers = false;
    unsigned reads[HOST_READ_REASON_COUNT]{};
} p8_audit;

struct IndexedInput {
    const uint8_t *target = nullptr;
    unsigned pitch = 0;
    uint32_t return_pc = 0;
    uint8_t pixels[indexed_width * indexed_height];
    uint32_t palette[256];
};
std::unique_ptr<IndexedInput> indexed_input;
struct IndexedProbeWindow {
    unsigned candidates = 0;
    unsigned replaced = 0;
    unsigned matches = 0;
    uint32_t matched_return_pc = 0;
    unsigned mixed_callers = 0;
    unsigned missing = 0;
    unsigned different_frames = 0;
    unsigned different_pixels = 0;
    unsigned different_max = 0;
} indexed_window;

void validate_indexed_input(const uint8_t *surface, unsigned pitch)
{
    if (!indexed_input || indexed_input->target != surface || indexed_input->pitch != pitch) {
        ++indexed_window.missing;
        return;
    }
    if (!indexed_window.matches)
        indexed_window.matched_return_pc = indexed_input->return_pc;
    else if (indexed_window.matched_return_pc != indexed_input->return_pc)
        ++indexed_window.mixed_callers;
    ++indexed_window.matches;
    indexed_input->target = nullptr;
    unsigned differences = 0;
    for (int y = 0; y < indexed_height; ++y) {
        const auto *pixels = surface + y * pitch;
        const auto *indices = indexed_input->pixels + y * indexed_width;
        for (int x = 0; x < indexed_width; ++x) {
            uint32_t actual;
            memcpy(&actual, pixels + x * 4, sizeof actual);
            const uint32_t expected = indexed_input->palette[indices[x]];
            differences += ((actual ^ expected) & 0x00ffffffu) != 0;
        }
    }
    indexed_window.different_frames += differences != 0;
    indexed_window.different_pixels += differences;
    indexed_window.different_max = std::max(indexed_window.different_max, differences);
}

struct DisplayMemoryProbe {
    uint32_t *cached = nullptr;
    uint32_t *contiguous = nullptr;
    int cached_result = 0, contiguous_result = 0;
    unsigned frames = 0, tested = 0, samples = 0;
    int pixel_check = 0;
    VitaPerfMetric cdram_time, cached_time, contiguous_time;
} memory_probe;
bool probe_display_memory;
struct PendingFrame {
    void *base;
    int vcount;
    int x, y, width, height, source_width, source_height;
    uint32_t paused_match;
    bool queued_gxm = false;
    bool active_match = false;
    uint64_t trace_entry = 0;
    bool indexed = false;
} pending{};
bool scanout_locked;

struct DisplayPerf {
    FILE *log = nullptr;
    std::unique_ptr<char[]> log_buffer;
    uint64_t previous = 0;
    uint64_t window_start = 0;
    uint64_t report_end = 0, report_us = 0, flush_us = 0;
    VitaPerfMetric interval, copy, set, wait, acquire;
    unsigned samples = 0;
    unsigned errors = 0;
    unsigned deferred = 0;
    unsigned acquire_errors = 0;

    void open_log()
    {
        // Keep validation logging off the presentation thread by default.
        bool allow_async = true;
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-async-video-log", "r")) {
            allow_async = fgetc(option) == '1';
            fclose(option);
        }
        log = vita_open_perf_log(VitaPerfLog::video, allow_async);
        if (!log || vita_perf_log_is_async(VitaPerfLog::video, log))
            return;
        FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-buffered-video-log", "r");
        if (!option)
            return;
        const bool buffered = fgetc(option) == '1';
        fclose(option);
        if (!buffered)
            return;
        // Keep periodic telemetry writes off the present path for short captures.
        // stdio drains this buffer when it fills and on normal shutdown.
        constexpr size_t capacity = 1024 * 1024;
        log_buffer.reset(new (std::nothrow) char[capacity]);
        if (log_buffer && setvbuf(log, log_buffer.get(), _IOFBF, capacity) != 0)
            log_buffer.reset();
    }

    void record(uint64_t entry, uint64_t acquired, uint64_t copied, uint64_t submitted,
                uint64_t done, int set_result, int wait_result, bool did_defer)
    {
        if (vita_frame_trace_enabled) {
            const bool accepted = set_result == 0 && wait_result == 0;
            if (accepted) {
                bool paused = false;
                const bool in_match = vita_controls_match_frame(paused);
                vita_trace_present(entry, done, paused, in_match);
            }
            vita_trace_gap_present(entry, done, accepted);
        }
        if (!previous) {
            previous = window_start = entry;
            open_log();
            return;
        }
        if (!log)
            return;
        interval.add(entry - previous);
        copy.add(copied - acquired);
        acquire.add(acquired - entry);
        set.add(submitted - copied);
        wait.add(done - submitted);
        previous = entry;
        errors += set_result != 0 || wait_result != 0;
        deferred += did_defer;
        ++samples;
        if (done - window_start < 2000000)
            return;
        fprintf(log, "t_us=%llu frames=%u window_us=%llu fast=%d direct=%d errors=%u video_buffered=%d video_async=%d",
            (unsigned long long)done, samples, (unsigned long long)(done - window_start),
            normal_indexed_present || vita_perf.fast_present, vita_perf.direct_surface, errors,
            bool(log_buffer), vita_perf_log_is_async(VitaPerfLog::video, log));
        if (report_end) {
            fprintf(log, " previous_video_report_end_us=%llu previous_video_report_us=%llu"
                " previous_video_flush_us=%llu",
                (unsigned long long)report_end, (unsigned long long)report_us,
                (unsigned long long)flush_us);
        }
        interval.print(log, "interval", samples);
        copy.print(log, "copy", samples);
        set.print(log, "set", samples);
        wait.print(log, "wait", samples);
        acquire.print(log, "acquire", samples);
        fprintf(log, " wait_defer=%d deferred_frames=%u acquire_errors=%u",
            defer_display_wait, deferred, acquire_errors);
        if (probe_display_memory) {
            fprintf(log, " memprobe_samples=%u memprobe_pixels=%d memprobe_ram_rc=%d memprobe_phy_rc=%d",
                memory_probe.samples, memory_probe.pixel_check,
                memory_probe.cached_result, memory_probe.contiguous_result);
            if (memory_probe.samples) {
                memory_probe.cdram_time.print(log, "memprobe_cdram", memory_probe.samples);
                memory_probe.cached_time.print(log, "memprobe_ram", memory_probe.samples);
                memory_probe.contiguous_time.print(log, "memprobe_phy", memory_probe.samples);
            }
            memory_probe.samples = 0;
            memory_probe.cdram_time = memory_probe.cached_time = memory_probe.contiguous_time = {};
        }
        if (gxm_requested) {
            fprintf(log, " gxm_mode=%d gxm_init_rc=%d gxm_copy_rc=%d gxm_frames=%u gxm_failures=%u gxm_retries=%u",
                gxm_selected, gxm_init_rc, gxm_copy_rc, gxm_window.frames, gxm_window.failures, gxm_window.retries);
            if (gxm_window.frames) {
                gxm_window.staging.print(log, "gxm_staging", gxm_window.frames);
                gxm_window.draw.print(log, "gxm_draw", gxm_window.frames);
                gxm_window.finish.print(log, "gxm_finish", gxm_window.frames);
            }
            if (p8_requested) {
                fprintf(log, " p8_mode=%d p8_frames=%u p8_retries=%u p8_failures=%u p8_ineligible=%u",
                    p8_selected, gxm_window.p8_frames, gxm_window.p8_retries,
                    gxm_window.p8_failures, gxm_window.p8_ineligible);
                if (p8_alternate)
                    p8_selected = !p8_selected;
            }
            if (gxm_queue_selected || gxm_queue_alternate || gxm_audio_factorial) {
                fprintf(log, " gxm_queue=%d gpu_queued=%u gpu_completed=%u gpu_queue_failures=%u",
                    gxm_queue_selected, gxm_window.queued, gxm_window.completed, gxm_window.queue_failures);
                if (gxm_window.completed)
                    gxm_window.queue_completion.print(log, "gpu_completion", gxm_window.completed);
            }
            gxm_window = {};
            if (gxm_queue_alternate)
                gxm_queue_selected = !gxm_queue_selected;
            if (gxm_alternate)
                gxm_selected = !gxm_selected;
        }
        if (vita_probe_indexed_present) {
            fprintf(log, " p8_candidate=%u p8_replaced=%u p8_match=%u p8_missing=%u"
                " p8_return_pc=%08x p8_mixed_callers=%u p8_diff_frames=%u p8_diff_pixels=%u p8_diff_max=%u",
                indexed_window.candidates, indexed_window.replaced, indexed_window.matches,
                indexed_window.missing, indexed_window.matched_return_pc,
                indexed_window.mixed_callers, indexed_window.different_frames,
                indexed_window.different_pixels, indexed_window.different_max);
            indexed_window = {};
        }
        if (gxm_audio_factorial) {
            fprintf(log, " factorial_window=%u factorial_mode=%u",
                factorial_window, unsigned(gxm_queue_selected) | (unsigned(vita_audio_lanczos_enabled()) << 1));
        }
        if (audit_p8_surface) {
            fprintf(log, " p8_audit_presented=%u p8_audit_locks=%u p8_audit_full_locks=%u"
                " p8_audit_lock_flags=%08x p8_audit_lock_caller=%08x p8_audit_mixed_flags=%d"
                " p8_audit_mixed_callers=%d",
                p8_audit.presented, p8_audit.locks, p8_audit.full_locks,
                p8_audit.lock_flags, p8_audit.lock_caller,
                p8_audit.mixed_lock_flags, p8_audit.mixed_lock_callers);
            for (unsigned i = 0; i < HOST_READ_REASON_COUNT; ++i)
                fprintf(log, " p8_audit_read%u=%u", i, p8_audit.reads[i]);
            p8_audit = {};
        }
        vita_perf_report_guest(log, done);
        if (vita_frame_trace_enabled)
            vita_trace_report(log);
        fputc('\n', log);
        const uint64_t flush_start = !log_buffer && vita_frame_trace_enabled
            ? sceKernelGetSystemTimeWide() : 0;
        if (!log_buffer)
            fflush(log);
        if (vita_frame_trace_enabled) {
            report_end = sceKernelGetSystemTimeWide();
            report_us = report_end - done;
            flush_us = flush_start ? report_end - flush_start : 0;
            vita_trace_video_report(report_us);
        }
        window_start = done;
        interval = copy = set = wait = acquire = {};
        samples = errors = deferred = acquire_errors = 0;
        if (alternate_display_wait)
            defer_display_wait = !defer_display_wait;
        if (gxm_audio_factorial) {
            const unsigned mode = factorial_order[++factorial_window % std::size(factorial_order)];
            gxm_queue_selected = (mode & 1u) != 0;
            vita_audio_lanczos_select((mode & 2u) != 0);
        }

    }
} display_perf;

struct FrameArea {
    int width;
    int height;
};
FrameArea previous_area[2]{};

uint32_t *prepare_probe_buffer(const char *name, SceKernelMemBlockType type, int &result)
{
    const SceUID memory = sceKernelAllocMemBlock(name, type, frame_bytes, nullptr);
    if (memory < 0) {
        result = memory;
        return nullptr;
    }
    void *base = nullptr;
    result = sceKernelGetMemBlockBase(memory, &base);
    if (result < 0 || !base) {
        sceKernelFreeMemBlock(memory);
        return nullptr;
    }
    return static_cast<uint32_t *>(base);
}

bool prepare_buffers()
{
    const SceUID memory = sceKernelAllocMemBlock("wa_framebuffers",
        SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * frame_bytes, nullptr);
    if (memory < 0)
        return false;

    void *base = nullptr;
    if (sceKernelGetMemBlockBase(memory, &base) < 0 || !base) {
        sceKernelFreeMemBlock(memory);
        return false;
    }
    // The display can still scan the last submitted buffer during process shutdown.
    display_memory = static_cast<uint8_t *>(base);
    if (vita_perf.enabled) {
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-display-defer", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            defer_display_wait = mode == '1';
            alternate_display_wait = mode == '2';
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-display-pool-probe", "r")) {
            probe_display_memory = fgetc(option) == '1';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-p8-surface-audit", "r")) {
            audit_p8_surface = fgetc(option) == '1';
            fclose(option);
        }
        if (!normal_indexed_present) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-gxm-present", "r")) {
                const int mode = fgetc(option);
                fclose(option);
                gxm_requested = mode == '1' || mode == '2';
                gxm_alternate = mode == '2';
                gxm_selected = mode == '1';
            }
            if (gxm_requested) {
                if (FILE *indexed = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-gxm-p8", "r")) {
                    const int p8_mode = fgetc(indexed);
                    fclose(indexed);
                    p8_requested = p8_mode == '1' || p8_mode == '2';
                    p8_alternate = p8_mode == '2';
                    p8_selected = p8_mode == '1';
                }
                if (FILE *queue = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-gxm-queue", "r")) {
                    const int queue_mode = fgetc(queue);
                    fclose(queue);
                    gxm_queue_selected = queue_mode == '1';
                    gxm_queue_alternate = queue_mode == '2';
                    gxm_audio_factorial = queue_mode == '3';
                    if (gxm_audio_factorial)
                        vita_audio_lanczos_select(false);
                }
            }
        }
    }
    if (normal_indexed_present) {
        gxm_requested = gxm_selected = true;
        p8_requested = p8_selected = true;
        gxm_queue_selected = normal_queue_requested;
        defer_display_wait = alternate_display_wait = false;
    }
    if (gxm_requested) {
        gxm_init_rc = vita_gxm_init(display_memory, frame_bytes, p8_requested,
            gxm_queue_selected || gxm_queue_alternate || gxm_audio_factorial);
        gxm_available = gxm_init_rc == 0;
    }
    if (probe_display_memory) {
        memory_probe.cached = prepare_probe_buffer("wa_probe_ram",
            SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, memory_probe.cached_result);
        memory_probe.contiguous = prepare_probe_buffer("wa_probe_phy",
            SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, memory_probe.contiguous_result);
    }
    return true;
}

void lock_scanout(vita_hang::ScanoutStage stage, int wait_result, int get_result, int vcount,
                  bool descriptor_matches)
{
    scanout_locked = true;
    ++display_perf.acquire_errors;
    vita_hang::scanout_failed(stage, wait_result, get_result, pending.vcount, vcount, descriptor_matches);
    if (display_perf.log) {
        fprintf(display_perf.log,
            "scanout_locked wait_rc=%d get_rc=%d submitted_vcount=%d observed_vcount=%d descriptor_matches=%d\n",
            wait_result, get_result, pending.vcount, vcount, descriptor_matches);
    }
}

constexpr bool scanout_vcount_advanced(int submitted, int observed)
{
    if (submitted < 0 || observed < 0)
        return false;
    // Retail Vita wraps at 16 bits. A pending frame must be confirmed within
    // half a counter cycle to distinguish progress from an older count.
    const auto elapsed = static_cast<uint16_t>(observed - submitted);
    return elapsed != 0 && elapsed < 0x8000u;
}

static_assert(scanout_vcount_advanced(65534, 0));
static_assert(scanout_vcount_advanced(65535, 0));
static_assert(scanout_vcount_advanced(42, 43));
static_assert(!scanout_vcount_advanced(42, 42));
static_assert(!scanout_vcount_advanced(0, 65534));
static_assert(!scanout_vcount_advanced(42, 41));
static_assert(!scanout_vcount_advanced(0, 32768));
static_assert(!scanout_vcount_advanced(-1, 0));
static_assert(!scanout_vcount_advanced(65534, -1));

bool acquire_scanout_slot()
{
    vita_hang::Scope hang(vita_hang::Phase::scanout);
    if (scanout_locked)
        return false;
    if (!pending.base)
        return true;
    const bool queued = pending.queued_gxm;
    if (pending.queued_gxm) {
        uint64_t callback_us = 0;
        vita_hang::Scope gpu_wait(vita_hang::Phase::gpu_queue_wait);
        const int result = vita_gxm_collect_queued(pending.vcount, callback_us);
        if (result != 0) {
            ++gxm_window.queue_failures;
            lock_scanout(vita_hang::ScanoutStage::queue_collect, result, 0, -1, false);
            return false;
        }
        ++gxm_window.completed;
        gxm_window.queue_completion.add(callback_us);
        pending.queued_gxm = false;
    }
    const int wait_result = [] {
        vita_hang::Scope display_wait(vita_hang::Phase::display_wait);
        return sceDisplayWaitSetFrameBuf();
    }();
    const int vcount = sceDisplayGetVcount();
    SceDisplayFrameBuf current = {sizeof(SceDisplayFrameBuf)};
    const int get_result = sceDisplayGetFrameBuf(&current, SCE_DISPLAY_SETBUF_IMMEDIATE);
    const bool descriptor_matches = get_result == 0 && current.base == pending.base &&
        current.pitch == screen_width && current.width == screen_width &&
        current.height == screen_height && current.pixelformat == SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    if (wait_result != 0 || !descriptor_matches || !scanout_vcount_advanced(pending.vcount, vcount)) {
        // The earlier request no longer establishes ownership. Keep both
        // allocations immutable for the rest of this process.
        lock_scanout(vita_hang::ScanoutStage::display_acquire, wait_result, get_result, vcount,
            descriptor_matches);
        return false;
    }
    if (vcount < pending.vcount)
        vita_hang::scanout_wrapped(pending.vcount, vcount);
    vita_controls_frame_presented(pending.x, pending.y, pending.width, pending.height,
        pending.source_width, pending.source_height, pending.paused_match);
    vita_hang::frame_confirmed(pending.active_match && !pending.paused_match);
    if (vita_round_cadence_enabled)
        vita_trace_round_confirmed(pending.trace_entry, sceKernelGetSystemTimeWide(),
            pending.active_match, pending.paused_match != 0, pending.indexed, queued);
    back_buffer ^= 1;
    pending = {};
    return true;
}

uint32_t display_pixel(const uint8_t *source, int bpp, const uint32_t *palette)
{
    uint32_t rgb = 0;
    if (bpp == 32) {
        memcpy(&rgb, source, sizeof rgb);
    } else if (bpp == 16) {
        uint16_t value;
        memcpy(&value, source, sizeof value);
        const uint32_t red = (value >> 11) & 31;
        const uint32_t green = (value >> 5) & 63;
        const uint32_t blue = value & 31;
        rgb = ((red << 3 | red >> 2) << 16) |
              ((green << 2 | green >> 4) << 8) |
              (blue << 3 | blue >> 2);
    } else if (palette) {
        rgb = palette[*source];
    }

    return black | ((rgb & 0xff0000) >> 16) | (rgb & 0x00ff00) | ((rgb & 0xff) << 16);
}

inline uint32x4_t display_pixels(uint8x16_t pixels, uint32x4_t alpha)
{
    const uint32x4_t swapped = vreinterpretq_u32_u8(vrev32q_u8(pixels));
    return vorrq_u32(alpha, vshrq_n_u32(swapped, 8));
}

void copy_display_row(const uint8_t *in, uint32_t *out, int width)
{
    const uint32x4_t alpha = vdupq_n_u32(black);
    int x = 0;
    for (; x + 16 <= width; x += 16) {
        const uint8x16_t first = vld1q_u8(in + 4 * x);
        const uint8x16_t second = vld1q_u8(in + 4 * x + 16);
        const uint8x16_t third = vld1q_u8(in + 4 * x + 32);
        const uint8x16_t fourth = vld1q_u8(in + 4 * x + 48);
        vst1q_u32(out + x, display_pixels(first, alpha));
        vst1q_u32(out + x + 4, display_pixels(second, alpha));
        vst1q_u32(out + x + 8, display_pixels(third, alpha));
        vst1q_u32(out + x + 12, display_pixels(fourth, alpha));
    }
    for (; x + 4 <= width; x += 4)
        vst1q_u32(out + x, display_pixels(vld1q_u8(in + 4 * x), alpha));
    for (; x < width; ++x) {
        uint32_t rgb;
        memcpy(&rgb, in + 4 * x, sizeof rgb);
        out[x] = black | (__builtin_bswap32(rgb) >> 8);
    }
}

void copy_display_rows(const uint8_t *source, int pitch, uint32_t *target, int width, int height)
{
    for (int y = 0; y < height; ++y)
        copy_display_row(source + static_cast<size_t>(y) * pitch, target + y * screen_width, width);
}

void probe_display_rows(const uint8_t *source, int pitch, uint32_t *target, int offset,
    int width, int height)
{
    uint32_t *destinations[] = {target, memory_probe.cached + offset, memory_probe.contiguous + offset};
    VitaPerfMetric *times[] = {&memory_probe.cdram_time, &memory_probe.cached_time,
        &memory_probe.contiguous_time};
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned pool = (memory_probe.tested + i) % 3;
        const uint64_t start = sceKernelGetSystemTimeWide();
        copy_display_rows(source, pitch, destinations[pool], width, height);
        times[pool]->add(sceKernelGetSystemTimeWide() - start);
    }
    if (!memory_probe.tested) {
        memory_probe.pixel_check = 1;
        for (int y = 0; y < height; ++y) {
            const size_t bytes = width * sizeof(uint32_t);
            const int row = y * screen_width;
            if (memcmp(destinations[0] + row, destinations[1] + row, bytes) ||
                    memcmp(destinations[0] + row, destinations[2] + row, bytes)) {
                memory_probe.pixel_check = -1;
                break;
            }
        }
    }
    ++memory_probe.tested;
    ++memory_probe.samples;
}

// The original front end uses a Windows cursor, which sits outside DirectDraw.
void draw_menu_cursor(uint32_t *frame, int x, int y, int left, int top, int right, int bottom)
{
    int32_t width, height, hotspot_x, hotspot_y;
    const uint32_t *pixels = nullptr;
    if (host_cursor_image(nullptr, &width, &height, &hotspot_x, &hotspot_y, &pixels)) {
        const int origin_x = x - hotspot_x;
        const int origin_y = y - hotspot_y;
        for (int row = std::max(origin_y, top); row < std::min(origin_y + height, bottom); ++row) {
            for (int col = std::max(origin_x, left); col < std::min(origin_x + width, right); ++col) {
                const uint32_t pixel = pixels[(row - origin_y) * width + col - origin_x];
                const uint32_t alpha = pixel >> 24;
                if (!alpha)
                    continue;
                const uint32_t source = display_pixel(reinterpret_cast<const uint8_t *>(&pixel), 32, nullptr);
                auto &destination = frame[row * screen_width + col];
                uint32_t blended = black;
                for (unsigned shift = 0; shift < 24; shift += 8) {
                    const uint32_t src = (source >> shift) & 255;
                    const uint32_t dst = (destination >> shift) & 255;
                    blended |= ((src * alpha + dst * (255 - alpha) + 127) / 255) << shift;
                }
                destination = blended;
            }
        }
        return;
    }
    // The default cursor has no guest bitmap. Draw a small outlined arrow.
    for (int row = std::max(y, top); row < std::min(y + 16, bottom); ++row) {
        const int tip = x + (row - y + 1) / 2;
        for (int col = std::max(x, left); col <= tip && col < right; ++col)
            frame[row * screen_width + col] = (col == x || col == tip || row == y + 15)
                ? black : 0xffffffff;
    }
}

void record_first_frame(int width, int height, int bpp)
{
    if (reported_frame)
        return;
    reported_frame = true;
    FILE *log = fopen("ux0:data/WormsArmageddon/presentation.log", "w");
    if (log) {
        fprintf(log, "first_frame width=%d height=%d bpp=%d\n", width, height, bpp);
        fclose(log);
    }
}
} // namespace

namespace {
constexpr uint32_t indexed_call_return = 0x0059ee01u;
// Vtable 0x676b90 slot 0x48 calls 0059d3b0 -> 0059d300. Until its
// call at 0059d322 the wrapper reads surface pointers and stores only to ESP.
constexpr uint32_t indexed_unlock_target = 0x0059d3b0u;
constexpr uint32_t indexed_unlock_return = 0x0059d324u;

bool p8_same_turn(const X86 *cpu, P8Frame::Stage stage)
{
    return p8_frame.stage == stage && p8_frame.owner == cpu &&
        p8_frame.epoch == p8_handoff_epoch.load(std::memory_order_relaxed);
}

bool p8_guest_range(uint32_t address, uint32_t bytes)
{
    return address >= GUEST_NULL_LIMIT && bytes <= GUEST_SIZE && address <= GUEST_SIZE - bytes;
}

bool p8_overlap(uint32_t a, uint32_t a_size, uint32_t b, uint32_t b_size)
{
    return a < b + b_size && b < a + a_size;
}
} // namespace

void vita_configure_indexed_present()
{
    indexed_present_owner = true;
    int mode = '2';
    if (FILE *option = fopen("ux0:data/WormsArmageddon/render-p8", "r")) {
        mode = fgetc(option);
        fclose(option);
    }
    normal_indexed_present = mode == '1' || mode == '2';
    normal_queue_requested = mode == '2';
    fprintf(stderr, "play-present indexed=%d queue=%d\n", normal_indexed_present, normal_queue_requested);
}

bool vita_normal_indexed_present()
{
    return normal_indexed_present;
}

void vita_p8_handoff()
{
    if (p8_requested.load(std::memory_order_relaxed))
        p8_handoff_epoch.fetch_add(1, std::memory_order_relaxed);
}

void vita_p8_audit_read(unsigned target, unsigned reason)
{
    if (vita_perf_main && audit_p8_surface && audit_p8_target != 0 && target == audit_p8_target &&
            reason < HOST_READ_REASON_COUNT)
        ++p8_audit.reads[reason];
}

void vita_p8_audit_lock(const X86 *cpu, unsigned target, unsigned flags, bool full)
{
    if (!vita_perf_main || !audit_p8_surface || audit_p8_target == 0 || target != audit_p8_target)
        return;
    const uint32_t sp = cpu->r[R_ESP];
    const unsigned caller = p8_guest_range(sp, 4) ? rd32(sp) : 0;
    if (p8_audit.locks == 0) {
        p8_audit.lock_flags = flags;
        p8_audit.lock_caller = caller;
    } else {
        p8_audit.mixed_lock_flags |= p8_audit.lock_flags != flags;
        p8_audit.mixed_lock_callers |= p8_audit.lock_caller != caller;
    }
    ++p8_audit.locks;
    p8_audit.full_locks += full;
}

extern "C" void vita_p8_capture(X86 *cpu)
{
    if (vita_perf_main && audit_p8_surface)
        audit_p8_target = 0;
    if (!p8_selected || !indexed_present_owner || p8_failed || !gxm_available ||
            !gxm_selected)
        return;
    p8_frame.stage = P8Frame::Stage::empty;
    bool paused = false;
    if (!vita_controls_match_frame(paused) || paused)
        return;
    const uint32_t sp = cpu->r[R_ESP];
    if (!p8_guest_range(sp, 24) || rd32(sp) != indexed_call_return ||
            cpu->r[R_EAX] != indexed_height || rd32(sp + 4) != indexed_width)
        return;

    const uint32_t source = cpu->r[R_ECX];
    const uint32_t src_pitch = rd32(sp + 8);
    const uint32_t target = rd32(sp + 12);
    const uint32_t dst_pitch = rd32(sp + 16);
    const uint32_t lut = rd32(sp + 20);
    if (src_pitch < indexed_width || src_pitch > 8192 ||
            dst_pitch < indexed_width * 4 || dst_pitch > 32768 || sp < GUEST_NULL_LIMIT + 20)
        return;
    const uint32_t src_bytes = (indexed_height - 1) * src_pitch + indexed_width;
    const uint32_t dst_bytes = (indexed_height - 1) * dst_pitch + indexed_width * 4;
    constexpr unsigned lut_bytes = sizeof(P8Frame::palette);
    if (!p8_guest_range(source, src_bytes) || !p8_guest_range(target, dst_bytes) ||
            !p8_guest_range(lut, lut_bytes) ||
            p8_overlap(target, dst_bytes, source, src_bytes) ||
            p8_overlap(target, dst_bytes, lut, lut_bytes) ||
            p8_overlap(target, dst_bytes, sp - 20, 44) ||
            p8_overlap(source, src_bytes, sp - 20, 44) ||
            p8_overlap(lut, lut_bytes, sp - 20, 44))
        return;

    p8_frame.owner = cpu;
    p8_frame.epoch = p8_handoff_epoch.load(std::memory_order_relaxed);
    p8_frame.target = target;
    p8_frame.target_pitch = dst_pitch;
    p8_frame.input = {RECOMP_GUEST_BASE + source, src_pitch, p8_frame.palette};
    memcpy(p8_frame.palette, RECOMP_GUEST_BASE + lut, lut_bytes);
    // The guest still runs the converter. The P8 source is borrowed only
    // within this call chain and only while ownership has not changed.
    p8_frame.stage = P8Frame::Stage::palette_call;
}

extern "C" void vita_p8_begin_unlock_call(X86 *cpu, unsigned target)
{
    if (!p8_requested || !indexed_present_owner)
        return;
    p8_frame.stage = target == indexed_unlock_target && p8_same_turn(cpu, P8Frame::Stage::palette_call)
        ? P8Frame::Stage::unlock_call : P8Frame::Stage::empty;
}

extern "C" void vita_p8_end_unlock_call()
{
    if (p8_requested && indexed_present_owner)
        p8_frame.stage = P8Frame::Stage::empty;
}

bool vita_p8_begin_present(const X86 *cpu, unsigned target, unsigned pitch)
{
    if (!p8_requested || !indexed_present_owner || !p8_same_turn(cpu, P8Frame::Stage::unlock_call) ||
            target != p8_frame.target || pitch != p8_frame.target_pitch)
        return false;
    const uint32_t sp = cpu->r[R_ESP];
    if (!p8_guest_range(sp, 4) || rd32(sp) != indexed_unlock_return)
        return false;
    p8_frame.stage = P8Frame::Stage::present;
    return true;
}

void vita_p8_end_present()
{
    p8_frame.stage = P8Frame::Stage::empty;
}


// Asynchronous palette expansion (opt-in, perf-async-palette). The 32-bit RGB
// copy of the P8 frame is dead data for the P8 presenter, so a worker expands
// a private snapshot of the indices while the guest continues. Every RGB reader
// waits first. Mode 2 runs the original converter and checks the predicted
// return state and RGB bytes without changing the result.
bool vita_install_perf_hook(uint32_t address, void (*observer)(X86 *, uint32_t));
namespace {
struct AsyncPalette {
    int mode = 0;
    SceUID thread = -1, work = -1;
    uint8_t *snapshot = nullptr;
    alignas(8) uint32_t palette[256];
    uint8_t *destination = nullptr;
    unsigned destination_pitch = 0;
    std::atomic<uint32_t> submitted{0}, completed{0};
    std::atomic<bool> barrier_installed{false};
    unsigned jobs = 0, fallbacks = 0, shadow_checked = 0, shadow_state_mismatch = 0, shadow_pixel_mismatch = 0,
        waits = 0;
    uint64_t wait_us = 0;
} async_palette;

#if defined(__arm__)
__attribute__((noinline)) uint32_t async_palette_row_stm(const uint8_t *src, uint8_t *dst, const uint8_t *lut, uint32_t count)
{
    uint32_t groups = count / 4;
    uint32_t last = 0;
    if (groups) {
        __asm__ volatile(
            "1:\n"
            "ldrb r4, [%[src]]\n"
            "ldrb r5, [%[src], #1]\n"
            "ldrb r6, [%[src], #2]\n"
            "ldrb r7, [%[src], #3]\n"
            "add %[src], %[src], #4\n"
            "ldr r4, [%[lut], r4, lsl #2]\n"
            "ldr r5, [%[lut], r5, lsl #2]\n"
            "ldr r6, [%[lut], r6, lsl #2]\n"
            "ldr r7, [%[lut], r7, lsl #2]\n"
            "stmia %[dst]!, {r4-r7}\n"
            "subs %[groups], %[groups], #1\n"
            "bne 1b\n"
            "mov %[last], r7\n"
            : [src] "+&r"(src), [dst] "+&r"(dst), [groups] "+&r"(groups), [last] "=&r"(last)
            : [lut] "r"(lut) : "r4", "r5", "r6", "r7", "cc", "memory");
    }
    const unsigned tail = count & 3;
    return tail ? wa_palette_pixels(src, dst, lut, tail) : last;
}
#endif

void async_palette_expand(const uint8_t *snapshot, uint8_t *destination, unsigned pitch, const uint8_t *lut)
{
    for (int y = 0; y < indexed_height; ++y) {
        const uint8_t *in = snapshot + static_cast<size_t>(y) * indexed_width;
        uint8_t *out = destination + static_cast<size_t>(y) * pitch;
#if defined(__arm__)
        if (!(reinterpret_cast<uintptr_t>(out) & 3u))
            async_palette_row_stm(in, out, lut, indexed_width);
        else
#endif
            vita_palette_pixels(in, out, lut, indexed_width);
    }
}

int async_palette_thread(SceSize, void *)
{
    for (;;) {
        if (sceKernelWaitSema(async_palette.work, 1, nullptr) < 0)
            break;
        async_palette_expand(async_palette.snapshot, async_palette.destination, async_palette.destination_pitch,
            reinterpret_cast<const uint8_t *>(async_palette.palette));
        async_palette.completed.fetch_add(1, std::memory_order_release);
    }
    return 0;
}

// Same count of taken back edges as the translated 005a2020 loops, with the
// same reset-and-poll rule as RECOMP_BACKEDGE.
void async_palette_backedges(X86 *cpu)
{
    uint64_t edges = uint64_t(indexed_height) * (indexed_width - 1) + (indexed_height - 1);
    while (edges) {
        const uint32_t room = 4096u - cpu->backedge_count;
        if (edges >= room) {
            edges -= room;
            cpu->backedge_count = 0;
            recomp_backedge_poll();
        } else {
            cpu->backedge_count += static_cast<uint32_t>(edges);
            edges = 0;
        }
    }
}

void async_palette_barrier_hook(X86 *cpu, uint32_t index)
{
    vita_async_palette_wait();
    recomp_base_ptrs[index](cpu);
}
} // namespace

extern "C" void vita_async_palette_wait(void)
{
    const uint32_t target = async_palette.submitted.load(std::memory_order_relaxed);
    if (async_palette.completed.load(std::memory_order_acquire) == target)
        return;
    const uint64_t start = sceKernelGetSystemTimeWide();
    while (async_palette.completed.load(std::memory_order_acquire) != target)
        sceKernelDelayThread(50);
    ++async_palette.waits;
    async_palette.wait_us += sceKernelGetSystemTimeWide() - start;
}

bool vita_async_palette_configure(int mode)
{
    if (mode != 1 && mode != 2)
        return false;
    async_palette.snapshot = static_cast<uint8_t *>(memalign(32, indexed_width * indexed_height));
    async_palette.work = sceKernelCreateSema("wa_palette_work", 0, 0, 1, nullptr);
    if (!async_palette.snapshot || async_palette.work < 0)
        return false;
    async_palette.thread = sceKernelCreateThread("wa_palette", async_palette_thread, 0x10000100, SCE_KERNEL_64KiB,
        0, 0, nullptr);
    if (async_palette.thread < 0 || sceKernelStartThread(async_palette.thread, 0, nullptr) < 0)
        return false;
    async_palette.mode = mode;
    vita_gxm_indexed_reference = true;
    fprintf(stderr, "async-palette mode=%d\n", mode);
    return true;
}

void vita_async_palette_report(FILE *log)
{
    if (!async_palette.mode)
        return;
    fprintf(log, " async_palette_mode=%d async_palette_jobs=%u async_palette_fallbacks=%u async_palette_waits=%u "
        "async_palette_wait_us=%llu async_palette_shadow=%u async_palette_state_mismatch=%u "
        "async_palette_pixel_mismatch=%u", async_palette.mode, async_palette.jobs, async_palette.fallbacks,
        async_palette.waits, static_cast<unsigned long long>(async_palette.wait_us), async_palette.shadow_checked,
        async_palette.shadow_state_mismatch, async_palette.shadow_pixel_mismatch);
    async_palette.jobs = async_palette.fallbacks = async_palette.waits = 0;
    async_palette.wait_us = 0;
}

// Installed on the guest palette converter 005a2020 (RET 0x14).
void vita_p8_async_hook(X86 *cpu, uint32_t index)
{
    auto original = [&] { recomp_base_ptrs[index](cpu); };
    const uint32_t sp = cpu->r[R_ESP];
    if (!async_palette.mode || !p8_same_turn(cpu, P8Frame::Stage::palette_call) || recomp_slow_calls ||
            g_watch_len || g_dirty_count || cpu->eflags_df || !p8_guest_range(sp, 24) ||
            rd32(sp) != indexed_call_return || cpu->r[R_EAX] != indexed_height || rd32(sp + 4) != indexed_width ||
            cpu->r[R_ECX] != static_cast<uint32_t>(p8_frame.input.pixels - RECOMP_GUEST_BASE) ||
            rd32(sp + 8) != p8_frame.input.pitch || rd32(sp + 12) != p8_frame.target ||
            rd32(sp + 16) != p8_frame.target_pitch || (rd32(sp + 20) & 3u)) {
        ++async_palette.fallbacks;
        original();
        return;
    }
    const uint32_t source = cpu->r[R_ECX], source_pitch = rd32(sp + 8), target = rd32(sp + 12),
        target_pitch = rd32(sp + 16), lut = rd32(sp + 20), return_pc = rd32(sp);
    const uint32_t saved[8] = {cpu->r[0], cpu->r[1], cpu->r[2], cpu->r[3], cpu->r[4], cpu->r[5], cpu->r[6], cpu->r[7]};
    if (!async_palette.barrier_installed.exchange(true)) {
        // Lock of the wrapper class (vtable 0x676b90 slot 0x44) is the only
        // DirectDraw route that exposes the RGB backing again.
        fprintf(stderr, "async-palette barrier-hook=%d\n",
            vita_install_perf_hook(rd32(0x00676b90u + 0x44u), &async_palette_barrier_hook));
    }
    vita_async_palette_wait();
    const uint8_t *base = RECOMP_GUEST_BASE;
    if (async_palette.mode == 2) {
        original();
        const uint32_t predicted_eax = target + (indexed_height - 1) * target_pitch + indexed_width * 4u;
        const uint32_t predicted_ecx = source + (indexed_height - 1) * source_pitch + indexed_width;
        const bool state_ok = cpu->r[R_EAX] == predicted_eax && cpu->r[R_ECX] == predicted_ecx &&
            cpu->r[R_EDX] == indexed_width && cpu->r[R_EBX] == saved[R_EBX] && cpu->r[R_ESI] == saved[R_ESI] &&
            cpu->r[R_EDI] == saved[R_EDI] && cpu->r[R_EBP] == saved[R_EBP] && cpu->r[R_ESP] == sp + 24 &&
            cpu->eip == return_pc;
        ++async_palette.shadow_checked;
        if (!state_ok) {
            if (++async_palette.shadow_state_mismatch <= 3)
                fprintf(stderr, "async-palette state mismatch eax=%08x/%08x ecx=%08x/%08x edx=%08x ebx=%08x/%08x "
                    "esi=%08x/%08x edi=%08x/%08x ebp=%08x/%08x esp=%08x/%08x eip=%08x/%08x\n",
                    cpu->r[R_EAX], predicted_eax, cpu->r[R_ECX], predicted_ecx, cpu->r[R_EDX], cpu->r[R_EBX],
                    saved[R_EBX], cpu->r[R_ESI], saved[R_ESI], cpu->r[R_EDI], saved[R_EDI], cpu->r[R_EBP],
                    saved[R_EBP], cpu->r[R_ESP], sp + 24, cpu->eip, return_pc);
        }
        // The guest source still holds the same indices: expand privately and compare.
        for (int y = 0; y < indexed_height; ++y)
            memcpy(async_palette.snapshot + static_cast<size_t>(y) * indexed_width,
                base + source + static_cast<size_t>(y) * source_pitch, indexed_width);
        static uint8_t *scratch;
        if (!scratch)
            scratch = static_cast<uint8_t *>(memalign(32, indexed_height * indexed_width * 4u));
        if (scratch) {
            async_palette_expand(async_palette.snapshot, scratch, indexed_width * 4u, base + lut);
            bool same = true;
            for (int y = 0; y < indexed_height && same; ++y)
                same = !memcmp(scratch + static_cast<size_t>(y) * indexed_width * 4u,
                    base + target + static_cast<size_t>(y) * target_pitch, indexed_width * 4u);
            if (!same)
                ++async_palette.shadow_pixel_mismatch;
        }
        return;
    }
    for (int y = 0; y < indexed_height; ++y)
        memcpy(async_palette.snapshot + static_cast<size_t>(y) * indexed_width,
            base + source + static_cast<size_t>(y) * source_pitch, indexed_width);
    memcpy(async_palette.palette, base + lut, sizeof async_palette.palette);
    async_palette.destination = const_cast<uint8_t *>(RECOMP_GUEST_BASE) + target;
    async_palette.destination_pitch = target_pitch;
    ++async_palette.jobs;
    async_palette.submitted.fetch_add(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    sceKernelSignalSema(async_palette.work, 1);

    // State the translated converter leaves at its return, without the
    // instruction-level scratch it spills below ESP.
    wr32(sp + 20, 0);
    cpu->r[R_EAX] = target + (indexed_height - 1) * target_pitch + indexed_width * 4u;
    cpu->r[R_ECX] = source + (indexed_height - 1) * source_pitch + indexed_width;
    cpu->r[R_EDX] = indexed_width;
    cpu->eflags_zf = 1;
    cpu->eflags_cf = cpu->eflags_sf = cpu->eflags_of = cpu->eflags_af = 0;
    cpu->eflags_pf = 1;
    cpu->eip = return_pc;
    cpu->r[R_ESP] = sp + 24;
    async_palette_backedges(cpu);
    recomp_return(cpu);
}

void vita_capture_indexed_input(const X86 &cpu)
{
    const uint32_t sp = cpu.r[R_ESP];
    if (sp < GUEST_NULL_LIMIT || sp > GUEST_SIZE - 24 || cpu.r[R_EAX] != indexed_height ||
            rd32(sp + 4) != indexed_width)
        return;

    // Pinned 3.8.1 palette expansion. Read the LUT before the guest reuses
    // its stack slot. Keep the probe on the main thread and leave pixels intact.
    const uint32_t source = cpu.r[R_ECX];
    const uint32_t source_pitch = rd32(sp + 8);
    const uint32_t target = rd32(sp + 12);
    const uint32_t target_pitch = rd32(sp + 16);
    const uint32_t lut = rd32(sp + 20);
    if (source_pitch < indexed_width || source_pitch > 8192 ||
            target_pitch < indexed_width * 4 || target_pitch > 32768 ||
            source < GUEST_NULL_LIMIT || source > GUEST_SIZE - ((indexed_height - 1) * source_pitch + indexed_width) ||
            target < GUEST_NULL_LIMIT || target > GUEST_SIZE - ((indexed_height - 1) * target_pitch + indexed_width * 4) ||
            lut < GUEST_NULL_LIMIT || lut > GUEST_SIZE - sizeof(IndexedInput::palette))
        return;
    if (!indexed_input)
        indexed_input.reset(new (std::nothrow) IndexedInput);
    if (!indexed_input)
        return;

    ++indexed_window.candidates;
    indexed_window.replaced += indexed_input->target != nullptr;
    indexed_input->target = RECOMP_GUEST_BASE + target;
    indexed_input->pitch = target_pitch;
    indexed_input->return_pc = rd32(sp);
    const auto *pixels = RECOMP_GUEST_BASE + source;
    for (int y = 0; y < indexed_height; ++y)
        memcpy(indexed_input->pixels + y * indexed_width, pixels + y * source_pitch, indexed_width);
    memcpy(indexed_input->palette, RECOMP_GUEST_BASE + lut, sizeof indexed_input->palette);
}

void host_present(const void *pixels, int width, int height, int bpp, const uint32_t *palette, int pitch)
{
    using vita_hang::PresentResult;
    using vita_hang::ScanoutStage;
    vita_hang::Scope hang(vita_hang::Phase::present);
    vita_hang::present_attempt(PresentResult::entered);
    const uint64_t entry = vita_perf.enabled ? sceKernelGetSystemTimeWide() : 0;
    if (!pixels || width < 1 || height < 1 || width > 16384 || height > 16384 ||
            (bpp != 8 && bpp != 16 && bpp != 32) || pitch < width * (bpp / 8)) {
        vita_hang::present_attempt(PresentResult::invalid_surface);
        return;
    }
    if (!display_memory && !prepare_buffers()) {
        vita_hang::present_attempt(PresentResult::no_buffers);
        return;
    }
    if (!acquire_scanout_slot()) {
        vita_hang::present_attempt(PresentResult::acquire_failed);
        return;
    }
    const uint64_t acquired = vita_perf.enabled ? sceKernelGetSystemTimeWide() : 0;

    auto *target = reinterpret_cast<uint32_t *>(display_memory + back_buffer * frame_bytes);
    const auto *source = static_cast<const uint8_t *>(pixels);
    bool probe_paused = false;
    if (vita_probe_indexed_present && vita_perf_main && bpp == 32 &&
            width == indexed_width && height == indexed_height &&
            vita_controls_match_frame(probe_paused) && !probe_paused)
        validate_indexed_input(source, pitch);

    const bool fixed_menu_canvas = width == VITA_MENU_WIDTH && height == VITA_MENU_HEIGHT &&
        vita_frontend_visible();
    const bool gameplay_size = width == indexed_width && height == indexed_height;
    bool paused_gxm = false;
    const bool gameplay = gameplay_size && vita_controls_match_frame(paused_gxm);
    int output_width = width;
    int output_height = height;
    if (VITA_ASPECT_PROBE && gameplay) {
        output_width = screen_width;
        output_height = screen_height;
    } else if (width > screen_width || height > screen_height) {
        if (width * screen_height > height * screen_width) {
            output_width = screen_width;
            output_height = std::max(1, height * screen_width / width);
        } else {
            output_height = screen_height;
            output_width = std::max(1, width * screen_height / height);
        }
    }
    auto &area = previous_area[back_buffer];
    const bool fast_present = normal_indexed_present || vita_perf.fast_present;
    // The original menus use a centered 640×480 canvas. Each scanout slot
    // retains its black margins until the geometry or the keyboard changes.
    const bool use_native_copy = fast_present || fixed_menu_canvas;
    if (!use_native_copy || area.width != output_width || area.height != output_height) {
        std::fill_n(target, screen_width * screen_height, black);
        area = {output_width, output_height};
    }
    const int x_offset = (screen_width - output_width) / 2;
    const int y_offset = (screen_height - output_height) / 2;
    const int pixel_bytes = bpp / 8;
    const int step_x = (width << 16) / output_width;
    const int step_y = (height << 16) / output_height;
    const bool fast_copy = use_native_copy && bpp == 32 &&
        output_width == width && output_height == height;
    bool gxm_copied = false;
    bool indexed_copied = false;
    if (gxm_available && gxm_selected && fast_present && bpp == 32 &&
            gameplay && !paused_gxm) {
        VitaGxmTiming timing;
        bool indexed = p8_selected && !p8_failed && indexed_present_owner &&
            p8_same_turn(p8_frame.owner, P8Frame::Stage::present) &&
            source == RECOMP_GUEST_BASE + p8_frame.target && pitch == p8_frame.target_pitch;
        if (indexed) {
            p8_frame.stage = P8Frame::Stage::empty;
            int32_t cursor_x, cursor_y;
            const bool enqueue = gxm_queue_selected &&
                (defer_display_wait || normal_queue_requested) && reported_frame &&
                !vita_menu_keyboard_active() && !vita_menu_cursor(&cursor_x, &cursor_y);
            gxm_copy_rc = vita_gxm_copy(back_buffer, source, pitch, timing, &p8_frame.input, enqueue);
            if (audit_p8_surface && (gxm_copy_rc == 0 || gxm_copy_rc == vita_gxm_queued)) {
                audit_p8_target = p8_frame.target;
                ++p8_audit.presented;
            }
            if (gxm_copy_rc == vita_gxm_queued) {
                ++gxm_window.frames;
                ++gxm_window.p8_frames;
                ++gxm_window.queued;
                gxm_window.staging.add(timing.staging);
                gxm_window.draw.add(timing.draw);
                const uint64_t queued = sceKernelGetSystemTimeWide();
                // This record measures producer cadence. The queued frame is
                // confirmed separately at acquisition before any next write.
                if (vita_perf.enabled)
                    display_perf.record(entry, acquired, queued, queued, queued, 0, 0, true);
                pending = {target, -1, x_offset, y_offset, output_width, output_height,
                    width, height, vita_controls_take_pause_draw(), true, gameplay, entry, true};
                vita_hang::present_attempt(PresentResult::queued);
                return;
            }
            if (gxm_copy_rc == vita_gxm_queue_failed) {
                ++gxm_window.queue_failures;
                lock_scanout(ScanoutStage::queue_submit, gxm_copy_rc, 0, -1, false);
                vita_hang::present_attempt(PresentResult::submit_failed);
                return;
            }
            if (gxm_copy_rc == 0) {
                ++gxm_window.p8_frames;
                indexed_copied = true;
            } else {
                if (gxm_copy_rc == vita_gxm_retry_readback) {
                    ++gxm_window.p8_retries;
                } else {
                    ++gxm_window.p8_failures;
                    p8_failed = true;
                }
                indexed = false;
            }
        } else if (p8_selected) {
            ++gxm_window.p8_ineligible;
        }
        if (!indexed) {
            vita_async_palette_wait();
            gxm_copy_rc = vita_gxm_copy(back_buffer, source, pitch, timing);
        }
        gxm_copied = gxm_copy_rc == 0;
        if (gxm_copied) {
            gxm_window.staging.add(timing.staging);
            gxm_window.draw.add(timing.draw);
            gxm_window.finish.add(timing.finish);
            ++gxm_window.frames;
        } else {
            if (gxm_copy_rc == vita_gxm_retry_readback) {
                ++gxm_window.retries;
            } else {
                ++gxm_window.failures;
                gxm_available = false;
                vita_gxm_shutdown();
            }
            std::fill_n(target, screen_width * screen_height, black);
        }
    }
    if (!gxm_copied)
        vita_async_palette_wait();
    if (fast_copy && !gxm_copied) {
        const int offset = y_offset * screen_width + x_offset;
        bool paused = false;
        if (memory_probe.cached && memory_probe.contiguous && vita_controls_match_frame(paused) &&
                !paused && (++memory_probe.frames % 32 == 1))
            probe_display_rows(source, pitch, target + offset, offset, width, height);
        else
            copy_display_rows(source, pitch, target + offset, width, height);
    } else if (!gxm_copied) {
        for (int y = 0; y < output_height; ++y) {
            const auto *in = source + static_cast<size_t>((y * step_y) >> 16) * pitch;
            auto *out = target + (y + y_offset) * screen_width + x_offset;
            for (int x = 0; x < output_width; ++x) {
                const int source_x = (x * step_x) >> 16;
                out[x] = display_pixel(in + source_x * pixel_bytes, bpp, palette);
            }
        }
    }
    int32_t cursor_x, cursor_y;
    if (vita_menu_cursor(&cursor_x, &cursor_y) && cursor_x >= 0 && cursor_y >= 0 &&
            cursor_x < width && cursor_y < height) {
        draw_menu_cursor(target, x_offset + cursor_x * output_width / width,
            y_offset + cursor_y * output_height / height,
            x_offset, y_offset, x_offset + output_width, y_offset + output_height);
    }
    if (vita_menu_keyboard_active()) {
        vita_draw_menu_keyboard(target, screen_width, screen_width, screen_height);
        // The panel can cover the letterbox. Clear this slot on its next use.
        area = {};
    }
    const SceDisplayFrameBuf frame = {
        sizeof(SceDisplayFrameBuf), target, screen_width, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8,
        screen_width, screen_height
    };
    const uint64_t copied = vita_perf.enabled ? sceKernelGetSystemTimeWide() : 0;
    bool paused = false;
    const bool allow_defer = defer_display_wait && reported_frame &&
        vita_controls_match_frame(paused) && !paused;
    const int submission_vcount = allow_defer ? sceDisplayGetVcount() : -1;
    const int set_result = sceDisplaySetFrameBuf(&frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
    const uint64_t submitted = vita_perf.enabled ? sceKernelGetSystemTimeWide() : 0;
    const bool deferred = set_result == 0 && submission_vcount >= 0;
    const int wait_result = set_result == 0 && !deferred ? sceDisplayWaitVblankStart() : 0;
    vita_hang::present_attempt(set_result == 0 && wait_result == 0
        ? PresentResult::submitted : PresentResult::submit_failed);
    if (vita_perf.enabled)
        display_perf.record(entry, acquired, copied, submitted, sceKernelGetSystemTimeWide(),
            set_result, wait_result, deferred);
    if (set_result == 0) {
        const uint32_t paused_match = vita_controls_take_pause_draw();
        if (deferred || wait_result != 0) {
            pending = {target, submission_vcount, x_offset, y_offset, output_width, output_height,
                width, height, paused_match, false, gameplay, entry, indexed_copied};
            if (wait_result != 0)
                lock_scanout(ScanoutStage::display_vblank, wait_result, 0, -1, false);
        } else {
            vita_controls_frame_presented(x_offset, y_offset, output_width, output_height, width, height,
                paused_match);
            vita_hang::frame_confirmed(gameplay && !paused_match);
            if (vita_round_cadence_enabled)
                vita_trace_round_confirmed(entry, sceKernelGetSystemTimeWide(), gameplay,
                    paused_match != 0, indexed_copied, false);
            back_buffer ^= 1;
            record_first_frame(width, height, bpp);
        }
    }
}

void host_display_present_window(const uint32_t *pixels, int width, int height)
{
    if (width > 0 && width <= 16384)
        host_present(pixels, width, height, 32, nullptr, width * sizeof(uint32_t));
}

void vita_close_video_perf_log()
{
    acquire_scanout_slot();
    vita_gxm_shutdown();
    if (display_perf.log) {
        vita_close_perf_log(VitaPerfLog::video, display_perf.log);
        display_perf.log = nullptr;
        display_perf.log_buffer.reset();
    }
}
