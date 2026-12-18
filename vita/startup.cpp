#include "controls.h"
#include "display_mode.h"
#include "hang_watch.h"
#include "indexed_present.h"
#include "perf_log_export.h"
#include "performance.h"
#include "replay_probe.h"
#include "dx/ddraw.h"
#include "dx/dx.h"
#include "dx/host_api.h"
#include "mods/mods_internal.h"
#include "platform/os.h"
#ifndef WA_VITA_STUB
#include "host/audio.h"
#endif
#include "runtime/loader.h"
#include "runtime/native_seam.h"
#include "runtime/win32.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <psp2/io/stat.h>

extern "C" {
unsigned int _newlib_heap_size_user = 32 * 1024 * 1024;
}

#ifdef WA_VITA_STUB
extern "C" int recomp_is_call_return(uint32_t) { return 0; }
#endif

static constexpr auto data_dir = "ux0:data/WormsArmageddon";
static constexpr auto profile_dir = "ux0:data/WormsArmageddon/profile";
static constexpr auto game_exe = "ux0:data/WormsArmageddon/game/WA.exe";

static bool load_guest(FILE *log)
{
    const char *probe_registry = vita_replay_probe_registry();
    os_setenv("RECOMP_REGISTRY", probe_registry ? probe_registry : "ux0:data/WormsArmageddon/registry.json");
    fprintf(log, "load_start\n");
    if (!loader_load(game_exe)) {
        fprintf(log, "load_failed: %s\n", loader_error());
        return false;
    }
    fprintf(log, "load_pass sha=%s image=%08x entry=%08x\n",
            loader_exe_sha256(), loader_image_base(), loader_entry_point());
    const char *probe_profile = vita_replay_probe_profile();
    const char *writable_profile = probe_profile ? probe_profile : profile_dir;
    sceIoMkdir(writable_profile, 0777);
    OsStat profile = {};
    if (os_stat(writable_profile, &profile) != 0 || !profile.is_dir) {
        fprintf(log, "profile_unavailable\n");
        return false;
    }
    mods_overlay_set_profile_dir(writable_profile);
    mods_overlay_reset();
    fprintf(log, "profile_ready path=%s\n", writable_profile);
    return true;
}

#ifdef WA_VITA_STUB

static bool verify_profile_write()
{
    constexpr auto probe = "vita-profile-probe.tmp";
    char writable[1024] = {};
    if (!recomp_writable_path(probe, writable, sizeof writable) ||
            strcmp(writable, "ux0:data/WormsArmageddon/profile/vita-profile-probe.tmp") != 0)
        return false;
    const int fd = os_fd_open(writable, OS_O_WRONLY | OS_O_EXCL | OS_O_CREAT);
    if (fd < 0)
        return false;
    const bool closed_inside_profile = os_fd_close(fd) == 0 &&
        os_path_is_within(profile_dir, writable);
    return os_unlink(writable) == 0 && closed_inside_profile;
}

#else

static void activate_guest_window(uint32_t window)
{
    static bool activated;
    const uint32_t main_window = host_main_window();
    if (activated || (main_window && main_window != window))
        return;
    activated = true;
    host_post_message(window, 0x001c, 1, 0); // WM_ACTIVATEAPP
    host_post_message(window, 0x0006, 1, 0); // WM_ACTIVATE
    host_post_message(window, 0x0007, 0, 0); // WM_SETFOCUS
}
#endif

int main()
{
#ifndef WA_VITA_STUB
    const int replay_worker_probe = vita_run_replay_worker_probe();
    if (replay_worker_probe >= 0)
        return replay_worker_probe;
    const auto probe = vita_prepare_replay_probe();
    if (probe == VitaReplayProbe::collect)
        return vita_export_interrupted_replays() ? 0 : 7;
    if (probe == VitaReplayProbe::collect_queued)
        return vita_export_queued_replay() ? 0 : 7;
    if (probe == VitaReplayProbe::failed)
        return 8;
#endif
    sceIoMkdir(data_dir, 0777);
    FILE *log = fopen("ux0:data/WormsArmageddon/startup.log", "w");
    if (!log)
        return 1;
    setvbuf(log, nullptr, _IONBF, 0);

    fprintf(log, "start pointer_bytes=%u\n", (unsigned)sizeof(void *));
    if (FILE *runtime_log = freopen("ux0:data/WormsArmageddon/runtime.log", "w", stderr)) {
        setvbuf(runtime_log, nullptr, _IOLBF, 0);
        OsStat trace = {};
        if (os_stat("ux0:data/WormsArmageddon/trace-runtime", &trace) == 0)
            os_setenv("RECOMP_LOG", "2");
    } else {
        fprintf(log, "runtime_log_unavailable\n");
    }
#ifdef WA_VITA_STUB
    for (unsigned attempt = 1; attempt <= 2; ++attempt) {
        auto *memory = static_cast<volatile uint8_t *>(os_guest_arena_reserve(GUEST_SIZE));
        if (!memory) {
            fprintf(log, "stub arena=%u failed\n", attempt);
            fclose(log);
            return 2;
        }
        const auto last = GUEST_SIZE - 1;
        const bool zeroed = memory[0] == 0 && memory[last] == 0;
        memory[last] = 0x5a;
        const bool arena_ok = zeroed && memory[last] == 0x5a;
        os_guest_arena_release(const_cast<uint8_t *>(memory), GUEST_SIZE);
        fprintf(log, "stub arena=%u ok=%d\n", attempt, arena_ok);
        if (!arena_ok) {
            fclose(log);
            return 3;
        }
    }
    char resolved[1024] = {};
    const int path_rc = os_realpath(data_dir, resolved, sizeof resolved);
    fprintf(log, "stub path_rc=%d path=%s\n", path_rc, resolved);
    OsStat game = {};
    bool loaded = true;
    if (os_stat(game_exe, &game) == 0) {
        loaded = load_guest(log) && verify_profile_write();
        fprintf(log, "stub profile_write=%d\n", loaded);
    }
    fclose(log);
    return path_rc == 0 && loaded ? 0 : 5;
#else
    if (!load_guest(log)) {
        fclose(log);
        return 4;
    }
    vita_read_perf_options(profile_dir);
    vita_configure_indexed_present();
    fprintf(log, "replay_queue_active=%d\n", vita_replay_queue_active());
    OsStat export_flag = {};
    const bool export_perf = vita_perf.enabled &&
        os_stat("ux0:data/PluginDevVita/WormsArmageddon/perf-export-mcp", &export_flag) == 0;
    dx_register_shims();
    // The frontend still requests the two original startup modes.
    ddraw_set_modes(VITA_GAME_MODES);
    // This presenter copies finished pixels synchronously. Release the
    // completed frame records as soon as DirectDraw seals them.
    ddraw_set_present_callbacks(nullptr, [] { host_frame_release(host_frame_current()); });
    vita_setup_controls();
    host_set_window_shown_callback(activate_guest_window);
    OsStat capture_flag = {};
    const bool capture_audio = os_stat("ux0:data/WormsArmageddon/capture-audio", &capture_flag) == 0;
    if (capture_audio)
        host_audio_capture_begin("ux0:data/WormsArmageddon/capture.wav");
    fprintf(log, "entry_start\n");
    vita_hang::start();
    run_entry(loader_context());
    vita_hang::stop();
    const bool replay_ok = vita_replay_finish_queued();
    if (probe == VitaReplayProbe::queued)
        fprintf(log, "replay_queue_export=%d\n", replay_ok);
    else if (vita_replay_queue_active())
        fprintf(log, "replay_queue_finish=%d\n", replay_ok);
    host_audio_shutdown();
    vita_close_video_perf_log();
    if (capture_audio)
        host_audio_capture_end();
    if (export_perf)
        fprintf(log, "perf_export_mcp ok=%d\n", vita_export_perf_logs());
    fprintf(log, "entry_return exited=%d code=%u\n", process_exited(), process_exit_code());
    fclose(log);
    return replay_ok ? (process_exited() ? (int)process_exit_code() : 0) : 9;
#endif
}
