#include "hang_watch.h"

#include <atomic>
#include <cstdio>
#include <psp2/kernel/error.h>
#include <psp2/kernel/threadmgr.h>

namespace vita_hang {
namespace {
constexpr uint32_t report_after_us = 2000000;
constexpr uint32_t sample_interval_us = 500000;
std::atomic<bool> watching{false};
std::atomic<uint32_t> progress{0};
std::atomic<Phase> phase{Phase::guest};
std::atomic<uint32_t> draws_entered{0};
std::atomic<uint32_t> draws_returned{0};
std::atomic<uint32_t> presents_entered{0};
std::atomic<PresentResult> present_result{PresentResult::entered};
struct ScanoutFailure {
    ScanoutStage stage;
    int wait_result;
    int get_result;
    int submitted_vcount;
    int observed_vcount;
    bool descriptor_matches;
};
ScanoutFailure scanout_failure{};
std::atomic<bool> scanout_failed_once{false};
struct ScanoutWrap {
    int submitted_vcount;
    int observed_vcount;
    uint64_t confirmed_at;
};
ScanoutWrap scanout_wrap{};
std::atomic<bool> scanout_wrapped_once{false};
SceUID observer = -1;
SceUID wake = -1;
SceUID main_thread = -1;
thread_local bool owner = false;

int observe(SceSize, void *)
{
    FILE *log = fopen("ux0:data/PluginDevVita/WormsArmageddon/hang-watch.log", "w");
    if (!log)
        return 0;
    setvbuf(log, nullptr, _IONBF, 0);
    fprintf(log, "main=%d sample_interval_us=%u\n", main_thread, sample_interval_us);
    uint32_t previous = 0;
    unsigned reports = 0;
    bool wrap_reported = false;
    for (;;) {
        SceUInt timeout = sample_interval_us;
        if (sceKernelWaitSema(wake, 1, &timeout) != static_cast<int>(SCE_KERNEL_ERROR_WAIT_TIMEOUT))
            break;
        if (!wrap_reported && scanout_wrapped_once.load(std::memory_order_acquire)) {
            fprintf(log, "scanout_wrap_us=%llu submitted_vcount=%d observed_vcount=%d descriptor_matches=1\n",
                (unsigned long long)scanout_wrap.confirmed_at,
                scanout_wrap.submitted_vcount, scanout_wrap.observed_vcount);
            wrap_reported = true;
        }
        const uint32_t last = progress.load(std::memory_order_acquire);
        if (last != previous) {
            previous = last;
            reports = 0;
        }
        const uint64_t now = sceKernelGetSystemTimeWide();
        const uint32_t elapsed = static_cast<uint32_t>(now) - last;
        if (last == 0 || elapsed < report_after_us || reports == 8)
            continue;
        SceKernelThreadInfo info{};
        info.size = sizeof info;
        const int rc = sceKernelGetThreadInfo(main_thread, &info);
        fprintf(log, "t_us=%llu age_us=%u phase=%u rc=%08x status=%08x wait_type=%08x wait_id=%08x run=%llu\n",
            (unsigned long long)now, elapsed, static_cast<unsigned>(phase.load(std::memory_order_relaxed)),
            (unsigned)rc, (unsigned)info.status, (unsigned)info.waitType, (unsigned)info.waitId,
            (unsigned long long)info.runClocks);
        fprintf(log, "activity_us=%llu draw_entered=%u draw_returned=%u present_entered=%u present_result=%u",
            (unsigned long long)now, draws_entered.load(std::memory_order_relaxed),
            draws_returned.load(std::memory_order_relaxed), presents_entered.load(std::memory_order_relaxed),
            static_cast<unsigned>(present_result.load(std::memory_order_relaxed)));
        if (scanout_failed_once.load(std::memory_order_acquire)) {
            const auto &failure = scanout_failure;
            fprintf(log, " scanout_stage=%u scanout_wait=%08x scanout_get=%08x submitted_vcount=%d observed_vcount=%d"
                " descriptor_matches=%d", static_cast<unsigned>(failure.stage), static_cast<unsigned>(failure.wait_result),
                static_cast<unsigned>(failure.get_result), failure.submitted_vcount, failure.observed_vcount,
                failure.descriptor_matches);
        }
        fputc('\n', log);
        ++reports;
    }
    fclose(log);
    return 0;
}
}

void start()
{
    FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-hang-watch", "r");
    if (!option)
        return;
    const bool enabled = fgetc(option) == '1';
    fclose(option);
    if (!enabled)
        return;
    wake = sceKernelCreateSema("wa_hang_wake", 0, 0, 1, nullptr);
    if (wake < 0)
        return;
    main_thread = sceKernelGetThreadId();
    observer = sceKernelCreateThread("wa_hang_watch", observe, 0x10000100, SCE_KERNEL_64KiB, 0, 0, nullptr);
    if (observer < 0 || sceKernelStartThread(observer, 0, nullptr) < 0) {
        if (observer >= 0)
            sceKernelDeleteThread(observer);
        sceKernelDeleteSema(wake);
        observer = wake = -1;
        return;
    }
    owner = true;
    watching.store(true, std::memory_order_release);
}

void stop()
{
    if (!owner)
        return;
    watching.store(false, std::memory_order_release);
    owner = false;
    sceKernelSignalSema(wake, 1);
    sceKernelWaitThreadEnd(observer, nullptr, nullptr);
    sceKernelDeleteThread(observer);
    sceKernelDeleteSema(wake);
    observer = wake = -1;
}

void present(uint64_t done, bool active_match)
{
    if (watching.load(std::memory_order_acquire) && owner)
        progress.store(active_match ? static_cast<uint32_t>(done) : 0, std::memory_order_release);
}

void present_attempt(PresentResult result)
{
    if (!watching.load(std::memory_order_acquire) || !owner)
        return;
    if (result == PresentResult::entered)
        presents_entered.fetch_add(1, std::memory_order_relaxed);
    present_result.store(result, std::memory_order_relaxed);
}

void scanout_failed(ScanoutStage stage, int wait_result, int get_result,
                    int submitted_vcount, int observed_vcount, bool descriptor_matches)
{
    if (!watching.load(std::memory_order_acquire) || !owner ||
            scanout_failed_once.load(std::memory_order_relaxed))
        return;
    scanout_failure = {stage, wait_result, get_result, submitted_vcount, observed_vcount, descriptor_matches};
    scanout_failed_once.store(true, std::memory_order_release);
}

void scanout_wrapped(int submitted_vcount, int observed_vcount)
{
    if (!watching.load(std::memory_order_acquire) || !owner ||
            scanout_wrapped_once.load(std::memory_order_relaxed))
        return;
    const uint64_t now = sceKernelGetSystemTimeWide();
    scanout_wrap = {submitted_vcount, observed_vcount, now};
    scanout_wrapped_once.store(true, std::memory_order_release);
}

Scope::Scope(Phase value) : active_(watching.load(std::memory_order_acquire) && owner)
{
    if (active_) {
        previous_ = phase.exchange(value, std::memory_order_relaxed);
        if (value == Phase::draw)
            draws_entered.fetch_add(1, std::memory_order_relaxed);
    }
}

Scope::~Scope()
{
    if (active_) {
        if (phase.exchange(previous_, std::memory_order_relaxed) == Phase::draw)
            draws_returned.fetch_add(1, std::memory_order_relaxed);
    }
}
}
