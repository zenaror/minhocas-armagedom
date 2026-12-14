#pragma once

#include <cstdint>

namespace vita_hang {
enum class Phase : uint32_t { guest, simulation, draw, terrain, scanout, gpu_queue_wait, display_wait };

void start();
void stop();
void present(uint64_t done, bool active_match);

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
