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
    for (;;) {
        SceUInt timeout = sample_interval_us;
        if (sceKernelWaitSema(wake, 1, &timeout) != static_cast<int>(SCE_KERNEL_ERROR_WAIT_TIMEOUT))
            break;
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

Scope::Scope(Phase value) : active_(watching.load(std::memory_order_acquire) && owner)
{
    if (active_)
        previous_ = phase.exchange(value, std::memory_order_relaxed);
}

Scope::~Scope()
{
    if (active_)
        phase.store(previous_, std::memory_order_relaxed);
}
}
