#include "perf_log_export.h"
#include "platform/os.h"

#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <new>
#include <psp2/kernel/threadmgr.h>

namespace {
constexpr char source_dir[] = "ux0:data/WormsArmageddon";
constexpr char bridge_dir[] = "ux0:data/PluginDevVita";
constexpr char export_dir[] = "ux0:data/PluginDevVita/WormsArmageddon";
constexpr long read_limit = 1024 * 1024;
constexpr std::array names{"perf-video.log", "perf-audio.log", "perf-update-clock-controls.log"};
static_assert(names.size() == static_cast<unsigned>(VitaPerfLog::count));

enum class LogState { unavailable, open, complete, failed };
// Each stream has one writer. Export reads these states after all writers stop.
std::array<LogState, names.size()> log_states{};

template<unsigned block_size>
class AsyncPerfLog {
public:
    FILE *open(FILE *file, const char *semaphore_name)
    {
        blocks = new (std::nothrow) Block[block_count];
        if (!blocks)
            return nullptr;
        produced.store(0, std::memory_order_relaxed);
        consumed.store(0, std::memory_order_relaxed);
        stopping.store(false, std::memory_order_relaxed);
        failed.store(false, std::memory_order_relaxed);
        ready = sceKernelCreateSema(semaphore_name, 0, 0, block_count + 1, nullptr);
        if (ready >= 0) {
            sink = file;
            thread = os_thread_create(run, this, SCE_KERNEL_64KiB);
            if (thread) {
                stream = funopen(this, nullptr, enqueue, nullptr, nullptr);
                if (stream && setvbuf(stream, format_buffer.data(), _IOFBF, format_buffer.size()) == 0)
                    return stream;
                if (stream)
                    fclose(stream);
            }
        }
        stop();
        return nullptr;
    }

    bool owns(FILE *file) const { return file == stream; }

    bool close()
    {
        // Closing the cookie publishes its final buffered bytes. Join before
        // closing the destination or exposing it to the exporter.
        const bool formatted = ferror(stream) == 0;
        const bool published = fclose(stream) == 0;
        FILE *file = sink;
        stop();
        const bool clean = ferror(file) == 0;
        const bool closed = fclose(file) == 0;
        return formatted && published && clean && closed && !failed.load();
    }

private:
    static constexpr unsigned block_count = 16;
    struct Block {
        std::array<char, block_size> bytes;
        size_t length;
    };

    static int enqueue(void *context, const char *bytes, int length)
    {
        auto &log = *static_cast<AsyncPerfLog *>(context);
        if (!length)
            return 0;
        const auto next = log.produced.load(std::memory_order_relaxed);
        // Saturation or sink error invalidates the capture without making
        // the presentation or audio thread wait for storage.
        if (length < 0 || length > int(block_size) || log.failed.load(std::memory_order_acquire) ||
                next - log.consumed.load(std::memory_order_acquire) == block_count) {
            log.failed.store(true, std::memory_order_release);
            errno = EIO;
            return -1;
        }

        auto &block = log.blocks[next % block_count];
        std::memcpy(block.bytes.data(), bytes, size_t(length));
        block.length = size_t(length);
        log.produced.store(next + 1, std::memory_order_release);
        if (sceKernelSignalSema(log.ready, 1) != 0) {
            log.failed.store(true, std::memory_order_release);
            errno = EIO;
            return -1;
        }
        return length;
    }

    static void *run(void *context)
    {
        auto &log = *static_cast<AsyncPerfLog *>(context);
        unsigned index = 0;
        while (sceKernelWaitSema(log.ready, 1, nullptr) == 0) {
            const bool closing = log.stopping.load(std::memory_order_acquire);
            if (index != log.produced.load(std::memory_order_acquire)) {
                const auto &block = log.blocks[index % block_count];
                if (fwrite(block.bytes.data(), 1, block.length, log.sink) != block.length)
                    break;
                log.consumed.store(++index, std::memory_order_release);
            } else if (closing) {
                return nullptr;
            }
        }
        log.failed.store(true, std::memory_order_release);
        return nullptr;
    }

    void stop()
    {
        if (thread) {
            stopping.store(true, std::memory_order_release);
            sceKernelSignalSema(ready, 1);
            os_thread_join(thread);
        }
        if (ready >= 0)
            sceKernelDeleteSema(ready);
        delete[] blocks;
        blocks = nullptr;
        stream = sink = nullptr;
        thread = nullptr;
        ready = -1;
    }

    FILE *stream = nullptr, *sink = nullptr;
    Block *blocks = nullptr;
    OsThread *thread = nullptr;
    SceUID ready = -1;
    std::atomic<unsigned> produced{0}, consumed{0};
    std::atomic<bool> stopping{false}, failed{false};
    std::array<char, block_size> format_buffer;
};
AsyncPerfLog<32 * 1024> async_video_log;
AsyncPerfLog<1024> async_audio_log;

bool ensure_directory(const char *path)
{
    os_mkdir(path);
    OsStat info = {};
    return os_stat(path, &info) == 0 && info.is_dir;
}

bool copy_log(const char *name, FILE *receipt)
{
    char source[128], destination[128];
    snprintf(source, sizeof source, "%s/%s", source_dir, name);
    snprintf(destination, sizeof destination, "%s/%s", export_dir, name);
    FILE *input = fopen(source, "rb");
    if (!input)
        return false;

    const long size = fseek(input, 0, SEEK_END) == 0 ? ftell(input) : -1;
    long start = size > read_limit ? size - read_limit : 0;
    bool ok = size >= 0 && fseek(input, start ? start - 1 : 0, SEEK_SET) == 0;
    if (ok && start) {
        // Keep the first record intact when the limit cuts through a line.
        int ch;
        while ((ch = fgetc(input)) != EOF && ch != '\n') {}
        start = ftell(input);
        ok = start >= 0 && !ferror(input);
    }

    FILE *output = ok ? fopen(destination, "wb") : nullptr;
    ok = output != nullptr;
    if (output) {
        std::array<char, 4096> buffer;
        long remaining = size - start;
        while (ok && remaining > 0) {
            const size_t want = remaining < long(buffer.size()) ? size_t(remaining) : buffer.size();
            ok = fread(buffer.data(), 1, want, input) == want &&
                 fwrite(buffer.data(), 1, want, output) == want;
            remaining -= want;
        }
        ok = fclose(output) == 0 && ok;
    }
    fclose(input);
    if (ok)
        fprintf(receipt, "%s source_bytes=%ld exported_bytes=%ld omitted_bytes=%ld\n",
            name, size, size - start, start);
    return ok;
}
} // namespace

FILE *vita_open_perf_log(VitaPerfLog log, bool allow_async)
{
    const auto slot = static_cast<unsigned>(log);
    char path[128];
    snprintf(path, sizeof path, "%s/%s", source_dir, names[slot]);
    FILE *file = fopen(path, "w");
    log_states[slot] = file ? LogState::open : LogState::failed;
    if (file && allow_async) {
        FILE *stream = nullptr;
        if (log == VitaPerfLog::video)
            stream = async_video_log.open(file, "wa_video_log");
        else if (log == VitaPerfLog::audio)
            stream = async_audio_log.open(file, "wa_audio_log");
        if (stream)
            return stream;
    }
    return file;
}

bool vita_perf_log_is_async(VitaPerfLog log, FILE *file)
{
    return file && ((log == VitaPerfLog::video && async_video_log.owns(file)) ||
                    (log == VitaPerfLog::audio && async_audio_log.owns(file)));
}

void vita_close_perf_log(VitaPerfLog log, FILE *file)
{
    if (vita_perf_log_is_async(log, file)) {
        const bool closed = log == VitaPerfLog::video ? async_video_log.close() : async_audio_log.close();
        log_states[static_cast<unsigned>(log)] = closed ? LogState::complete : LogState::failed;
        return;
    }
    const bool clean = ferror(file) == 0;
    const bool closed = fclose(file) == 0;
    log_states[static_cast<unsigned>(log)] = clean && closed ? LogState::complete : LogState::failed;
}

bool vita_export_perf_logs()
{
    if (!ensure_directory(bridge_dir) || !ensure_directory(export_dir))
        return false;
    FILE *receipt = fopen("ux0:data/PluginDevVita/WormsArmageddon/export.log", "w");
    if (!receipt)
        return false;

    // Invalidate the old receipt before touching any exported files.
    bool ok = fputs("export_started\n", receipt) >= 0 && fflush(receipt) == 0;
    if (ok) {
        for (unsigned slot = 0; slot < names.size(); ++slot) {
            if (log_states[slot] == LogState::unavailable) {
                fprintf(receipt, "%s unavailable\n", names[slot]);
            } else if (log_states[slot] != LogState::complete || !copy_log(names[slot], receipt)) {
                fprintf(receipt, "%s failed\n", names[slot]);
                ok = false;
            }
        }
        fputs(ok ? "export_complete\n" : "export_failed\n", receipt);
    }
    return fclose(receipt) == 0 && ok;
}
