#include "platform/os.h"
#include "performance.h"
#include "replay_probe.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <psp2/io/devctl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

struct OsThread {
    pthread_t handle;
};

OsThread *os_thread_create(void *(*fn)(void *), void *arg, size_t stack_bytes)
{
    auto *thread = static_cast<OsThread *>(malloc(sizeof(OsThread)));
    if (!thread)
        return nullptr;
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes) != 0) {
        free(thread);
        return nullptr;
    }
    // With an initialized attribute and no explicit size, Vita pthreads can
    // get a 4 KiB stack. The file-resolution path alone can exceed that.
    constexpr size_t default_stack_bytes = 64 * 1024;
    int rc = pthread_attr_setstacksize(&attributes, stack_bytes ? stack_bytes : default_stack_bytes);
    if (rc == 0)
        rc = pthread_create(&thread->handle, &attributes, fn, arg);
    pthread_attr_destroy(&attributes);
    if (rc != 0) {
        free(thread);
        return nullptr;
    }
    return thread;
}

void os_thread_join(OsThread *thread)
{
    pthread_join(thread->handle, nullptr);
    free(thread);
}

void os_thread_detach(OsThread *thread)
{
    pthread_detach(thread->handle);
    free(thread);
}

void os_thread_exit() { pthread_exit(nullptr); }
void os_thread_prefer_performance() {}
void os_thread_prefer_user_initiated() {}
OsThreadId os_thread_self() { return (uintptr_t)pthread_self(); }
OsThreadId os_thread_id_of(const OsThread *thread) { return (uintptr_t)thread->handle; }

void *os_vm_reserve(size_t bytes)
{
    constexpr size_t page = 4096;
    if (bytes == 0 || bytes > SIZE_MAX - (page - 1))
        return nullptr;
    const size_t rounded = (bytes + page - 1) & ~(page - 1);
    const SceUID block = sceKernelAllocMemBlock(
        "wa_runtime", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, rounded, nullptr);
    if (block < 0)
        return nullptr;
    void *base = nullptr;
    if (sceKernelGetMemBlockBase(block, &base) < 0 || !base) {
        sceKernelFreeMemBlock(block);
        return nullptr;
    }
    memset(base, 0, rounded);
    return base;
}

void os_vm_release(void *base, size_t)
{
    if (!base)
        return;
    const SceUID block = sceKernelFindMemBlockByAddr(base, 1);
    void *actual_base = nullptr;
    if (block >= 0 && sceKernelGetMemBlockBase(block, &actual_base) == 0 && actual_base == base)
        sceKernelFreeMemBlock(block);
}

void *os_guest_arena_reserve(size_t bytes) { return os_vm_reserve(bytes); }
void os_guest_arena_release(void *base, size_t bytes) { os_vm_release(base, bytes); }

void *os_dlopen(const char *) { return nullptr; }
void *os_dlopen_noload(const char *) { return nullptr; }
void *os_dlsym(void *, const char *) { return nullptr; }
int os_dlclose(void *) { return -1; }
const char *os_dlerror() { return "native plugins unavailable in the Vita host"; }
const char *os_plugin_extension() { return ".suprx"; }

static void fill_stat(const struct stat &st, OsStat *out)
{
    out->size = st.st_size;
    out->atime = st.st_atime;
    out->mtime = st.st_mtime;
    out->ctime = st.st_ctime;
    out->is_dir = S_ISDIR(st.st_mode);
    out->is_regular = S_ISREG(st.st_mode);
    out->is_symlink = S_ISLNK(st.st_mode);
    out->is_readonly = !(st.st_mode & S_IWUSR);
}

int os_stat(const char *path, OsStat *out)
{
    VitaReplayIoGuard guard;
    struct stat st;
    if (stat(path, &st) < 0)
        return -1;
    fill_stat(st, out);
    return 0;
}

int os_lstat(const char *path, OsStat *out) { return os_stat(path, out); }
int os_mkdir(const char *path) { return mkdir(path, 0755); }
int os_rename(const char *from, const char *to)
{
    VitaReplayIoGuard guard;
    return rename(from, to);
}
int os_unlink(const char *path)
{
    VitaReplayIoGuard guard;
    return unlink(path);
}
int os_rmdir(const char *path) { return rmdir(path); }
int os_getcwd(char *buf, size_t cap) { return getcwd(buf, cap) ? 0 : -1; }
int os_chdir(const char *path) { return chdir(path); }

int os_set_readonly(const char *path, int readonly)
{
    struct stat st;
    if (stat(path, &st) < 0)
        return -1;
    return chmod(path, readonly ? st.st_mode & ~0222 : st.st_mode | 0200);
}

int os_path_is_absolute(const char *path)
{
    if (!path)
        return 0;
    const char *colon = strchr(path, ':');
    const char *slash = strchr(path, '/');
    return path[0] == '/' || (colon && colon != path && (!slash || colon < slash));
}

int os_realpath(const char *path, char *out, size_t cap)
{
    char *absolute = realpath(path, nullptr);
    if (!absolute)
        return -1;
    const size_t len = strlen(absolute) + 1;
    if (len <= cap)
        memcpy(out, absolute, len);
    free(absolute);
    return len <= cap ? 0 : -1;
}

int os_path_is_within(const char *root, const char *path)
{
    char base[1024], target[1024];
    if (os_realpath(root, base, sizeof base) || os_realpath(path, target, sizeof target))
        return 0;
    const size_t len = strlen(base);
    return strncasecmp(base, target, len) == 0 &&
        (!target[len] || target[len] == '/' || base[len - 1] == '/');
}

int os_listdir(const char *path, OsListDirFn visit, void *user)
{
    DIR *dir = opendir(path);
    if (!dir)
        return -1;
    while (const dirent *entry = readdir(dir)) {
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, "..") && visit(entry->d_name, user))
            break;
    }
    closedir(dir);
    return 0;
}

int os_mkstemp(char *name) { return mkstemp(name); }
int os_mkdtemp(char *name) { return mkdtemp(name) ? 0 : -1; }
const char *os_temp_dir() { return "ux0:data/WormsArmageddon"; }
const char *os_null_device() { return "/dev/null"; }

int os_free_space(const char *path, uint64_t *bytes_out)
{
    const char *colon = strchr(path, ':');
    if (!bytes_out || !colon || colon - path >= 15)
        return -1;
    char mount[16] = {};
    memcpy(mount, path, colon - path + 1);
    SceIoDevInfo info = {};
    if (sceIoDevctl(mount, 0x3001, nullptr, 0, &info, sizeof info) < 0)
        return -1;
    *bytes_out = info.free_size;
    return 0;
}

int os_set_mtime(const char *path, int64_t mtime)
{
    const timeval times[2] = {{(time_t)mtime, 0}, {(time_t)mtime, 0}};
    return utimes(path, times);
}

int os_registry_read(const char *, const char *, char *, size_t) { return -1; }

int os_user_data_dir(const char *app, char *buf, size_t cap)
{
    const int len = snprintf(buf, cap, "ux0:data/%s", app);
    return len >= 0 && (size_t)len < cap ? 0 : -1;
}

int os_spawn(const char *const [], int64_t *) { return -1; }
int os_wait(int64_t, int *) { return -1; }

int os_fd_open(const char *path, int flags)
{
    VitaReplayIoGuard guard;
    int native = flags & 3;
    if (flags & OS_O_CREAT) native |= O_CREAT;
    if (flags & OS_O_EXCL) native |= O_EXCL;
    if (flags & OS_O_TRUNC) native |= O_TRUNC;
    const int fd = open(path, native, 0644);
    if ((flags & 3) != OS_O_RDONLY)
        vita_replay_register_fd(path, fd);
    return fd;
}

static bool replay_file_failed(int fd)
{
    const int error = vita_replay_fd_error(fd);
    if (!error)
        return false;
    errno = error;
    return true;
}

int64_t os_fd_read(int fd, void *buf, size_t n)
{
    VitaReplayIoGuard guard;
    return replay_file_failed(fd) ? -1 : read(fd, buf, n);
}
int os_fd_reads_may_block() { return 1; }
int64_t os_fd_write(int fd, const void *buf, size_t n)
{
    VitaPerfScope measurement(VitaPerfPhase::file_write);
    VitaReplayIoGuard guard;
    if (replay_file_failed(fd))
        return -1;
    if (vita_replay_try_queue(fd, buf, n))
        return n;
    if (!vita_write_trace_enabled || !vita_perf_main)
        return write(fd, buf, n);
    const uint64_t begin = sceKernelGetSystemTimeWide();
    const int64_t written = write(fd, buf, n);
    const int saved_errno = errno;
    vita_trace_write(fd, n, written, written < 0 ? saved_errno : 0,
                     sceKernelGetSystemTimeWide() - begin);
    errno = saved_errno;
    return written;
}
int64_t os_fd_seek(int fd, int64_t offset, int whence)
{
    VitaReplayIoGuard guard;
    if (replay_file_failed(fd))
        return -1;
    const auto native = static_cast<off_t>(offset);
    if (native != offset) {
        errno = EOVERFLOW;
        return -1;
    }
    return lseek(fd, native, whence);
}

int os_fd_close(int fd)
{
    VitaReplayIoGuard guard;
    const int error = vita_replay_fd_error(fd);
    const int result = close(fd);
    vita_replay_unregister_fd(fd, result < 0 ? (errno ? errno : EIO) : 0);
    if (error) {
        errno = error;
        return -1;
    }
    return result;
}
int os_fd_dup(int fd)
{
    VitaReplayIoGuard guard;
    if (replay_file_failed(fd))
        return -1;
    vita_replay_prevent_alias(fd);
    return dup(fd);
}
int os_fd_fsync(int fd)
{
    VitaPerfScope measurement(VitaPerfPhase::file_sync);
    VitaReplayIoGuard guard;
    return replay_file_failed(fd) ? -1 : fsync(fd);
}

int os_fd_truncate(int fd, int64_t length)
{
    VitaReplayIoGuard guard;
    if (replay_file_failed(fd))
        return -1;
    const auto native = static_cast<off_t>(length);
    if (native != length) {
        errno = EOVERFLOW;
        return -1;
    }
    return ftruncate(fd, native);
}

int os_fd_stat(int fd, OsStat *out)
{
    VitaReplayIoGuard guard;
    if (replay_file_failed(fd))
        return -1;
    struct stat st;
    if (fstat(fd, &st) < 0)
        return -1;
    fill_stat(st, out);
    return 0;
}

void *os_fdopen(int fd, const char *mode)
{
    VitaReplayIoGuard guard;
    if (replay_file_failed(fd))
        return nullptr;
    vita_replay_prevent_alias(fd);
    return fdopen(fd, mode);
}

int os_exe_path(char *buf, size_t cap)
{
    const int len = snprintf(buf, cap, "app0:eboot.bin");
    return len >= 0 && (size_t)len < cap ? 0 : -1;
}

int os_install_fault_handlers(OsFaultFn) { return 0; }
int os_fault_backtrace_available() { return 0; }
void os_write_stderr_raw(const char *s, size_t n) { (void)write(STDERR_FILENO, s, n); }
void os_exit_immediately(int code) { sceKernelExitProcess(code); }

uint64_t os_monotonic_ns() { return 1000ull * sceKernelGetSystemTimeWide(); }
int os_monotonic_is_costly() { return 0; }
int os_timed_waits_are_coarse() { return 0; }

int os_localtime(int64_t seconds, struct tm *out)
{
    const time_t native = (time_t)seconds;
    return localtime_r(&native, out) ? 0 : -1;
}

int os_gmtime(int64_t seconds, struct tm *out)
{
    const time_t native = (time_t)seconds;
    return gmtime_r(&native, out) ? 0 : -1;
}

int64_t os_mktime(struct tm *inout) { return mktime(inout); }

uint64_t os_wall_time_us()
{
    timeval now = {};
    gettimeofday(&now, nullptr);
    return (uint64_t)now.tv_sec * 1000000 + now.tv_usec;
}

void os_sleep_us(uint64_t us)
{
    VitaPerfScope measurement(VitaPerfPhase::native_delay);
    while (us > UINT32_MAX) {
        sceKernelDelayThread(UINT32_MAX);
        us -= UINT32_MAX;
    }
    sceKernelDelayThread((SceUInt32)us);
}

int os_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
int os_setenv(const char *name, const char *value) { return setenv(name, value, 1); }
int os_unsetenv(const char *name) { return unsetenv(name); }
