#pragma once

#include <cstdint>
#include <cstdio>

extern bool vita_frame_trace_enabled;
extern bool vita_round_cadence_enabled;
extern bool vita_update_clock_trace_enabled;

struct VitaRunClockSample {
    uint64_t ticks = 0;
    int result = -1;
};

struct VitaRunClockInterval {
    VitaRunClockSample begin, end;
    uint64_t query_us = 0;
};

VitaRunClockSample vita_trace_run_clock(int32_t uid);

struct VitaCoroExchange {
    uint64_t to_worker;
    uint64_t worker;
    uint64_t to_caller;
    uint64_t caller_wait;
    int32_t worker_uid;
    uint32_t worker_yield;
    uint64_t worker_start;
    uint64_t worker_end;
    VitaRunClockInterval worker_clock;
};

void vita_trace_ai_worker_turn(uint64_t start);
void vita_trace_ai_worker_yield(uint64_t end);
void vita_trace_coro_exchange(const VitaCoroExchange &exchange);
void vita_trace_coro_unmeasured(uint64_t start, uint64_t end);
void vita_trace_present(uint64_t entry, uint64_t done, bool paused, bool in_match);
void vita_trace_round_confirmed(uint64_t entry, uint64_t done, bool in_match, bool paused, bool p8, bool queued);
void vita_trace_gap_present(uint64_t entry, uint64_t done, bool accepted);
void vita_trace_report(FILE *log);
void vita_trace_video_report(uint64_t elapsed);
