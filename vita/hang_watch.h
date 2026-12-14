#pragma once

#include <cstdint>

namespace vita_hang {
enum class Phase : uint32_t { guest, simulation, draw, terrain, scanout, gpu_queue_wait, display_wait, present };
enum class PresentResult : uint32_t { entered, invalid_surface, no_buffers, acquire_failed, queued, submitted, submit_failed };
enum class ScanoutStage : uint32_t { display_acquire, display_vblank, queue_submit, queue_collect };

void start();
void stop();
void present(uint64_t done, bool active_match);
void present_attempt(PresentResult result);
void scanout_failed(ScanoutStage stage, int wait_result, int get_result,
                    int submitted_vcount, int observed_vcount, bool descriptor_matches);
void scanout_wrapped(int submitted_vcount, int observed_vcount);

class Scope {
public:
    explicit Scope(Phase phase);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    Phase previous_ = Phase::guest;
    bool active_ = false;
};
}
