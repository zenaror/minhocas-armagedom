#pragma once

#include <algorithm>
#include <cstdint>

// Natural offline-round boundaries share the monotonic clock of DisplayPerf.
// Keep accounting per report window, including partial opening and closing
// windows. An interrupted round is recorded but never qualifies as complete.
struct VitaRoundCadence {
    struct Window {
        uint64_t duration_us = 0;
        uint64_t peak_us = 0;
        unsigned frames = 0;
        unsigned p8_frames = 0;
        unsigned queued_frames = 0;
        unsigned over_100ms = 0;
        unsigned paused_frames = 0;
    };

    uint32_t generation = 0;
    uint64_t begin_us = 0;
    uint64_t end_us = 0;
    uint64_t tail_us = 0;
    bool active = false;
    bool natural = false;

    void begin(uint64_t now)
    {
        ++generation;
        begin_us = accounted_us = last_confirmed_us = now;
        end_us = tail_us = 0;
        active = true;
        natural = false;
    }

    void confirmed(uint64_t now, bool paused, bool p8, bool queued)
    {
        if (!active)
            return;
        const uint64_t interval = now - last_confirmed_us;
        last_confirmed_us = now;
        ++window.frames;
        window.p8_frames += p8;
        window.queued_frames += queued;
        window.paused_frames += paused;
        window.over_100ms += !paused && interval > 100000;
        if (!paused)
            window.peak_us = std::max(window.peak_us, interval);
    }

    void finish(uint64_t now, bool natural_end)
    {
        if (!active)
            return;
        account(now);
        tail_us = now - last_confirmed_us;
        end_us = now;
        active = false;
        natural = natural_end;
    }

    Window report(uint64_t now)
    {
        if (active)
            account(now);
        const Window result = window;
        window = {};
        return result;
    }

private:
    uint64_t accounted_us = 0;
    uint64_t last_confirmed_us = 0;
    Window window;

    void account(uint64_t now)
    {
        window.duration_us += now - accounted_us;
        accounted_us = now;
    }
};
