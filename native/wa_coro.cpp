// wa_coro.cpp - Clean-room stackful coroutine host bridge for Worms Armageddon.
// WA implements cooperative coroutines (AI/turn tasks) using setjmp/longjmp
// with stack-alloca offsets (0x00564760 resume, 0x00564730 yield). Because
// host C longjmp cannot resume a yielded stack frame after returning to the
// caller, we run each coroutine on its own host thread with a guest heap stack,
// strictly ping-ponging execution so caller and coroutine never run concurrently.
//
// Game-owned: built into the kit runtime via mods/CMakeLists.txt; installs into
// the generated hook table from a static initializer. Moved from the former kit
// fork (runtime/wa_coro.cpp) without behaviour changes.

#include "x86.h"
#include "memory.h"
#include "imports.h"
#ifdef __vita__
#include "platform/os.h"
#include <psp2/kernel/threadmgr.h>
#endif

#if __has_include("game_config.h")
#include "game_config.h"
#endif

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace {

constexpr uint32_t kCoroResumeAddr = 0x00564760u;
constexpr uint32_t kCoroYieldAddr  = 0x00564730u;

struct WaCoro {
    enum Turn { CALLER, WORKER };
    std::atomic<bool> finished{false};
#ifdef __vita__
    SceUID caller_ready = sceKernelCreateSema("wa_coro_caller", 0, 0, 1, nullptr);
    SceUID worker_ready = sceKernelCreateSema("wa_coro_worker", 0, 0, 1, nullptr);

    ~WaCoro() {
        if (caller_ready >= 0)
            sceKernelDeleteSema(caller_ready);
        if (worker_ready >= 0)
            sceKernelDeleteSema(worker_ready);
    }

    bool can_exchange_turns() const { return caller_ready >= 0 && worker_ready >= 0; }

    void wait_for_turn(Turn next) {
        const int rc = sceKernelWaitSema(next == CALLER ? caller_ready : worker_ready, 1, nullptr);
        if (rc < 0) {
            LOGW("wa_coro: failed to wait for turn %d, error %08x", next, (unsigned)rc);
            std::abort();
        }
    }

    void pass_turn(Turn next) {
        const int rc = sceKernelSignalSema(next == CALLER ? caller_ready : worker_ready, 1);
        if (rc < 0) {
            LOGW("wa_coro: failed to pass turn %d, error %08x", next, (unsigned)rc);
            std::abort();
        }
    }
#else
    std::mutex mu;
    std::condition_variable cv;
    Turn turn = CALLER;

    void wait_for_turn(Turn next) {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [&] { return turn == next; });
    }

    void pass_turn(Turn next) {
        {
            std::lock_guard<std::mutex> lock(mu);
            turn = next;
        }
        cv.notify_one();
    }
#endif
    uint32_t coro_addr = 0;
    uint32_t alloc_addr = 0;
    X86 worker_cpu{};
#ifdef __vita__
    OsThread *th = nullptr;
#else
    std::thread th;
#endif
};

std::mutex g_coros_mu;
std::unordered_map<uint32_t, std::shared_ptr<WaCoro>> g_coros;

std::shared_ptr<WaCoro> find_coro(uint32_t addr) {
    std::lock_guard<std::mutex> lk(g_coros_mu);
    auto it = g_coros.find(addr);
    return it != g_coros.end() ? it->second : nullptr;
}

void coro_worker_main(std::shared_ptr<WaCoro> co, uint32_t run_fn) {
    co->wait_for_turn(WaCoro::WORKER);

    LOGV("wa_coro: start coro=%08x fn=%08x", co->coro_addr, run_fn);
    recomp_call(&co->worker_cpu, run_fn);
    LOGV("wa_coro: exit coro=%08x fn=%08x", co->coro_addr, run_fn);

    wr32(co->coro_addr + 0xb8u, 0u);
    wr32(co->coro_addr + 0x34u, 2u);
    co->finished = true;
    co->pass_turn(WaCoro::CALLER);
}

#ifdef __vita__
struct VitaWorker {
    std::shared_ptr<WaCoro> coro;
    uint32_t run_fn;
};

void *vita_coro_worker(void *arg) {
    std::unique_ptr<VitaWorker> worker(static_cast<VitaWorker *>(arg));
    coro_worker_main(worker->coro, worker->run_fn);
    return nullptr;
}
#endif

void hook_coro_resume(X86 *c, uint32_t /*index*/) {
    uint32_t ret_eip = rd32(c->r[R_ESP]);
    uint32_t coro = rd32(c->r[R_ESP] + 4u);
    c->r[R_ESP] += 8u; // RET 0x4
    c->eip = ret_eip;

    uint32_t state = rd32(coro + 0x34u);
    if (state == 2u) {
        c->r[R_EAX] = 0u;
        recomp_return(c);
        return;
    }
    if (state != 0u && state != 1u) {
        wr32(coro + 0x34u, 2u);
        c->r[R_EAX] = 1u;
        recomp_return(c);
        return;
    }

    std::shared_ptr<WaCoro> co;
    if (state == 0u) {
        std::shared_ptr<WaCoro> old;
        {
            std::lock_guard<std::mutex> lk(g_coros_mu);
            auto it = g_coros.find(coro);
            if (it != g_coros.end()) {
                old = it->second;
                g_coros.erase(it);
            }
        }
#ifdef __vita__
        if (old && old->th) {
            if (old->finished)
                os_thread_join(old->th);
            else
                os_thread_detach(old->th);
        }
#else
        if (old && old->th.joinable()) {
            if (old->finished)
                old->th.join();
            else
                old->th.detach();
        }
#endif

        uint32_t req_bytes = rd32(coro + 0xc4u);
        uint32_t stack_bytes = std::max(req_bytes, 0x20000u);
        uint32_t teb_bytes = 0x100u;
        uint32_t alloc = heap_alloc(stack_bytes + teb_bytes);
        if (!alloc) {
            LOGW("wa_coro: heap_alloc failed for coro %08x", coro);
            wr32(coro + 0x34u, 2u);
            c->r[R_EAX] = 1u;
            recomp_return(c);
            return;
        }

        uint32_t stack_lo = alloc;
        uint32_t stack_hi = (alloc + stack_bytes) & ~15u;
        uint32_t teb = alloc + stack_bytes;
        if (c->fs_base && gm_valid(c->fs_base, teb_bytes))
            memcpy(gm_ptr(teb), gm_ptr(c->fs_base), teb_bytes);
        else
            memset(gm_ptr(teb), 0, teb_bytes);
        wr32(teb + 0x00u, 0xffffffffu);
        wr32(teb + 0x04u, stack_hi);
        wr32(teb + 0x08u, stack_lo);
        wr32(teb + 0x18u, teb);

        co = std::make_shared<WaCoro>();
        co->coro_addr = coro;
        co->alloc_addr = alloc;
        co->worker_cpu = *c;
        co->worker_cpu.fs_base = teb;
        co->worker_cpu.r[R_ESP] = stack_hi - 4u;
        wr32(co->worker_cpu.r[R_ESP], 0u);
        co->worker_cpu.r[R_EBP] = 0u;
        co->worker_cpu.r[R_ECX] = coro;

        wr32(coro + 0x34u, 1u);
        wr32(coro + 0xb8u, 1u);

        uint32_t vtbl = rd32(coro);
        uint32_t run_fn = rd32(vtbl + 0x1cu);

        {
            std::lock_guard<std::mutex> lk(g_coros_mu);
            g_coros[coro] = co;
        }
#ifdef __vita__
        // The guest stack is emulated. Nested translated calls also need
        // enough space on the native worker's stack.
        if (co->can_exchange_turns()) {
            auto *worker = new VitaWorker{co, run_fn};
            co->th = os_thread_create(vita_coro_worker, worker, 256 * 1024);
            if (!co->th)
                delete worker;
        }
        if (!co->th) {
            LOGW("wa_coro: failed to start Vita worker for %08x", coro);
            heap_free(co->alloc_addr);
            {
                std::lock_guard<std::mutex> lk(g_coros_mu);
                g_coros.erase(coro);
            }
            wr32(coro + 0xb8u, 0u);
            wr32(coro + 0x34u, 2u);
            c->r[R_EAX] = 1u;
            recomp_return(c);
            return;
        }
#else
        co->th = std::thread(coro_worker_main, co, run_fn);
#endif
    } else {
        co = find_coro(coro);
        if (!co) {
            LOGW("wa_coro: resume on unknown coro %08x (state=1)", coro);
            wr32(coro + 0x34u, 2u);
            c->r[R_EAX] = 1u;
            recomp_return(c);
            return;
        }
        wr32(coro + 0xb8u, 1u);
    }

    co->pass_turn(WaCoro::WORKER);
    co->wait_for_turn(WaCoro::CALLER);

    wr32(coro + 0xb8u, 0u);
    if (co->finished) {
#ifdef __vita__
        if (co->th)
            os_thread_join(co->th);
#else
        if (co->th.joinable())
            co->th.join();
#endif
        if (co->alloc_addr)
            heap_free(co->alloc_addr);
        std::lock_guard<std::mutex> lk(g_coros_mu);
        auto it = g_coros.find(coro);
        if (it != g_coros.end() && it->second == co)
            g_coros.erase(it);
    }

    c->r[R_EAX] = 1u;
    recomp_return(c);
}

void hook_coro_yield(X86 *c, uint32_t /*index*/) {
    uint32_t ret_eip = rd32(c->r[R_ESP]);
    uint32_t coro = rd32(c->r[R_ESP] + 4u);
    c->r[R_ESP] += 8u; // RET 0x4
    c->eip = ret_eip;

    auto co = find_coro(coro);
    if (!co) {
        LOGW("wa_coro: yield on unknown coro %08x", coro);
        recomp_return(c);
        return;
    }

    co->pass_turn(WaCoro::CALLER);
    co->wait_for_turn(WaCoro::WORKER);
    recomp_return(c);
}

struct WaCoroInstaller {
    WaCoroInstaller() {
#ifdef RECOMP_GAME_ID
        if (strcmp(RECOMP_GAME_ID, "wa") != 0)
            return;
#endif
        int32_t r_idx = recomp_index_of(kCoroResumeAddr);
        int32_t y_idx = recomp_index_of(kCoroYieldAddr);
        if (r_idx >= 0 && y_idx >= 0) {
            recomp_hook_ptrs[r_idx] = hook_coro_resume;
            __atomic_store_n(&recomp_hooked[r_idx], 1u, __ATOMIC_RELEASE);
            recomp_hook_ptrs[y_idx] = hook_coro_yield;
            __atomic_store_n(&recomp_hooked[y_idx], 1u, __ATOMIC_RELEASE);
        }
    }
} g_wa_coro_installer;

} // namespace
