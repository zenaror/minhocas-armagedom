#include "replay_probe.h"
#include "controls.h"
#include "platform/os.h"
#include "replay_write_slot.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <strings.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <unistd.h>

namespace {
constexpr char bridge[] = "ux0:data/PluginDevVita/WormsArmageddon";
constexpr size_t replay_limit = 32 * 1024;
VitaReplayProbe mode = VitaReplayProbe::normal;
char root[112], profile[128], registry[144];

class ReplayWriterProbe {
public:
    using Write = ssize_t (*)(int, const void *, size_t);

    ~ReplayWriterProbe()
    {
        if (thread) {
            if (pending)
                complete();
            stopping.store(true, std::memory_order_release);
            sceKernelSignalSema(ready, 1);
            os_thread_join(thread);
        }
        if (ready >= 0)
            sceKernelDeleteSema(ready);
        if (done >= 0)
            sceKernelDeleteSema(done);
    }

    bool start()
    {
        ready = sceKernelCreateSema("wa_replay_ready", 0, 0, 1, nullptr);
        done = sceKernelCreateSema("wa_replay_done", 0, 0, 1, nullptr);
        if (ready >= 0 && done >= 0)
            thread = os_thread_create(run, this, SCE_KERNEL_64KiB);
        return thread != nullptr;
    }

    bool submit(int fd, const void *data, size_t bytes, Write sink)
    {
        if (!thread || pending || failed.load(std::memory_order_acquire) ||
                !slot.prepare(fd, data, bytes))
            return false;
        write_bytes = sink;
        completed.store(false, std::memory_order_relaxed);
        published.store(true, std::memory_order_release);
        pending = sceKernelSignalSema(ready, 1) == 0;
        return pending;
    }

    bool complete()
    {
        if (!pending)
            return false;
        if (sceKernelWaitSema(done, 1, nullptr) < 0)
            return false;
        pending = false;
        return completed.load(std::memory_order_acquire);
    }

    ReplayWriteSlot::Result result() const { return slot.result; }
    uint64_t duration() const { return write_duration; }

private:
    static void *run(void *arg)
    {
        auto &self = *static_cast<ReplayWriterProbe *>(arg);
        while (sceKernelWaitSema(self.ready, 1, nullptr) == 0) {
            if (self.stopping.load(std::memory_order_acquire))
                return nullptr;
            if (!self.published.exchange(false, std::memory_order_acq_rel))
                break;
            const auto start = sceKernelGetSystemTimeWide();
            self.slot.execute(self.write_bytes);
            self.write_duration = sceKernelGetSystemTimeWide() - start;
            self.completed.store(true, std::memory_order_release);
            if (sceKernelSignalSema(self.done, 1) < 0)
                break;
        }
        self.failed.store(true, std::memory_order_release);
        sceKernelSignalSema(self.done, 1);
        return nullptr;
    }

    ReplayWriteSlot slot;
    OsThread *thread = nullptr;
    SceUID ready = -1, done = -1;
    Write write_bytes = nullptr;
    uint64_t write_duration = 0;
    std::atomic<bool> published{false}, completed{false}, stopping{false}, failed{false};
    bool pending = false;
};

ReplayWriterProbe queued_writer;
const char *queue_profile;
std::mutex replay_io_mutex;
thread_local bool flush_scope;
bool async_selected, continuous_queue, alternate_report_drain, drain_on_report = true, outstanding, ambiguous;
enum class QueueCase { normal, partial_error, interrupt };
QueueCase queue_case;
unsigned case_writes;
bool case_started, case_receipt_failed, case_guest_result;
off_t case_offset;
size_t case_requested;

ssize_t queue_case_write(int fd, const void *data, size_t bytes)
{
    if (queue_case == QueueCase::partial_error && bytes == case_requested)
        return write(fd, data, 3);
    if (queue_case == QueueCase::interrupt) {
        // The diagnostic boundary is a submitted slot whose sink has not
        // touched the replay FD. If exit fails, release the barrier with error.
        sceKernelDelayThread(5000000);
        errno = ECANCELED;
    } else {
        errno = ENOSPC;
    }
    return -1;
}

FILE *open_case_receipt(const char *access)
{
    char path[144];
    snprintf(path, sizeof path, "%s/queue-case.log", profile);
    return fopen(path, access);
}
int replay_fd = -1, replay_error;
int final_error;
unsigned accepted, completed, failed, opened, closed;
uint64_t accepted_bytes, written_bytes, worker_us, barrier_us, barrier_max_us;

ssize_t probe_partial_write(int fd, const void *data, size_t bytes)
{
    if (bytes > 3)
        return write(fd, data, 3);
    errno = ENOSPC;
    return -1;
}

bool copy_probe_registry()
{
    char input_path[128];
    snprintf(input_path, sizeof input_path, "%s/replay-probe-registry.json", bridge);
    FILE *in = fopen(input_path, "rb");
    if (!in)
        return false;
    std::array<char, 16384> text;
    const size_t len = fread(text.data(), 1, text.size(), in);
    const bool valid = len && len < text.size() && feof(in) && !ferror(in);
    fclose(in);
    if (!valid)
        return false;
    FILE *out = fopen(registry, "wb");
    if (!out)
        return false;
    const bool copied = fwrite(text.data(), 1, len, out) == len;
    return fclose(out) == 0 && copied;
}

struct ReplayPath {
    char name[256]{};
    unsigned count = 0;
};

int find_replay(const char *name, void *context)
{
    auto &result = *static_cast<ReplayPath *>(context);
    const size_t size = strlen(name);
    constexpr char suffix[] = ".WAgame";
    constexpr size_t suffix_len = sizeof suffix - 1;
    if (size > suffix_len && size < sizeof result.name &&
            !strcmp(name + size - suffix_len, suffix)) {
        ++result.count;
        memcpy(result.name, name, size + 1);
    }
    return result.count > 1;
}

bool export_prefix(char arm)
{
    char directory[160];
    snprintf(directory, sizeof directory, "%s/%c/User/Games", root, arm);
    ReplayPath found;
    if (os_listdir(directory, find_replay, &found) != 0 || found.count != 1)
        return false;

    char path[sizeof directory + sizeof found.name + 1];
    snprintf(path, sizeof path, "%s/%s", directory, found.name);
    OsStat info{};
    if (os_stat(path, &info) != 0 || info.is_dir || info.size <= 0 ||
            static_cast<uint64_t>(info.size) > replay_limit)
        return false;
    FILE *in = fopen(path, "rb");
    if (!in)
        return false;

    char encoded[144];
    snprintf(encoded, sizeof encoded, "%s/%c/prefix.log", root, arm);
    FILE *out = fopen(encoded, "w");
    if (!out) {
        fclose(in);
        return false;
    }
    bool ok = fprintf(out, "bytes=%llu\n", static_cast<unsigned long long>(info.size)) > 0;
    std::array<unsigned char, 256> input;
    constexpr char digits[] = "0123456789abcdef";
    std::array<char, 2 * input.size()> output;
    size_t total = 0;
    while (ok) {
        const size_t read = fread(input.data(), 1, input.size(), in);
        if (!read)
            break;
        total += read;
        for (size_t i = 0; i < read; ++i) {
            output[2 * i] = digits[input[i] >> 4];
            output[2 * i + 1] = digits[input[i] & 15];
        }
        ok = total <= replay_limit && fwrite(output.data(), 2, read, out) == read;
    }
    ok = ok && !ferror(in) && total == static_cast<uint64_t>(info.size) &&
        fputs("\ncomplete\n", out) >= 0;
    fclose(in);
    return fclose(out) == 0 && ok;
}
} // namespace

int vita_run_replay_worker_probe()
{
    FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-replay-worker-smoke", "r");
    if (!option)
        return -1;
    const bool enabled = fgetc(option) == '1';
    fclose(option);
    if (!enabled)
        return -1;

    FILE *log = fopen("ux0:data/PluginDevVita/WormsArmageddon/0096-replay-worker.log", "w");
    if (!log)
        return 1;
    char path[] = "ux0:data/PluginDevVita/WormsArmageddon/worker-XXXXXX";
    const int fd = os_mkstemp(path);
    if (fd < 0) {
        fprintf(log, "temp_open errno=%d\n", errno);
        fclose(log);
        return 2;
    }
    const int alias = dup(fd);
    bool normal = false, prefix_error = false;
    {
        ReplayWriterProbe worker;
        char payload[] = "BBB";
        if (alias >= 0 && worker.start() && write(fd, "A", 1) == 1 &&
                worker.submit(alias, payload, 3, write)) {
            memset(payload, 'Z', 3);
            const bool bounded = !worker.submit(fd, payload, 3, write);
            normal = worker.complete() && worker.result().written == 3 &&
                worker.result().error == 0 && bounded && lseek(fd, 0, SEEK_CUR) == 4 &&
                write(fd, "C", 1) == 1;
        }
        if (normal && worker.submit(fd, "partial", 7, probe_partial_write)) {
            prefix_error = worker.complete() && worker.result().written == 6 &&
                worker.result().error == ENOSPC && lseek(alias, 0, SEEK_CUR) == 11;
        }
    }
    const bool alias_closed = alias < 0 || close(alias) == 0;
    const bool closed = close(fd) == 0;
    char bytes[12]{};
    FILE *reopened = fopen(path, "rb");
    bool valid = false;
    if (reopened) {
        valid = fread(bytes, 1, sizeof bytes, reopened) == 11 && !ferror(reopened) &&
            memcmp(bytes, "ABBBCpartia", 11) == 0;
        valid = fclose(reopened) == 0 && valid;
    }
    const bool cleaned = unlink(path) == 0;
    fprintf(log, "normal=%d prefix_error=%d reopened=%d closed=%d cleaned=%d\n",
            normal, prefix_error, valid, closed && alias_closed, cleaned);
    const bool reported = fclose(log) == 0;
    return normal && prefix_error && valid && closed && alias_closed && cleaned && reported ? 0 : 3;
}

VitaReplayProbe vita_prepare_replay_probe()
{
    FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-replay-crash-probe", "r");
    if (!option)
        return mode;
    const int command = fgetc(option);
    char id[9]{};
    const int fields = fscanf(option, " %8[0-9a-f]", id);
    char scenario = 0;
    const bool specified_case = fscanf(option, " %c", &scenario) == 1;
    fclose(option);
    if (command == '0')
        return mode;
    const bool valid_case = scenario == 'f' || scenario == 'i' ||
        scenario == 'c' || scenario == 'd' || scenario == 'r';
    if (fields != 1 || strlen(id) != 8 ||
            (command != 'a' && command != 'b' && command != 'q' && command != 'x' && command != 'y') ||
            (specified_case && (command != 'q' || !valid_case)))
        return mode = VitaReplayProbe::failed;

    snprintf(root, sizeof root, "%s/replay-crash-%s", bridge, id);
    if (command == 'x')
        return mode = VitaReplayProbe::collect;
    if (command == 'y')
        return mode = VitaReplayProbe::collect_queued;
    if (os_mkdir(root) != 0) {
        OsStat existing{};
        if (os_stat(root, &existing) != 0 || !existing.is_dir)
            return mode = VitaReplayProbe::failed;
    }
    snprintf(profile, sizeof profile, "%s/%c", root, command);
    snprintf(registry, sizeof registry, "%s/registry.json", profile);
    // Require a new case directory so the probe never overwrites a prior run.
    if (os_mkdir(profile) != 0 || !copy_probe_registry())
        return mode = VitaReplayProbe::failed;
    if (command == 'q') {
        alternate_report_drain = scenario == 'r';
        continuous_queue = async_selected = scenario == 'c' || scenario == 'd' || alternate_report_drain;
        drain_on_report = scenario != 'c';
        if (scenario == 'f')
            queue_case = QueueCase::partial_error;
        else if (scenario == 'i')
            queue_case = QueueCase::interrupt;
        if (!queued_writer.start())
            return mode = VitaReplayProbe::failed;
        queue_profile = profile;
        return mode = VitaReplayProbe::queued;
    }
    return mode = command == 'a' ? VitaReplayProbe::baseline : VitaReplayProbe::batched;
}

VitaReplayProbe vita_replay_probe_mode() { return mode; }
const char *vita_replay_probe_profile() { return profile[0] ? profile : nullptr; }
const char *vita_replay_probe_registry() { return registry[0] ? registry : nullptr; }

bool vita_replay_enable_normal_queue(const char *writable_profile)
{
    if (mode != VitaReplayProbe::normal || !writable_profile || !*writable_profile)
        return false;
    if (!queued_writer.start())
        return false;
    queue_profile = writable_profile;
    continuous_queue = async_selected = true;
    drain_on_report = false;
    return true;
}

bool vita_replay_queue_active() { return queue_profile != nullptr; }

VitaReplayIoGuard::VitaReplayIoGuard() : locked(vita_replay_queue_active())
{
    if (locked) {
        replay_io_mutex.lock();
        vita_replay_drain();
    }
}

VitaReplayIoGuard::~VitaReplayIoGuard()
{
    if (locked)
        replay_io_mutex.unlock();
}

void vita_replay_set_flush_scope(bool eligible) { flush_scope = eligible; }

void vita_replay_register_fd(const char *path, int fd)
{
    if (!queue_profile || fd < 0)
        return;
    const size_t prefix = strlen(queue_profile);
    constexpr auto folder = "/User/Games/";
    const size_t name_start = prefix + strlen(folder);
    const size_t length = strlen(path);
    if (length <= name_start + 7 || strncasecmp(path, queue_profile, prefix) ||
            strncasecmp(path + prefix, folder, strlen(folder)) ||
            strcasecmp(path + length - 7, ".WAgame") ||
            strchr(path + name_start, '/') || strchr(path + name_start, '\\'))
        return;
    if (replay_fd >= 0) {
        ambiguous = true;
        return;
    }
    replay_fd = fd;
    replay_error = 0;
    ++opened;
}

void vita_replay_prevent_alias(int fd)
{
    if (fd >= 0 && fd == replay_fd)
        ambiguous = true;
}

void vita_replay_unregister_fd(int fd, int close_error)
{
    if (fd >= 0 && fd == replay_fd) {
        replay_fd = -1;
        if (close_error)
            final_error = close_error;
        else
            ++closed;
    }
}

bool vita_replay_try_queue(int fd, const void *data, size_t bytes)
{
    if (!queue_profile || !async_selected || !flush_scope ||
            fd != replay_fd || ambiguous || outstanding || final_error)
        return false;
    const bool exercise_case = queue_case != QueueCase::normal && !case_started &&
        case_writes >= 32 && bytes > 3 && bytes <= ReplayWriteSlot::capacity;
    if (exercise_case) {
        case_offset = lseek(fd, 0, SEEK_CUR);
        if (case_offset < 0)
            return false;
        case_requested = bytes;
    }
    if (!queued_writer.submit(fd, data, bytes, exercise_case ? queue_case_write : write))
        return false;
    case_started |= exercise_case;
    outstanding = true;
    ++accepted;
    accepted_bytes += bytes;
    return true;
}

void vita_replay_drain()
{
    if (!outstanding)
        return;
    const auto start = sceKernelGetSystemTimeWide();
    const bool confirmed = queued_writer.complete();
    const auto elapsed = sceKernelGetSystemTimeWide() - start;
    barrier_us += elapsed;
    if (elapsed > barrier_max_us)
        barrier_max_us = elapsed;
    // Losing the semaphore contract leaves FD ownership unproven. End this
    // process instead of allowing close or reuse with live I/O.
    if (!confirmed) {
        sceKernelExitProcess(35);
        std::abort();
    }
    outstanding = false;
    const auto result = queued_writer.result();
    ++completed;
    written_bytes += result.written;
    worker_us += queued_writer.duration();
    if (queue_case != QueueCase::normal) {
        if (!case_started)
            ++case_writes;
        else if (result.error) {
            if (FILE *receipt = open_case_receipt("a")) {
                const auto position = lseek(replay_fd, 0, SEEK_CUR);
                const int status = fprintf(receipt,
                    "completed prior=%u off=%lld requested=%u written=%u errno=%d position=%lld\n",
                    case_writes, static_cast<long long>(case_offset), static_cast<unsigned>(case_requested),
                    static_cast<unsigned>(result.written),
                    result.error, static_cast<long long>(position));
                case_receipt_failed |= fclose(receipt) != 0 || status <= 0;
            } else {
                case_receipt_failed = true;
            }
        }
    }
    if (result.error) {
        ++failed;
        replay_error = final_error = result.error;
    }
}

int vita_replay_fd_error(int fd)
{
    return fd >= 0 && fd == replay_fd ? replay_error : 0;
}

void vita_replay_report_queue(FILE *log)
{
    if (!queue_profile)
        return;
    // Counters and the pending bit are owned by the main-side queue protocol.
    // Reporting never needs to read the worker's slot before a real barrier.
    std::lock_guard<std::mutex> lock(replay_io_mutex);
    const bool inflight = outstanding;
    const uint64_t before = barrier_us;
    if (drain_on_report)
        vita_replay_drain();
    const uint64_t report_wait = barrier_us - before;
    fprintf(log, " replay_async=%d replay_pending=%u replay_done=%u replay_errors=%u"
        " replay_report_drain=%d replay_inflight_in=%d replay_inflight_out=%d replay_report_wait_us=%llu"
        " replay_bytes=%llu replay_written=%llu replay_worker_us=%llu"
        " replay_barrier_us=%llu replay_barrier_max_us=%llu replay_fd_open=%u replay_fd_close=%u",
        async_selected, accepted, completed, failed,
        drain_on_report, inflight, outstanding, (unsigned long long)report_wait,
        (unsigned long long)accepted_bytes, (unsigned long long)written_bytes,
        (unsigned long long)worker_us, (unsigned long long)barrier_us,
        (unsigned long long)barrier_max_us, opened, closed);
    accepted = completed = failed = 0;
    accepted_bytes = written_bytes = worker_us = barrier_us = barrier_max_us = 0;
    if (alternate_report_drain)
        drain_on_report = !drain_on_report;
    if (!continuous_queue)
        async_selected = !async_selected;
}

bool vita_replay_finish_queued()
{
    if (!queue_profile)
        return true;
    {
        VitaReplayIoGuard guard;
        if (closed != opened || final_error)
            return false;
        if (mode == VitaReplayProbe::normal)
            return true;
        if (opened == 0 || ambiguous)
            return false;
    }
    return export_prefix('q');
}

bool vita_export_queued_replay() { return export_prefix('q'); }

bool vita_export_interrupted_replays()
{
    const bool baseline = export_prefix('a');
    const bool batch = export_prefix('b');
    return baseline && batch;
}

void vita_replay_queue_case_flush(unsigned status)
{
    if (!case_started || case_receipt_failed)
        return;
    std::lock_guard<std::mutex> lock(replay_io_mutex);
    if (queue_case == QueueCase::interrupt && outstanding && status == 0) {
        FILE *receipt = open_case_receipt("w");
        if (!receipt)
            return;
        const int recorded = fprintf(receipt,
            "accepted prior=%u off=%lld requested=%u flush=%u pending=1\n",
            case_writes, static_cast<long long>(case_offset), static_cast<unsigned>(case_requested), status);
        if (fclose(receipt) != 0 || recorded <= 0)
            return;
        const int rc = sceKernelExitProcess(36);
        if (receipt = open_case_receipt("a"); receipt != nullptr) {
            fprintf(receipt, "kernel_exit_returned=%d\n", rc);
            fclose(receipt);
        }
    }
    if (queue_case == QueueCase::partial_error && final_error && !case_guest_result && status != 0) {
        case_guest_result = true;
        if (FILE *receipt = open_case_receipt("a")) {
            const int written = fprintf(receipt, "guest_flush=%08x errno=%d\n", status, final_error);
            case_receipt_failed |= fclose(receipt) != 0 || written <= 0;
        }
    }
}

void vita_replay_probe_checkpoint(bool deferred, unsigned pending, unsigned flush_status,
                                  unsigned long long since_flush_us)
{
    if (mode != VitaReplayProbe::baseline && mode != VitaReplayProbe::batched)
        return;
    static unsigned calls;
    static bool stop_requested;
    bool paused = false;
    if (stop_requested || !vita_controls_match_frame(paused) || paused)
        return;
    ++calls;
    const bool batch = mode == VitaReplayProbe::batched;
    if (calls < 420 || (batch && !deferred && calls < 520))
        return;

    // The guest never closes or flushes its CRT stream at this boundary.
    // Commit the separate receipt before asking the kernel to stop this process.
    char path[144];
    snprintf(path, sizeof path, "%s/stop.log", profile);
    FILE *receipt = fopen(path, "w");
    if (!receipt)
        return;
    const bool recorded = fprintf(receipt,
        "eligible_flush=%u batch=%d deferred=%d pending=%u flush_status=%u age_us=%llu\n",
        calls, batch, deferred, pending, flush_status, since_flush_us) > 0;
    if (fclose(receipt) || !recorded)
        return;
    stop_requested = true;
    const int result = sceKernelExitProcess(31);
    if (FILE *failure = fopen(path, "a")) {
        fprintf(failure, "kernel_exit_returned=%d\n", result);
        fclose(failure);
    }
}
