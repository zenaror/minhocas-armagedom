#pragma once

#include <cstddef>
#include <cstdio>

enum class VitaReplayProbe { normal, baseline, batched, queued, collect, collect_queued, failed };

VitaReplayProbe vita_prepare_replay_probe();
VitaReplayProbe vita_replay_probe_mode();
const char *vita_replay_probe_profile();
const char *vita_replay_probe_registry();
bool vita_export_interrupted_replays();
bool vita_export_queued_replay();
int vita_run_replay_worker_probe();
bool vita_replay_enable_normal_queue(const char *writable_profile);
bool vita_replay_queue_active();
bool vita_replay_finish_queued();
void vita_replay_set_flush_scope(bool eligible);
void vita_replay_queue_case_flush(unsigned status);
void vita_replay_report_queue(FILE *log);

// Holds the queue lock across the completion barrier and the following
// file operation. It is inert when replay queueing is disabled.
class VitaReplayIoGuard {
public:
    VitaReplayIoGuard();
    ~VitaReplayIoGuard();
    VitaReplayIoGuard(const VitaReplayIoGuard &) = delete;
    VitaReplayIoGuard &operator=(const VitaReplayIoGuard &) = delete;
private:
    bool locked;
};
void vita_replay_register_fd(const char *path, int fd);
void vita_replay_unregister_fd(int fd, int close_error);
void vita_replay_prevent_alias(int fd);
bool vita_replay_try_queue(int fd, const void *data, size_t bytes);
void vita_replay_drain();
int vita_replay_fd_error(int fd);
void vita_replay_probe_checkpoint(bool deferred, unsigned pending, unsigned flush_status,
                                  unsigned long long since_flush_us);
