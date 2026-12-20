#include "performance.h"
#include "indexed_present.h"
#include "projection_sort.h"
#include "hang_watch.h"
#include "replay_probe.h"
#include "perf_log_export.h"
#include "frame_trace.h"
#include "match_call_trace.h"
#include "draw_site_trace.h"
#include "ai_collision_dispatch.h"
#include "sprite_work.h"
#include "opaque_copy64.h"
#include "entity_projection_trace.h"
#include "native_fire_motion_consumer.h"
#include "controls.h"
#include "round_cadence.h"

#include "platform/os.h"
#include "runtime/guest.h"
#include "runtime/x86.h"
#include "guest_division.h"
#include "search_column_strip.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <psp2/power.h>
#include <strings.h>

extern "C" {
int vita_terrain_phase_capture = 0;
int vita_search_pick_bytes = 0;
uint32_t vita_search_pick_skipped = 0;
int vita_search_exclusion_bytes = 0;
uint32_t vita_search_exclusion_skipped = 0;
int vita_palette_spans = 0;
int vita_palette_stm = 0;
int vita_sprite_spans = 0;
int vita_opaque_rows = 0;
int vita_opaque_batch = 0;
int vita_opaque_copy64_mode = 0;
int vita_opaque_copy64_probe = 0;
int vita_short_division = vita_division_original;
int vita_ai_native_trajectory = 0;
uint32_t vita_division_reciprocals[vita_division_reciprocal_count];
int vita_search_column_span = 0;
int vita_search_column_groups = 0;
int vita_search_column_strip = 0;
int vita_search_column_strip_diagnostic = 0;
int vita_search_column_poll_slice = 0;
int vita_crate_landing_search = 0;
uint32_t vita_search_column_strip_iterations = 0;
uint32_t vita_search_column_strip_count = 0;
uint32_t vita_search_column_poll_iterations = 0;
uint32_t vita_search_column_uniform_iterations = 0;
int vita_search_room_span = 0;
uint32_t vita_search_room_iterations = 0;
uint32_t vita_search_room_boundary_groups = 0;
uint32_t vita_search_column_iterations = 0;
int vita_sprite_layout = 0;
int vita_sprite_work_enabled = 0;
int vita_entity_projection_enabled = 0;
int vita_entity_keyed_span = 0;
uint64_t vita_entity_keyed_pixels = 0;
int vita_entity_keyed_count_pixels = 0;
int vita_projection_sort_fast = 0;
int vita_sprite_neon = 0;
int vita_keyed_row_batch = 0;
uint32_t vita_keyed_rows_written = 0;
int vita_keyed_pair_probe = 0;
int vita_keyed_pair_mode = 0;
uint32_t vita_keyed_pair_eligible = 0;
uint32_t vita_keyed_pair_admitted = 0;
int vita_keyed_geometry_probe = 0;
int vita_match_call_trace = 0;
int vita_tick_tail_sites = 0;
int vita_tick_routes_enabled = 0;
int vita_audio_gain_elision = 0;
int vita_audio_play_peak_mode = 0;
int vita_audio_decode_pan = 0;
int vita_audio_render_spans = 0;
uint32_t vita_audio_gain_skips = 0;
int vita_simulation_call_trace = 0;
int vita_draw_site_trace = 0;
int vita_draw_ledger = 0;
int vita_event_routes = 0;
extern "C" { int vita_projection_call_trace = 0; }
int vita_ai_indirect_trace = 0;
int vita_ai_drop_trace = 0;
int vita_ai_drop_mask = 0;
int vita_ai_drop_path_mask = 0;
uint32_t vita_ai_drop_mask_groups = 0;
uint32_t vita_ai_drop_mask_hits = 0;
int vita_focus_object_calls = 0;
int vita_ai_direct_collision = 0;
int vita_ai_mask_points = 0;
uint32_t vita_ai_mask_hits = 0;
int vita_object_repeat_span = 0;
uint32_t vita_object_repeat_groups = 0;
uint32_t vita_object_repeat_steps = 0;
int vita_object_mask_points = 0;
int vita_native_fire_motion_mode = 0;
uint32_t vita_native_fire_motion_attempts = 0;
uint32_t vita_native_fire_motion_admitted = 0;
uint32_t vita_native_fire_motion_groups = 0;
uint32_t vita_native_fire_motion_steps = 0;
uint32_t vita_object_mask_hits = 0;
int vita_ai_score_points = 0;
int vita_ai_short_score = 0;
uint32_t vita_ai_short_score_hits = 0;
uint32_t vita_ai_score_point_hits = 0;
int vita_ai_mask_footprints = 0;
uint32_t vita_ai_mask_footprint_hits = 0;
int vita_ai_mask_footprint_edges = 0;
uint32_t vita_ai_mask_footprint_edge_candidates = 0;
uint32_t vita_ai_mask_footprint_edge_hits = 0;
int vita_ai_collision_neighborhood = 0;
int vita_ai_collision_neighborhood_probe = 0;
int vita_ai_collision_edges = 0;
int vita_ai_collision_edge_probe = 0;
uint32_t vita_ai_collision_edge_candidates = 0;
uint32_t vita_ai_collision_edge_hits = 0;
int vita_ai_scratch_bulk = 0;
uint32_t vita_ai_collision_neighborhood_iterations = 0;
uint32_t vita_ai_collision_neighborhood_hits = 0;
}

VitaPerfOptions vita_perf{};
bool vita_frame_trace_enabled = false;
bool vita_round_cadence_enabled = false;
bool vita_write_trace_enabled = false;
bool vita_update_clock_trace_enabled = false;
thread_local bool vita_perf_main = false;

VitaRunClockSample vita_trace_run_clock(int32_t uid)
{
    SceKernelThreadInfo info{};
    info.size = sizeof(info);
    const int result = sceKernelGetThreadInfo(uid, &info);
    return {info.runClocks, result};
}

namespace {
struct PhaseStats {
    VitaPerfMetric time;
    unsigned calls = 0;
};
constexpr std::array phase_names{"blit", "lock", "unlock", "flip", "recorder", "sleep", "guest_wait",
    "palette", "sprite", "audio_play", "audio_peak_scan", "audio_prepare", "audio_decode_pan", "audio_publish", "audio_render_wait",
    "sched_wait", "file_read", "native_delay", "file_write", "file_sync",
    "surface_diff", "surface_baseline",
    "peek", "message_dispatch", "message_input", "window_timers", "host_timers", "gdi_present",
    "message_tail", "message_call",
    "timer_display", "timer_mixer", "timer_file_audio", "timer_input", "timer_winmm",
    "mmio_read", "mmio_seek", "dsound_stream"};
std::array<PhaseStats, static_cast<unsigned>(VitaPerfPhase::count)> phases;
uint64_t audio_peak_bytes;
static_assert(phases.size() == phase_names.size());
constexpr unsigned first_audio_phase = static_cast<unsigned>(VitaPerfPhase::audio_play);
constexpr unsigned after_audio_phases = static_cast<unsigned>(VitaPerfPhase::scheduler);


struct KeyedGeometry {
    uint64_t indices = 0;
    uint32_t rows = 0;
};
constexpr unsigned keyed_width_classes = 4;
constexpr unsigned keyed_layout_classes = 32;
std::array<KeyedGeometry, keyed_width_classes * keyed_layout_classes> keyed_geometry;
bool cadence_only;
uint64_t previous_run_clocks = 0;
bool have_thread_info = false;
unsigned replay_flush_deferred, replay_flush_forwarded;
bool replay_batch_enabled, alternate_replay_batch;
thread_local bool replay_flush_owner;
bool alternate_sprite_neon;
bool alternate_opaque_batch;
bool alternate_opaque_copy64;
bool measure_projection_sort_enabled, alternate_projection_sort;
PhaseStats projection_sort;
uint64_t projection_sort_elements;
uint32_t projection_sort_max_elements;
uint32_t opaque_copy64_parity_cases;
uint32_t opaque_copy64_calls, opaque_copy64_rows;
uint64_t opaque_copy64_us;

uint32_t check_opaque_copy64()
{
    alignas(32) std::array<uint8_t, 160> source, expected, actual;
    for (size_t i = 0; i < source.size(); ++i)
        source[i] = uint8_t(i * 37u + i / 3u);
    for (unsigned src = 32; src < 64; ++src) {
        for (unsigned dst = 32; dst < 64; ++dst) {
            expected.fill(0xa5);
            actual = expected;
            memcpy(expected.data() + dst, source.data() + src, 64);
            vita_copy_opaque_64(actual.data() + dst, source.data() + src);
            if (actual != expected)
                return 0;
        }
    }
    return 32 * 32;
}
unsigned opaque_batches, opaque_batch_rows;

struct DrawSiteFrame {
    uint64_t total = 0, maximum = 0;
    uint32_t pc = 0, target = 0;
    unsigned count = 0;
};

struct MatchCallFrame {
    uint64_t total = 0, longest = 0;
    uint32_t guest_pc = 0;
    uint32_t guest_target = 0;
    uint64_t worker = 0;
    bool worker_valid = false;
};

constexpr unsigned tick_callback_first_slot = VITA_SIMULATION_FIRST_SITE + VITA_SIMULATION_SITE_COUNT;
constexpr unsigned tick_callback_sites = 3;
constexpr unsigned simulation_setup_first_slot = tick_callback_first_slot + tick_callback_sites;
constexpr unsigned simulation_setup_sites = 6;
constexpr std::array<unsigned, 16> match_site_limits{
    0, VITA_MATCH_FRAME_SITES, VITA_MATCH_CALL_SITES, 133, 141, 144, 173, 185, 227, 339, 373, 376,
    VITA_SIMULATION_FIRST_SITE, tick_callback_first_slot, simulation_setup_first_slot,
    simulation_setup_first_slot + simulation_setup_sites,
};
constexpr unsigned projection_first_slot = match_site_limits[11];
constexpr unsigned update_first_slot = match_site_limits[3];
constexpr unsigned update_site_end = match_site_limits[7];
constexpr unsigned update_child_sites = update_site_end - update_first_slot;
constexpr unsigned worker_trace_capacity = 24;
constexpr uint32_t draw_update_call = 0x00529b57;
constexpr uint32_t match_update_call = 0x00534b2c;
constexpr uint32_t match_update_return = 0x00534b31;

struct WorkerSlice {
    uint64_t start = 0, end = 0;
    int32_t uid = -1;
    VitaRunClockInterval clock;
};

struct UpdateRunClock {
    uint64_t start = 0, end = 0;
    int32_t uid = -1;
    VitaRunClockInterval clock;
    std::array<uint64_t, update_child_sites> child_us{};
    std::array<uint32_t, update_child_sites> child_calls{};
};

struct MatchUpdateTrace {
    uint64_t start = 0, end = 0;
    uint32_t invocation = 0;
    bool complete = false;
    unsigned slices = 0;
    std::array<WorkerSlice, worker_trace_capacity> worker;
    UpdateRunClock owner;
};

struct WorkerTimeline {
    std::array<WorkerSlice, worker_trace_capacity> slices;
    unsigned next = 0, size = 0;
    uint64_t discarded_until = 0;

    void record(const WorkerSlice &slice)
    {
        if (size == slices.size())
            discarded_until = std::max(discarded_until, slices[next].end);
        else
            ++size;
        slices[next] = slice;
        next = (next + 1) % slices.size();
    }

    void capture(MatchUpdateTrace &sample, uint32_t invocation, uint64_t start, uint64_t end) const
    {
        sample.start = start;
        sample.end = end;
        sample.invocation = invocation;
        sample.complete = start >= discarded_until;
        sample.slices = 0;
        const auto first = (next + slices.size() - size) % slices.size();
        for (unsigned i = 0; i < size; ++i) {
            const auto &slice = slices[(first + i) % slices.size()];
            if (slice.start >= end || slice.end <= start)
                continue;
            if (slice.uid < 0)
                sample.complete = false;
            else
                sample.worker[sample.slices++] = slice;
        }
    }
} worker_timeline;

uint32_t match_update_invocations = 0;
UpdateRunClock completed_update_clock;
std::array<uint64_t, update_child_sites> update_child_us;
std::array<uint32_t, update_child_sites> update_child_calls;

struct AiProbeSite {
    uint32_t target, first_return, last_return;
    uint32_t alternate_return = 0;
};
constexpr std::array ai_sites{
    AiProbeSite{0x0054b2e0, 0x0054b7c5, 0x0054b7c5},
    AiProbeSite{0x0054af90, 0x0054b2f6, 0x0054b2f6},
    AiProbeSite{0x00541130, 0x0054b37c, 0x0054b5b7},
    AiProbeSite{0x004fdf90, 0x0054b642, 0x0054b642},
    AiProbeSite{0x005225e0, 0x0054c413, 0x0054c413},
    AiProbeSite{0x004fed20, 0x0054c4d9, 0x0054c4d9},
    AiProbeSite{0x004fe070, 0x0054c5dd, 0x0054c5dd},
    AiProbeSite{0x0054bfd0, 0x0054c673, 0x0054c673},
    AiProbeSite{0x0054a8f0, 0x0054c755, 0x0054c755},
    AiProbeSite{0x004fb9d0, 0x0054c7dc, 0x0054c7dc},
    AiProbeSite{0x0054bc30, 0x0054c063, 0x0054c063},
    AiProbeSite{0x0054be20, 0x0054c0f2, 0x0054c0f2},
    AiProbeSite{0x0054a130, 0x0054c268, 0x0054c268, 0x0054d0a2},
    AiProbeSite{0x00522700, 0x0054b082, 0x0054b082},
    AiProbeSite{0x00549050, 0x0054b0cc, 0x0054b0cc},
    AiProbeSite{0x0054ae50, 0x0054b0da, 0x0054b0da},
    AiProbeSite{0x00549110, 0x0054b0ea, 0x0054b0ea},
    AiProbeSite{0x0054b890, 0x0054b0f8, 0x0054b0f8},
    AiProbeSite{0x0054baa0, 0x0054b106, 0x0054b106},
    AiProbeSite{0x0054bb90, 0x0054b114, 0x0054b114},
    AiProbeSite{0x0054c880, 0x0054b124, 0x0054b124},
    AiProbeSite{0x0054ca20, 0x0054b132, 0x0054b132},
    AiProbeSite{0x0054cb00, 0x0054b140, 0x0054b140},
    AiProbeSite{0x0054cbf0, 0x0054b150, 0x0054b150},
    AiProbeSite{0x0054e880, 0x0054b15e, 0x0054b15e},
    AiProbeSite{0x0054e8e0, 0x0054b16c, 0x0054b16c},
    AiProbeSite{0x0054e9b0, 0x0054b17c, 0x0054b17c},
    AiProbeSite{0x0054d3b0, 0x0054b18a, 0x0054b18a},
    AiProbeSite{0x0054d410, 0x0054b198, 0x0054b198},
    AiProbeSite{0x0054d4e0, 0x0054b1a8, 0x0054b1a8},
    AiProbeSite{0x0054e440, 0x0054b1cf, 0x0054b1cf},
    AiProbeSite{0x0054e4e0, 0x0054b1dd, 0x0054b1dd},
    AiProbeSite{0x0054da40, 0x0054b1ed, 0x0054b1ed},
    AiProbeSite{0x0054dad0, 0x0054b1fb, 0x0054b1fb},
    AiProbeSite{0x0054db70, 0x0054b20b, 0x0054b20b},
    AiProbeSite{0x00548e70, 0x0054b21b, 0x0054b21b},
    AiProbeSite{0x00548ab0, 0x0054b22b, 0x0054b22b},
    AiProbeSite{0x0054af50, 0x0054b23b, 0x0054b23b},
    AiProbeSite{0x0054d150, 0x00548b9e, 0x00548b9e, 0x00549783},
    AiProbeSite{0x0054ce00, 0x0054d2cc, 0x0054d2cc},
    AiProbeSite{0x005496d0, 0x0054c8b7, 0x0054c8b7},
    AiProbeSite{0x00549870, 0x0054c900, 0x0054c900},
    AiProbeSite{0x00549980, 0x0054990a, 0x0054990a},
    AiProbeSite{0x00549fd0, 0x00549bc0, 0x00549bcc},
    AiProbeSite{0x00549e90, 0x0054a05c, 0x0054a05c},
    AiProbeSite{0x00549d30, 0x00549ec2, 0x0054a017},
    AiProbeSite{0x0054aec0, 0x0054c914, 0x0054c914},
    AiProbeSite{0x0054ccd0, 0x0054ce59, 0x0054ce59},
};
constexpr size_t ai_indirect_first = ai_sites.size();
constexpr std::array<uint32_t, 9> ai_indirect_sites{
    0x00548b9c, 0x0054d208, 0x0054bee4, 0x00549a3b, 0x00549ab3, 0x00549ae8, 0x0054a003,
    0x0054ce77, 0x0054cf48,
};
constexpr size_t ai_scope_count = ai_indirect_first + ai_indirect_sites.size();
static_assert(ai_scope_count <= 64);
uint64_t ai_hooks;
bool ai_trace_requested;
bool alternate_ai_scratch_bulk;
bool alternate_short_division;
bool alternate_reciprocal_division;
bool alternate_ai_direct_collision;
bool alternate_ai_mask_points;
bool alternate_object_mask_points;
bool alternate_ai_score_points;
bool alternate_ai_mask_footprints;
bool alternate_ai_collision_neighborhood;
bool alternate_ai_collision_edges;
bool alternate_search_column;
bool alternate_column_strip;
struct ColumnStripGuardSample {
    unsigned calls = 0;
    uint32_t column = 0, backedges = 0, width = 0, height = 0, shift = 0;
    uint32_t src_pitch = 0, dst_pitch = 0;
};
std::array<ColumnStripGuardSample, vita_strip_guard_count> column_strip_guard_samples{};
constexpr std::array column_strip_guard_names{
    "span_off", "observed", "stack", "cursor", "state", "geometry", "byte_limit",
    "poll_limit", "range", "source_alias", "metadata_alias", "accepted",
};
static_assert(column_strip_guard_names.size() == column_strip_guard_samples.size());
bool alternate_column_groups;
bool alternate_column_poll_slice;
bool alternate_column_poll_boundaries;
bool trace_tick_search_enabled;
bool terrain_call_ab;
// Modes A and B both measure grouped masks; B keeps rank fast for every search.
bool terrain_pick_ab;
bool terrain_pick_fixed;
bool terrain_call_active;
unsigned terrain_call_sequence;
struct TerrainTailCall {
    uint64_t elapsed = 0;
    uint32_t target = 0;
    bool returned = false;
};
struct TerrainPhaseTrace {
    X86 *cpu = nullptr;
    unsigned next = 0;
    std::array<uint64_t, 6> cuts{};
    std::array<TerrainTailCall, 3> tail_calls{};
};
TerrainPhaseTrace terrain_phase_trace;
struct TerrainCallSample {
    uint64_t elapsed;
    unsigned id, column, room, merged, boundaries, result;
    bool complete;
    std::array<uint64_t, 4> phase_us{};
    uint32_t pick_skipped = 0;
    uint32_t exclusion_skipped = 0;
    std::array<uint64_t, 4> tail_us{};
    unsigned tail_cuts = 0;
    std::array<TerrainTailCall, 3> tail_calls{};
};
std::array<TerrainCallSample, 8> terrain_calls;
unsigned terrain_call_count;
bool alternate_search_room;
bool alternate_search_room_boundaries;
bool alternate_palette_stm;
bool alternate_keyed_rows;
bool alternate_keyed_pair;
// The guest baton makes frame_work single-owner. Each worker retains the
// active scopes on its own stack across handoffs, but books time per frame.
thread_local uint32_t ai_worker_turn;
thread_local uint64_t ai_active_scopes;
thread_local std::array<uint64_t, ai_scope_count> ai_scope_start;
thread_local std::array<uint32_t, ai_indirect_sites.size()> ai_scope_target;
static_assert(ai_scope_count < 64);

struct AiCallWork {
    uint64_t main = 0, worker = 0;
    unsigned calls = 0, crossed_turn = 0;
    uint32_t target = 0;
};

struct WriteSample {
    uint64_t elapsed = 0;
    uint32_t stream = 0;
    size_t requested = 0;
    int64_t written = 0;
    int fd = -1, error = 0;
};
uint32_t active_replay_stream;
uint64_t replay_write_us, other_write_us;
unsigned replay_write_calls, other_write_calls;
WriteSample peak_replay_write, peak_other_write;

struct TickSearchSample {
    uint64_t elapsed = 0;
    uint32_t column = 0, room = 0, uniform = 0, strip = 0;
    bool comparable = false;
};

struct TickRouteSample {
    uint64_t elapsed = 0, worker = 0;
    uint32_t target = 0;
    unsigned calls = 0;
    bool worker_valid = true;
};

constexpr unsigned tick_volume_slot = 19;
constexpr unsigned tick_route_count = tick_volume_slot + 1;

struct TickBatchSample {
    uint64_t elapsed = 0, worker = 0, debt_in = 0, debt_out = 0;
    std::array<uint64_t, 3> child_us{};
    std::array<unsigned, 3> child_calls{};
    std::array<TickRouteSample, tick_route_count> route{};
    uint32_t caller = 0;
    uint8_t result = 0;
    bool debt_valid = false, worker_valid = false;
};

constexpr unsigned tick_batch_capacity = 12;
bool audio_gain_elision_alternate;
VitaPerfMetric audio_gain_setter_time;
unsigned audio_gain_setter_calls, audio_gain_setter_delayed;
bool audio_lanczos_cache_alternate;
bool audio_lanczos_cache_selected;
bool trace_tick_batch_installed;
bool trace_tick_batch_enabled;
bool trace_tick_batch_alternate;
TickBatchSample tick_batch_sample;
bool tick_batch_active;

// Observe one frame in four without enabling event or per-point clocks.
unsigned cadence_object_phase = 4;
bool cadence_event_callback, cadence_event_child;
unsigned cadence_event_leaf_hooks;
struct CadenceLeafTime {
    uint64_t us = 0;
    unsigned calls = 0;
};
constexpr unsigned cadence_leaf_count = 9;
using CadenceLeafTimes = std::array<CadenceLeafTime, cadence_leaf_count>;
struct CadenceEventScope {
    uint32_t generation = 0;
    bool active = false, inside_child = false, inside_leaf = false, invalid_child = false;
    CadenceLeafTimes leaves;
    uint64_t child_us = 0;
    unsigned child_calls = 0;
} cadence_event_scope;

struct FrameWork {
    uint64_t cadence_object_us = 0;
    unsigned cadence_object_calls = 0;
    uint64_t cadence_event_child_us = 0;
    unsigned cadence_event_child_calls = 0;
    CadenceLeafTimes cadence_event_leaves{};
    std::array<AiCallWork, ai_scope_count> ai;
    unsigned exchanges = 0;
    uint64_t to_worker = 0, worker = 0, to_caller = 0, caller_wait = 0;
    uint64_t longest_exchange = 0;
    uint32_t worker_yield = 0;
    unsigned sim_calls = 0, draw_calls = 0;
    uint64_t sim = 0, draw = 0;
    uint64_t scheduler = 0, file_read = 0, native_delay = 0, file_write = 0, file_sync = 0;
    WriteSample longest_write;
    TickSearchSample longest_tick_search;
    // 00529f30 is reached from catch-up and regular update paths.
    std::array<unsigned, 2> tick_search_calls{};
    std::array<uint64_t, 2> tick_search_total{};
    std::array<TickBatchSample, tick_batch_capacity> tick_batch{};
    uint64_t tick_batch_total = 0;
    unsigned tick_batch_count = 0;
    unsigned tick_batch_crossed = 0;
    std::array<MatchCallFrame, match_site_limits.size() - 1> calls;
    std::array<DrawSiteFrame, tick_callback_sites> tick_callbacks;
    std::array<PhaseStats, after_audio_phases - first_audio_phase> audio_play;
    uint64_t audio_peak_bytes;
    MatchUpdateTrace match_update;
    uint64_t surface_diff = 0, surface_baseline = 0, video_report = 0;
    unsigned draw_update_calls = 0, match_update_calls = 0;
    uint64_t longest_draw = 0, longest_draw_run = 0;
    int longest_draw_clock_rc = -1;
};

// Attribute each interval to the innermost observed scope, on the main
// thread only. Timestamps already taken by the scopes drive the ledger.
enum CpuGapPhase : unsigned {
    gap_other, gap_draw, gap_sim, gap_palette, gap_sprite, gap_surface,
    gap_file, gap_wait, gap_prepare, gap_frame_outer, gap_message_queue, gap_message_frame,
    gap_message_wrapper, gap_peek, gap_message_dispatch, gap_message_input, gap_window_timers,
    gap_host_timers, gap_gdi_present, gap_message_keyboard, gap_message_tail, gap_message_call,
    gap_world_draw, gap_world_projection, gap_world_effects, gap_world_overlays,
    gap_scene_changes, gap_view_composition, gap_projection_tiles, gap_projection_entities,
    gap_projection_world_layer, gap_projection_tile_blit, gap_projection_sort,
    gap_timer_display, gap_timer_mixer, gap_timer_file_audio, gap_timer_input,
    gap_timer_winmm, gap_timer_stream, gap_mmio_read, gap_mmio_seek, gap_dsound_stream,
    gap_entity_repeat, gap_entity_repeat_blit,
#ifdef VITA_PROJECTION_RASTER_PROBE
    gap_tile_sprite_setup, gap_tile_sprite_rows, gap_repeat_sprite_setup, gap_repeat_sprite_rows,
#endif
    gap_phase_count,
};
constexpr const char *gap_names[] = {"other", "draw", "sim", "palette", "sprite", "surface", "file", "wait", "prepare",
    "frame_outer", "message_queue", "message_frame", "message_wrapper", "peek",
    "message_dispatch", "message_input", "window_timers", "host_timers", "gdi_present",
    "message_keyboard", "message_tail", "message_call", "world_draw", "world_projection",
    "world_effects", "world_overlays", "scene_changes", "view_composition", "projection_tiles",
    "projection_entities", "projection_world_layer", "projection_tile_blit", "projection_sort",
    "timer_display", "timer_mixer", "timer_file_audio", "timer_input", "timer_winmm",
    "timer_stream", "mmio_read", "mmio_seek", "dsound_stream", "entity_repeat", "entity_repeat_blit",
#ifdef VITA_PROJECTION_RASTER_PROBE
    "tile_sprite_setup", "tile_sprite_rows", "repeat_sprite_setup", "repeat_sprite_rows",
#endif
};
static_assert(std::size(gap_names) == gap_phase_count);
using GapTimes = std::array<uint64_t, gap_phase_count>;
bool trace_cpu_gap;
bool trace_projection_repeat;
bool trace_tile_reuse;
bool mmio_buffer_selected;
bool alternate_match_sites;
bool alternate_simulation_sites;
bool alternate_draw_sites;
bool alternate_draw_ledger;
bool alternate_event_routes;
bool focused_event_routes;
bool focused_descendants, focused_descendants_selected, focused_descendants_continuous;
bool event_descendants_selected, alternate_event_descendants;
bool skip_match_sites;
uint32_t message_call_target;
bool message_call_target_seen;
bool message_call_target_mixed;
struct ProjectionRenderer {
    uint32_t target = 0;
    bool seen = false;
    bool mixed = false;

    void observe()
    {
        const uint32_t renderer = rd32(0x0079d6d4u);
        const uint32_t vtable = renderer >= GUEST_NULL_LIMIT && gm_valid(renderer, 4)
            ? rd32(renderer) : 0;
        const uint32_t method = vtable >= GUEST_NULL_LIMIT && gm_valid(vtable, 0x60)
            ? rd32(vtable + 0x5cu) : 0;
        if (!seen) {
            target = method;
            seen = true;
        } else if (target != method) {
            mixed = true;
        }
    }
};
ProjectionRenderer projection_tile_renderer, projection_repeat_renderer;

struct ProjectionRepeatCounts {
    unsigned entries = 0;
    unsigned blits = 0;
    unsigned rectangles = 0;
    uint64_t rows = 0;
    uint64_t pixels = 0;
};

struct TileDraw {
    uint32_t renderer;
    uint32_t source;
    uint32_t backing;
    uint32_t x, y, source_x, source_y, width, height, flags;

    bool same_source(const TileDraw &old) const
    {
        return source == old.source && backing == old.backing && source_x == old.source_x &&
            source_y == old.source_y && width == old.width && height == old.height && flags == old.flags;
    }
};

struct TileDrawList {
    std::array<TileDraw, 512> draws;
    unsigned count = 0;
    bool complete = true;
    void reset() { count = 0; complete = true; }
};
std::array<TileDrawList, 2> tile_draw_lists;
unsigned current_tile_list;
bool previous_tile_list_valid;

struct TileReuse {
    unsigned frames = 0, same_sequence = 0, rejected = 0;
    uint64_t draws = 0, pixels = 0, keyed_pixels = 0;
    uint64_t same_source_pixels = 0, same_position_pixels = 0, same_sequence_pixels = 0;

    void record(const TileDrawList &current, const TileDrawList &previous)
    {
        ++frames;
        draws += current.count;
        uint64_t frame_pixels = 0;
        bool identical = current.count == previous.count;
        for (unsigned i = 0; i < current.count; ++i) {
            const auto &draw = current.draws[i];
            const uint64_t area = uint64_t(draw.width) * draw.height;
            frame_pixels += area;
            if (draw.flags & 2u)
                keyed_pixels += area;
            const bool same_source = i < previous.count && draw.same_source(previous.draws[i]);
            const bool same_position = same_source && draw.renderer == previous.draws[i].renderer &&
                draw.x == previous.draws[i].x && draw.y == previous.draws[i].y;
            if (same_source)
                same_source_pixels += area;
            if (same_position)
                same_position_pixels += area;
            identical &= same_position;
        }
        pixels += frame_pixels;
        if (identical) {
            ++same_sequence;
            same_sequence_pixels += frame_pixels;
        }
    }
};

struct CpuGap {
    GapTimes elapsed{};
    ProjectionRepeatCounts repeat;
    uint64_t last = 0, begin = 0;
    unsigned phase = gap_other;
    bool valid = false;
#ifdef VITA_PROJECTION_RASTER_PROBE
    uint32_t sprite_frame_pointer = 0;
#endif

    unsigned advance(uint64_t now, unsigned next)
    {
        if (!trace_cpu_gap)
            return gap_other;
        if (last && now >= last)
            elapsed[phase] += now - last;
        else if (last)
            valid = false;
        last = now;
        const unsigned previous = phase;
        phase = next;
        return previous;
    }
} cpu_gap;

CpuGapPhase gap_phase(VitaPerfPhase phase)
{
    switch (phase) {
    case VitaPerfPhase::palette: return gap_palette;
    case VitaPerfPhase::sprite: return gap_sprite;
    case VitaPerfPhase::blit:
    case VitaPerfPhase::lock:
    case VitaPerfPhase::unlock:
    case VitaPerfPhase::flip:
    case VitaPerfPhase::surface_diff:
    case VitaPerfPhase::surface_baseline:
    case VitaPerfPhase::recorder: return gap_surface;
    case VitaPerfPhase::file_read:
    case VitaPerfPhase::file_write:
    case VitaPerfPhase::file_sync: return gap_file;
    case VitaPerfPhase::sleep:
    case VitaPerfPhase::wait:
    case VitaPerfPhase::scheduler:
    case VitaPerfPhase::native_delay: return gap_wait;
    case VitaPerfPhase::probe_peek: return gap_peek;
    case VitaPerfPhase::probe_dispatch: return gap_message_dispatch;
    case VitaPerfPhase::probe_input: return gap_message_input;
    case VitaPerfPhase::probe_window_timers: return gap_window_timers;
    case VitaPerfPhase::probe_host_timers: return gap_host_timers;
    case VitaPerfPhase::probe_gdi: return gap_gdi_present;
    case VitaPerfPhase::probe_message_tail: return gap_message_tail;
    case VitaPerfPhase::probe_message_call: return gap_message_call;
    case VitaPerfPhase::probe_timer_display: return gap_timer_display;
    case VitaPerfPhase::probe_timer_mixer: return gap_timer_mixer;
    case VitaPerfPhase::probe_timer_file_audio: return gap_timer_file_audio;
    case VitaPerfPhase::probe_timer_input: return gap_timer_input;
    case VitaPerfPhase::probe_timer_winmm: return gap_timer_winmm;
    case VitaPerfPhase::probe_mmio_read: return gap_mmio_read;
    case VitaPerfPhase::probe_mmio_seek: return gap_mmio_seek;
    case VitaPerfPhase::probe_dsound_stream: return gap_dsound_stream;
    default: return gap_other;
    }
}

constexpr std::array<uint64_t, 9> frame_bucket_limits{
    16667, 25000, 30000, 33333, 40000, 50000, 66667, 100000, 200000,
};
struct FrameDistribution {
    uint64_t time = 0;
    std::array<unsigned, frame_bucket_limits.size() + 1> counts{};
};

struct TraceWindow {
    uint64_t cadence_object_us = 0, cadence_object_draw_us = 0, cadence_object_interval_us = 0;
    unsigned cadence_object_frames = 0, cadence_object_active_frames = 0;
    unsigned cadence_object_calls = 0, cadence_object_rejected = 0;
    uint64_t cadence_event_child_us = 0;
    unsigned cadence_event_child_calls = 0;
    CadenceLeafTimes cadence_event_leaves{};
    std::array<FrameDistribution, 2> timing;
    unsigned frames = 0, match_frames = 0, pause_frames = 0;
    unsigned over_33ms = 0, over_66ms = 0, over_100ms = 0;
    unsigned exchanges = 0, worker_changes = 0;
    uint64_t sim = 0, draw = 0, gap = 0;
    GapTimes gap_exclusive{}, peak_gap_exclusive{};
    ProjectionRepeatCounts projection_repeat;
    TileReuse tile_reuse;
    bool peak_gap_exclusive_valid = false;
    uint64_t gap_exclusive_us = 0;
    unsigned gap_exclusive_frames = 0;
    uint64_t to_worker = 0, worker = 0, to_caller = 0, caller_wait = 0;
    int32_t last_worker = -1;
    uint64_t gap_peak = 0, peak_entry = 0, peak_interval = 0;
    bool peak_paused = false, peak_in_match = false;
    FrameWork peak_work;
    std::array<AiCallWork, ai_scope_count> ai;
} trace_window;

FrameWork frame_work;
uint32_t trace_frame_generation;
using DrawSiteFrameTotals = std::array<DrawSiteFrame, VITA_MATCH_FRAME_SITES>;
DrawSiteFrameTotals draw_site_frame, peak_draw_sites;
uint64_t trace_previous_entry = 0, trace_previous_done = 0;

struct EventCallbackCost {
    uint64_t total = 0;
    uint32_t target = 0;
    unsigned calls = 0;
};

struct EventLeafSite {
    uint32_t target, return_pc;
};
constexpr std::array event_leaf_sites{
    EventLeafSite{0x00542e60u, 0x0055415eu},
    EventLeafSite{0x00553500u, 0x00554165u},
    EventLeafSite{0x00553370u, 0x0055416cu},
    EventLeafSite{0x005531c0u, 0x00554173u},
    EventLeafSite{0x00569580u, 0x00554181u},
};
unsigned event_leaf_hooks;

struct EventRouteCost {
    uint64_t elapsed = 0, fanout = 0, callbacks = 0, maximum = 0;
    unsigned calls = 0, callback_calls = 0;
    uint32_t event = 0;
    std::array<EventCallbackCost, 4> targets{};
    std::array<uint64_t, event_leaf_sites.size()> leaves{};
};

constexpr uint32_t focused_event_return = 0x0055e453u;
constexpr std::array<uint32_t, 3> event_return_pc{0x0055e128u, 0x0055e508u, focused_event_return};
EventRouteCost focused_event_frame, focused_event_peak;
bool focused_event_mixed, focused_event_peak_mixed;
uint64_t focused_event_window_us;
unsigned focused_event_window_calls;
using EventRouteCosts = std::array<EventRouteCost, 33>;
std::array<EventRouteCosts, event_return_pc.size()> event_route_window;
unsigned event_present_crossings;
struct EventTraceScope {
    EventRouteCost cost;
    uint32_t frame = 0;
    unsigned fanout_depth = 0;
    bool inside_leaf = false;
    bool active = false;
} event_trace_scope;

EventTraceScope *current_event_trace()
{
    // Guest exception recovery can bypass a hook's return. Ignore any
    // abandoned state at the next frame without retaining a stack pointer.
    return vita_perf_main && event_trace_scope.active && event_trace_scope.frame == trace_frame_generation
        ? &event_trace_scope : nullptr;
}

void add_event_callback(EventRouteCost &cost, uint32_t target, uint64_t elapsed, unsigned calls)
{
    for (auto &entry : cost.targets) {
        if (entry.calls && entry.target != target)
            continue;
        entry.target = target;
        entry.total += elapsed;
        entry.calls += calls;
        break;
    }
}

void accumulate_event_route(EventRouteCost &bucket, const EventRouteCost &cost, uint64_t elapsed)
{
    bucket.elapsed += elapsed;
    bucket.fanout += cost.fanout;
    bucket.callbacks += cost.callbacks;
    bucket.maximum = std::max(bucket.maximum, elapsed);
    ++bucket.calls;
    bucket.callback_calls += cost.callback_calls;
    for (size_t i = 0; i < event_leaf_sites.size(); ++i)
        bucket.leaves[i] += cost.leaves[i];
    for (const auto &entry : cost.targets) {
        if (entry.calls)
            add_event_callback(bucket, entry.target, entry.total, entry.calls);
    }
}

void trace_event_route(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_event_routes || !vita_perf_main || current_event_trace() || !gm_valid(sp, 12)) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const uint32_t ret = rd32(sp);
    if (focused_event_routes && ret != focused_event_return) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const auto route = std::find(event_return_pc.begin(), event_return_pc.end(), ret);
    if (route == event_return_pc.end()) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    const uint32_t event = rd32(sp + 8);
    const auto frame = trace_frame_generation;
    auto &scope = event_trace_scope;
    scope = {};
    scope.frame = frame;
    scope.cost.event = event;
    scope.active = true;
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const uint64_t elapsed = sceKernelGetSystemTimeWide() - start;
    if (scope.frame == frame)
        scope.active = false;
    if (frame != trace_frame_generation) {
        ++event_present_crossings;
        return;
    }

    if (focused_event_routes) {
        if (focused_event_frame.calls)
            focused_event_mixed |= focused_event_frame.event != event;
        else
            focused_event_frame.event = event;
        accumulate_event_route(focused_event_frame, scope.cost, elapsed);
        return;
    }

    auto &routes = event_route_window[route - event_return_pc.begin()];
    const auto last = routes.end() - 1;
    const auto found = std::find_if(routes.begin(), last, [&](const auto &bucket) {
        return !bucket.calls || bucket.event == event;
    });
    auto &bucket = *found;
    bucket.event = found == last ? UINT32_MAX : event;
    accumulate_event_route(bucket, scope.cost, elapsed);
}

void trace_event_fanout(X86 *cpu, uint32_t index)
{
    auto *scope = current_event_trace();
    if (!scope) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const uint32_t frame = scope->frame;
    const bool outer = scope->fanout_depth++ == 0;
    const uint64_t start = outer ? sceKernelGetSystemTimeWide() : 0;
    recomp_base_ptrs[index](cpu);
    if (scope->frame == frame) {
        if (outer)
            scope->cost.fanout += sceKernelGetSystemTimeWide() - start;
        --scope->fanout_depth;
    }
}

template<size_t slot>
void trace_event_leaf(X86 *cpu, uint32_t index)
{
    auto *scope = current_event_trace();
    const auto sp = cpu->r[R_ESP];
    if (!scope || scope->fanout_depth || scope->inside_leaf ||
            !gm_valid(sp, 4) || rd32(sp) != event_leaf_sites[slot].return_pc) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const uint32_t frame = scope->frame;
    scope->inside_leaf = true;
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    if (scope->frame == frame) {
        scope->cost.leaves[slot] += sceKernelGetSystemTimeWide() - start;
        scope->inside_leaf = false;
    }
}

void report_event_routes(FILE *log)
{
    fprintf(log, " event_routes=%d event_present_crossings=%u event_leaf_hooks=%x",
        vita_event_routes, event_present_crossings, event_leaf_hooks);
    if (focused_event_routes) {
        const auto &peak = focused_event_peak;
        fprintf(log, " event_focus_us=%llu event_focus_calls=%u"
            " peak_event_id=%u peak_event_mixed=%d peak_event_us=%llu peak_event_calls=%u"
            " peak_event_fanout_us=%llu peak_event_callback_us=%llu peak_event_callback_calls=%u",
            (unsigned long long)focused_event_window_us, focused_event_window_calls,
            peak.event, focused_event_peak_mixed, (unsigned long long)peak.elapsed, peak.calls,
            (unsigned long long)peak.fanout, (unsigned long long)peak.callbacks, peak.callback_calls);
        for (const auto &target : peak.targets) {
            if (target.calls)
                fprintf(log, " peak_event_callback_%08x=%llu,%u", target.target,
                    (unsigned long long)target.total, target.calls);
        }
        focused_event_peak = {};
        focused_event_peak_mixed = false;
        focused_event_window_us = focused_event_window_calls = event_present_crossings = 0;
        return;
    }
    for (size_t route = 0; route < event_route_window.size(); ++route) {
        const auto &events = event_route_window[route];
        const unsigned missing = events.size();
        std::array<unsigned, 3> leading{missing, missing, missing};
        unsigned calls = 0;
        uint64_t elapsed = 0;
        for (unsigned i = 0; i < events.size(); ++i) {
            calls += events[i].calls;
            elapsed += events[i].elapsed;
            if (!events[i].calls)
                continue;
            const auto place = std::find_if(leading.begin(), leading.end(), [&](unsigned prior) {
                return prior == events.size() || events[i].elapsed > events[prior].elapsed;
            });
            if (place != leading.end()) {
                std::move_backward(place, leading.end() - 1, leading.end());
                *place = i;
            }
        }
        if (calls)
            fprintf(log, " event_route_%08x=%llu,%u", event_return_pc[route],
                (unsigned long long)elapsed, calls);
        for (const auto id : leading) {
            if (id == events.size())
                break;
            const auto &bucket = events[id];
            fprintf(log, " event_%08x_%u=%llu,%llu,%llu,%llu,%u,%u", event_return_pc[route], bucket.event,
                (unsigned long long)bucket.elapsed, (unsigned long long)bucket.fanout,
                (unsigned long long)bucket.callbacks, (unsigned long long)bucket.maximum,
                bucket.calls, bucket.callback_calls);
            for (size_t i = 0; i < bucket.leaves.size(); ++i) {
                if (bucket.leaves[i])
                    fprintf(log, " event_leaf_%08x_%u_%08x=%llu", event_return_pc[route], bucket.event,
                        event_leaf_sites[i].target, (unsigned long long)bucket.leaves[i]);
            }
            for (const auto &target : bucket.targets) {
                if (target.calls)
                    fprintf(log, " event_cb_%08x_%u_%08x=%llu,%u", event_return_pc[route], bucket.event,
                        target.target, (unsigned long long)target.total, target.calls);
            }
        }
    }
    event_route_window = {};
    event_present_crossings = 0;
}


constexpr std::array<uint32_t, 5> descendant_event_ids{1, 2, 3, 5, 132};
struct EventDescendants {
    std::array<EventCallbackCost, 8> targets{};
    uint64_t elapsed = 0, children = 0;
    unsigned eligible = 0, measured = 0, child_calls = 0;
};

void add_descendant_targets(EventDescendants &totals, const EventDescendants &sample)
{
    for (const auto &target : sample.targets) {
        if (!target.calls)
            continue;
        for (auto &entry : totals.targets) {
            if (entry.calls && entry.target != target.target)
                continue;
            entry.target = target.target;
            entry.total += target.total;
            entry.calls += target.calls;
            break;
        }
    }
}

std::array<EventDescendants, descendant_event_ids.size()> descendant_window;
struct DescendantScope {
    EventDescendants work;
    uint32_t frame = 0;
    bool active = false, inside_child = false;
} descendant_scope;
uint32_t descendant_sample_rng = 0x6c617365u;
unsigned descendant_crossings;
uint32_t descendant_gate_frame;
bool descendant_gate_active;

bool in_descendant_scope()
{
    return vita_perf_main && descendant_scope.active && descendant_scope.frame == trace_frame_generation;
}

void trace_event_descendants(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t frame = trace_frame_generation;
    if (!event_descendants_selected || !vita_perf_main ||
            (descendant_gate_active && descendant_gate_frame == frame) ||
            !gm_valid(sp, 12) || rd32(sp) != 0x00562f74u) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const auto event = std::find(descendant_event_ids.begin(), descendant_event_ids.end(), rd32(sp + 8));
    if (event == descendant_event_ids.end()) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    auto &bucket = descendant_window[event - descendant_event_ids.begin()];
    ++bucket.eligible;
    descendant_gate_active = true;
    descendant_gate_frame = frame;
    // Sample independently of event and subscriber order.
    descendant_sample_rng ^= descendant_sample_rng << 13;
    descendant_sample_rng ^= descendant_sample_rng >> 17;
    descendant_sample_rng ^= descendant_sample_rng << 5;
    if (descendant_sample_rng & 3u) {
        recomp_base_ptrs[index](cpu);
        if (descendant_gate_frame == frame)
            descendant_gate_active = false;
        return;
    }

    descendant_scope = {};
    descendant_scope.frame = frame;
    descendant_scope.active = true;
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const uint64_t elapsed = sceKernelGetSystemTimeWide() - start;
    if (descendant_scope.frame == frame)
        descendant_scope.active = false;
    if (descendant_gate_frame == frame)
        descendant_gate_active = false;
    if (frame != trace_frame_generation) {
        ++descendant_crossings;
        return;
    }

    const auto &work = descendant_scope.work;
    bucket.elapsed += elapsed;
    bucket.children += work.children;
    ++bucket.measured;
    bucket.child_calls += work.child_calls;
    add_descendant_targets(bucket, work);
}

struct FocusedLeafSite {
    uint32_t target, caller, other_caller;
};
constexpr std::array focused_leaf_sites{
    FocusedLeafSite{0x0054fe20u, 0x0055024fu, 0},
    FocusedLeafSite{0x0054fd40u, 0x00550287u, 0x005503ecu},
    FocusedLeafSite{0x0054fad0u, 0x005502beu, 0},
    FocusedLeafSite{0x0054f940u, 0x0055035eu, 0x00550381u},
};

// Separate the trajectory/proximity sample from the remaining event-2 call sites.
// Both return PCs are listed where the subscriber calls the same guest routine twice.
constexpr std::array cadence_event_sites{
    focused_leaf_sites[0],
    focused_leaf_sites[2],
    focused_leaf_sites[1],
    focused_leaf_sites[3],
    FocusedLeafSite{0x00550100u, 0x00550494u, 0},
    FocusedLeafSite{0x00550140u, 0x00550488u, 0},
    FocusedLeafSite{0x00507ce0u, 0x00550451u, 0x00550464u},
    FocusedLeafSite{0x0054f680u, 0x0055041fu, 0},
    FocusedLeafSite{0x00547ed0u, 0x00550248u, 0},
};
static_assert(cadence_event_sites.size() == cadence_leaf_count);

struct FocusedLeafWork {
    std::array<VitaPerfMetric, focused_leaf_sites.size()> time{};
    std::array<unsigned, focused_leaf_sites.size()> calls{};
    unsigned parents = 0;
};

void accumulate_focused_leaf_work(FocusedLeafWork &result, const FocusedLeafWork &sample)
{
    for (unsigned slot = 0; slot < focused_leaf_sites.size(); ++slot) {
        result.time[slot].total += sample.time[slot].total;
        result.time[slot].maximum = std::max(result.time[slot].maximum, sample.time[slot].maximum);
        result.calls[slot] += sample.calls[slot];
    }
    result.parents += sample.parents;
}

constexpr unsigned object_tail_slot = 2;
constexpr std::array object_call_sites{0x0054fe4eu, 0x0054ff66u, 0x00550040u, 0x005500c2u};

struct FocusedObjectCall {
    std::array<EventCallbackCost, 4> targets{};
    VitaPerfMetric time{};
    unsigned entered = 0, returned = 0;
};

struct FocusedObjectWork {
    std::array<EventCallbackCost, 8> final_targets{};
    std::array<FocusedObjectCall, object_call_sites.size()> calls{};
    unsigned entered = 0, returned = 0;
};

struct FocusedDescendantFrame {
    EventDescendants totals;
    EventDescendants largest;
    FocusedLeafWork leaf;
    FocusedObjectWork object;
};

FocusedDescendantFrame focused_descendant_frame, focused_descendant_peak;
EventDescendants focused_descendant_window;
unsigned focused_descendant_crossings;
unsigned focused_leaf_hooks;
thread_local unsigned focused_leaf_depth;
thread_local uint32_t focused_leaf_generation;
bool focused_leaf_enabled;
FocusedLeafWork focused_leaf_parent, focused_leaf_descendant;
bool sample_focused_objects;
thread_local uint32_t object_scope_frame, object_dispatch_frame;
thread_local bool object_scope_active, object_dispatch_active;
thread_local bool object_tail_seen;
thread_local uint32_t object_tail_target;
VitaPerfMetric focused_object_window;
unsigned focused_object_window_calls;

void trace_focused_leaf_parent(X86 *cpu, uint32_t index)
{
    if (!focused_leaf_enabled || !in_descendant_scope()) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const auto frame = trace_frame_generation;
    if (focused_leaf_generation != frame) {
        focused_leaf_generation = frame;
        focused_leaf_depth = 0;
    }
    const uint32_t sp = cpu->r[R_ESP];
    const bool direct = !focused_leaf_depth && descendant_scope.inside_child &&
        gm_valid(sp, 12) && rd32(sp) == 0x00562f74u && rd32(sp + 8u) == 2u;
    if (!direct && !focused_leaf_depth) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    if (direct)
        focused_leaf_parent = {};
    ++focused_leaf_depth;
    recomp_base_ptrs[index](cpu);
    if (frame == focused_leaf_generation)
        --focused_leaf_depth;
    if (direct && frame == trace_frame_generation && cpu->eip == 0x00562f74u) {
        focused_leaf_parent.parents = 1;
        accumulate_focused_leaf_work(focused_leaf_descendant, focused_leaf_parent);
    }
}

template<unsigned slot>
void trace_focused_leaf_child(X86 *cpu, uint32_t index)
{
    constexpr auto site = focused_leaf_sites[slot];
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t caller = focused_leaf_enabled && focused_leaf_depth == 1 &&
        focused_leaf_generation == trace_frame_generation &&
        in_descendant_scope() && gm_valid(sp, 4) ? rd32(sp) : 0;
    if (!caller || (caller != site.caller && caller != site.other_caller)) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const auto frame = trace_frame_generation;
    const bool object = slot == 0 && sample_focused_objects;
    if (object && object_scope_active && object_scope_frame == frame) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    if (object) {
        object_scope_frame = frame;
        object_scope_active = true;
        if (vita_focus_object_calls)
            ++focused_descendant_frame.object.entered;
    }
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    if (object && object_scope_frame == frame)
        object_scope_active = false;
    if (frame == trace_frame_generation && cpu->eip == caller) {
        const uint64_t elapsed = sceKernelGetSystemTimeWide() - start;
        focused_leaf_parent.time[slot].add(elapsed);
        ++focused_leaf_parent.calls[slot];
        if (object) {
            focused_object_window.add(elapsed);
            ++focused_object_window_calls;
            if (vita_focus_object_calls)
                ++focused_descendant_frame.object.returned;
        }
    }
}

bool sample_cadence_object_frame(uint32_t generation)
{
    return (generation & 3u) == cadence_object_phase;
}

template<bool event_callback>
void trace_cadence_object(X86 *cpu, uint32_t index)
{
    if (!vita_perf_main) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    constexpr uint32_t return_pc = event_callback ? 0x00562f74u : 0x0055024fu;
    constexpr uint32_t stack_bytes = event_callback ? 12u : 4u;
    static thread_local bool active;
    static thread_local uint32_t active_generation;
    const uint32_t generation = trace_frame_generation;
    const uint32_t sp = cpu->r[R_ESP];
    if (!sample_cadence_object_frame(generation) ||
            (active && active_generation == generation) || !gm_valid(sp, stack_bytes) ||
            rd32(sp) != return_pc || (event_callback && rd32(sp + 8u) != 2u)) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    active = true;
    active_generation = generation;
    if constexpr (event_callback) {
        cadence_event_scope = {};
        cadence_event_scope.generation = generation;
        cadence_event_scope.active = true;
    }
    const auto exchanges = frame_work.exchanges;
    const auto started = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const auto elapsed = sceKernelGetSystemTimeWide() - started;
    if constexpr (event_callback) {
        if (cadence_event_scope.generation == generation)
            cadence_event_scope.active = false;
    }
    if (active_generation == generation)
        active = false;
    if (generation != trace_frame_generation || exchanges != frame_work.exchanges ||
            cpu->eip != return_pc || (event_callback && cadence_event_scope.invalid_child)) {
        ++trace_window.cadence_object_rejected;
        return;
    }
    frame_work.cadence_object_us += elapsed;
    ++frame_work.cadence_object_calls;
    if constexpr (event_callback) {
        frame_work.cadence_event_child_us += cadence_event_scope.child_us;
        frame_work.cadence_event_child_calls += cadence_event_scope.child_calls;
        if (cadence_event_leaf_hooks) {
            for (unsigned i = 0; i < cadence_event_scope.leaves.size(); ++i) {
                frame_work.cadence_event_leaves[i].us += cadence_event_scope.leaves[i].us;
                frame_work.cadence_event_leaves[i].calls += cadence_event_scope.leaves[i].calls;
            }
        }
    }
}

void trace_cadence_event_child(X86 *cpu, uint32_t index)
{
    constexpr uint32_t return_pc = 0x00562f74u;
    const uint32_t sp = cpu->r[R_ESP];
    auto &scope = cadence_event_scope;
    if (!vita_perf_main || !scope.active || scope.inside_child ||
            scope.generation != trace_frame_generation || !gm_valid(sp, 12) ||
            rd32(sp) != return_pc || rd32(sp + 8u) != 2u) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    const auto generation = scope.generation;
    scope.inside_child = true;
    const auto started = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const auto elapsed = sceKernelGetSystemTimeWide() - started;
    if (scope.generation == generation)
        scope.inside_child = false;
    if (scope.generation == generation && generation == trace_frame_generation) {
        if (cpu->eip == return_pc) {
            scope.child_us += elapsed;
            ++scope.child_calls;
        } else {
            scope.invalid_child = true;
        }
    }
}

template<unsigned slot>
void trace_cadence_event_leaf(X86 *cpu, uint32_t index)
{
    constexpr auto site = cadence_event_sites[slot];
    const uint32_t sp = cpu->r[R_ESP];
    auto &scope = cadence_event_scope;
    const uint32_t caller = vita_perf_main && scope.active && scope.inside_child && !scope.inside_leaf &&
        scope.generation == trace_frame_generation && gm_valid(sp, 4) ? rd32(sp) : 0;
    if (!caller || (caller != site.caller && caller != site.other_caller)) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    const auto generation = scope.generation;
    scope.inside_leaf = true;
    const auto started = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const auto elapsed = sceKernelGetSystemTimeWide() - started;
    if (scope.generation == generation)
        scope.inside_leaf = false;
    if (scope.generation == generation && generation == trace_frame_generation) {
        if (cpu->eip == caller) {
            scope.leaves[slot].us += elapsed;
            ++scope.leaves[slot].calls;
        } else {
            scope.invalid_child = true;
        }
    }
}

void trace_focused_descendants(X86 *cpu, uint32_t index)
{
    const auto *root = current_event_trace();
    const auto sp = cpu->r[R_ESP];
    if (!root || root->cost.event != 2 || root->fanout_depth != 1 ||
            in_descendant_scope() || !gm_valid(sp, 4) || rd32(sp) != 0x00562f74u) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    ++focused_descendant_window.eligible;
    if (!focused_descendants_selected) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    const auto frame = trace_frame_generation;
    if (focused_leaf_enabled)
        focused_leaf_descendant = {};
    descendant_scope = {};
    descendant_scope.frame = frame;
    descendant_scope.active = true;
    const auto start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    if (descendant_scope.frame == frame)
        descendant_scope.active = false;
    if (frame != trace_frame_generation) {
        ++focused_descendant_crossings;
        return;
    }

    if (focused_leaf_enabled)
        accumulate_focused_leaf_work(focused_descendant_frame.leaf, focused_leaf_descendant);
    auto &work = descendant_scope.work;
    work.elapsed = sceKernelGetSystemTimeWide() - start;
    auto &totals = focused_descendant_frame.totals;
    totals.elapsed += work.elapsed;
    totals.children += work.children;
    totals.child_calls += work.child_calls;
    ++totals.measured;
    if (focused_descendants_continuous)
        add_descendant_targets(totals, work);
    if (work.elapsed > focused_descendant_frame.largest.elapsed)
        focused_descendant_frame.largest = work;
}

void report_focused_descendants(FILE *log)
{
    const auto &window = focused_descendant_window;
    const auto &peak = focused_descendant_peak;
    fprintf(log, " focus_desc_on=%d focus_desc_calls=%u focus_desc_measured=%u"
        " focus_desc_us=%llu focus_desc_children_us=%llu focus_desc_crossings=%u"
        " peak_desc_us=%llu peak_desc_children_us=%llu peak_desc_parents=%u"
        " peak_desc_max_us=%llu peak_desc_max_children_us=%llu peak_desc_max_children=%u",
        focused_descendants_selected, window.eligible, window.measured,
        (unsigned long long)window.elapsed, (unsigned long long)window.children, focused_descendant_crossings,
        (unsigned long long)peak.totals.elapsed, (unsigned long long)peak.totals.children, peak.totals.measured,
        (unsigned long long)peak.largest.elapsed, (unsigned long long)peak.largest.children, peak.largest.child_calls);
    for (const auto &entry : peak.largest.targets) {
        if (entry.calls)
            fprintf(log, " peak_desc_max_child_%08x=%llu,%u", entry.target,
                (unsigned long long)entry.total, entry.calls);
    }
    if (focused_descendants_continuous) {
        fprintf(log, " peak_desc_child_calls=%u", peak.totals.child_calls);
        for (const auto &entry : peak.totals.targets) {
            if (entry.calls)
                fprintf(log, " peak_desc_child_%08x=%llu,%u", entry.target,
                    (unsigned long long)entry.total, entry.calls);
        }
    }
    if (focused_leaf_hooks) {
        fprintf(log, " focus_leaf_hooks=%x peak_leaf_parents=%u",
            focused_leaf_hooks, peak.leaf.parents);
        for (unsigned i = 0; i < focused_leaf_sites.size(); ++i) {
            if (peak.leaf.calls[i])
                fprintf(log, " peak_leaf_%08x=%llu,%llu,%u", focused_leaf_sites[i].target,
                    (unsigned long long)peak.leaf.time[i].total, (unsigned long long)peak.leaf.time[i].maximum,
                    peak.leaf.calls[i]);
        }
    }
    if (sample_focused_objects) {
        const auto &object = peak.object;
        fprintf(log, " focus_object_on=%d object_window_us=%llu object_window_calls=%u"
            " peak_object_parents=%u,%u", vita_focus_object_calls,
            (unsigned long long)focused_object_window.total, focused_object_window_calls,
            object.entered, object.returned);
        for (unsigned slot = 0; slot < object_call_sites.size(); ++slot) {
            const auto &call = object.calls[slot];
            if (!call.entered)
                continue;
            const uint32_t pc = object_call_sites[slot];
            fprintf(log, " peak_object_%08x=%llu,%llu,%u,%u", pc,
                (unsigned long long)call.time.total, (unsigned long long)call.time.maximum,
                call.entered, call.returned);
            for (const auto &target : call.targets) {
                if (target.calls)
                    fprintf(log, " peak_object_%08x_%08x=%llu,%u", pc, target.target,
                        (unsigned long long)target.total, target.calls);
            }
        }
        for (const auto &target : object.final_targets) {
            if (target.calls)
                fprintf(log, " peak_object_tail_%08x=%llu,%u", target.target,
                    (unsigned long long)target.total, target.calls);
        }
        focused_object_window = {};
        focused_object_window_calls = 0;
        __atomic_fetch_xor(&vita_focus_object_calls, 1, __ATOMIC_RELAXED);
    }
    focused_descendant_peak = {};
    focused_descendant_window = {};
    focused_descendant_crossings = 0;
    focused_descendants_selected = focused_descendants_continuous || !focused_descendants_selected;
}

void report_event_descendants(FILE *log)
{
    fprintf(log, " event_descendants=%d descendant_crossings=%u",
        event_descendants_selected, descendant_crossings);
    for (size_t i = 0; i < descendant_window.size(); ++i) {
        const auto &bucket = descendant_window[i];
        if (!bucket.eligible)
            continue;
        fprintf(log, " descendant_%u=%llu,%llu,%u,%u,%u", descendant_event_ids[i],
            (unsigned long long)bucket.elapsed, (unsigned long long)bucket.children,
            bucket.eligible, bucket.measured, bucket.child_calls);
        for (const auto &target : bucket.targets) {
            if (target.calls) {
                fprintf(log, " descendant_cb_%u_%08x=%llu,%u", descendant_event_ids[i],
                    target.target, (unsigned long long)target.total, target.calls);
            }
        }
    }
    descendant_window = {};
    descendant_crossings = 0;
}

uint64_t previous_worker_clocks = 0;
int32_t previous_worker_uid = -1;

struct SpriteLayout {
    unsigned spans = 0;
    unsigned wide = 0, maximum = 0;
    unsigned length[4]{};
    uint64_t indices = 0, wide_indices = 0;
    unsigned samples = 0, unobserved = 0;
    unsigned read = 0, overwrite = 0, palette = 0;
    uint64_t shortest_dependency = 0;
    uint32_t sample_base = 0, sample_count = 0;
    uint64_t sample_start = 0;
} sprite_layout;

struct EntityProjectionSample {
    uint32_t calls = 0;
    uint32_t samples = 0;
    uint64_t us = 0;
};
std::array<EntityProjectionSample, VITA_ENTITY_ROUTE_COUNT> entity_projection{};
uint32_t entity_projection_sequence = 0x85ebca6bu;
bool alternate_entity_projection;
bool alternate_entity_keyed_span;
bool trace_entity_keyed_enabled;
unsigned entity_keyed_calls;
uint64_t entity_keyed_work;

void trace_entity_keyed_render(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (vita_perf_main && gm_valid(sp, 28) && rd32(sp) == 0x004f6c98u) {
        ++entity_keyed_calls;
        entity_keyed_work += uint64_t(rd32(sp + 20u)) * rd32(sp + 24u);
    }
    recomp_base_ptrs[index](cpu);
}

struct SpriteWorkBucket {
    uint32_t batches = 0;
    uint32_t rows = 0;
    uint64_t indices = 0;
};
constexpr std::array<unsigned, 5> sprite_work_boundaries{8, 16, 32, 64, 224};
using SpriteWorkDistribution = std::array<SpriteWorkBucket, sprite_work_boundaries.size() + 1>;
std::array<SpriteWorkDistribution, vita_sprite_work_paths> sprite_work{};

struct MatchCall {
    VitaPerfMetric time;
    uint32_t guest_pc = 0;
    uint32_t target = 0;
    bool mixed = false;
    unsigned calls = 0;
};
std::array<MatchCall, match_site_limits.back()> match_calls;
VitaPerfMetric match_draw_clock_cost;

bool overlaps_sprite_sample(uint32_t base, uint32_t count)
{
    const auto &s = sprite_layout;
    // The caller already checked both complete ranges against the guest arena.
    return s.sample_start && base < s.sample_base + s.sample_count &&
        s.sample_base < base + count;
}

void finish_sprite_sample(unsigned &category)
{
    auto &s = sprite_layout;
    const uint64_t elapsed = sceKernelGetSystemTimeWide() - s.sample_start;
    if (s.read + s.overwrite + s.palette == 0 || elapsed < s.shortest_dependency)
        s.shortest_dependency = elapsed;
    ++category;
    s.sample_start = 0;
}

template<bool simulation>
void trace_match_stage(X86 *cpu, uint32_t index)
{
    vita_hang::Scope hang(simulation ? vita_hang::Phase::simulation : vita_hang::Phase::draw);
    const bool measure_clock = !simulation && vita_match_call_trace && vita_perf_main;
    SceKernelThreadInfo before{};
    before.size = sizeof(before);
    const uint64_t clock_begin = measure_clock ? sceKernelGetSystemTimeWide() : 0;
    const SceUID uid = measure_clock ? sceKernelGetThreadId() : -1;
    const int before_result = measure_clock ? sceKernelGetThreadInfo(uid, &before) : -1;
    const uint64_t start = vita_perf_main ? sceKernelGetSystemTimeWide() : 0;
    const unsigned parent = start ? cpu_gap.advance(start, simulation ? gap_sim : gap_draw) : gap_other;
    recomp_base_ptrs[index](cpu);
    if (!start)
        return;
    const uint64_t end = sceKernelGetSystemTimeWide();
    cpu_gap.advance(end, parent);
    const uint64_t elapsed = end - start;
    if constexpr (simulation) {
        ++frame_work.sim_calls;
        frame_work.sim += elapsed;
    } else {
        ++frame_work.draw_calls;
        frame_work.draw += elapsed;
        if (measure_clock && elapsed > frame_work.longest_draw) {
            SceKernelThreadInfo after{};
            after.size = sizeof(after);
            const int result = sceKernelGetThreadInfo(uid, &after);
            frame_work.longest_draw = elapsed;
            frame_work.longest_draw_clock_rc = before_result != 0 ? before_result : result;
            frame_work.longest_draw_run = before_result == 0 && result == 0
                ? after.runClocks - before.runClocks : 0;
            match_draw_clock_cost.add(start - clock_begin + sceKernelGetSystemTimeWide() - end);
        }
    }
}

void trace_tick_search(X86 *cpu, uint32_t index)
{
    const auto sp = cpu->r[R_ESP];
    const uint32_t caller = vita_perf_main && gm_valid(sp, 4) ? rd32(sp) : 0;
    if (caller != 0x00529b5cu && caller != 0x005299a4u) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const auto frame = trace_frame_generation;
    const auto exchanges = frame_work.exchanges;
    const auto column = __atomic_load_n(&vita_search_column_iterations, __ATOMIC_RELAXED);
    const auto room = __atomic_load_n(&vita_search_room_iterations, __ATOMIC_RELAXED);
    const auto uniform = __atomic_load_n(&vita_search_column_uniform_iterations, __ATOMIC_RELAXED);
    const auto strip = __atomic_load_n(&vita_search_column_strip_iterations, __ATOMIC_RELAXED);
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const uint64_t elapsed = sceKernelGetSystemTimeWide() - start;
    if (trace_frame_generation != frame)
        return;
    const unsigned site = caller == 0x00529b5cu ? 0 : 1;
    ++frame_work.tick_search_calls[site];
    frame_work.tick_search_total[site] += elapsed;
    auto &peak = frame_work.longest_tick_search;
    if (elapsed > peak.elapsed) {
        peak.elapsed = elapsed;
        peak.column = __atomic_load_n(&vita_search_column_iterations, __ATOMIC_RELAXED) - column;
        peak.room = __atomic_load_n(&vita_search_room_iterations, __ATOMIC_RELAXED) - room;
        peak.uniform = __atomic_load_n(&vita_search_column_uniform_iterations, __ATOMIC_RELAXED) - uniform;
        peak.strip = __atomic_load_n(&vita_search_column_strip_iterations, __ATOMIC_RELAXED) - strip;
        peak.comparable = exchanges == frame_work.exchanges;
    }
}

void trace_terrain_call(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_perf_main || terrain_call_active || !gm_valid(sp, 24) ||
            rd32(sp) != 0x0053f66cu || rd32(sp + 16u) != 24 || rd32(sp + 20u) != 29) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const uint32_t state = rd32(sp + 4u);
    if (!gm_valid(state, 0x77c4u) ||
            rd32(state + 0x5e0u) != 696 || rd32(state + 0x77c0u) != 1920) {
        recomp_base_ptrs[index](cpu);
        return;
    }

    const auto generation = trace_frame_generation;
    const auto exchanges = frame_work.exchanges;
    const unsigned id = terrain_call_sequence;
    const bool optimized = id & 1u;
    const auto column = __atomic_load_n(&vita_search_column_iterations, __ATOMIC_RELAXED);
    const auto room = __atomic_load_n(&vita_search_room_iterations, __ATOMIC_RELAXED);
    const auto merged = __atomic_load_n(&vita_search_column_poll_iterations, __ATOMIC_RELAXED);
    const auto boundaries = __atomic_load_n(&vita_search_room_boundary_groups, __ATOMIC_RELAXED);
    const auto previous_column = __atomic_load_n(&vita_search_column_poll_slice, __ATOMIC_RELAXED);
    const auto previous_room = __atomic_load_n(&vita_search_room_span, __ATOMIC_RELAXED);
    const uint32_t pick_before = __atomic_load_n(&vita_search_pick_skipped, __ATOMIC_RELAXED);
    const uint32_t exclusion_before = __atomic_load_n(&vita_search_exclusion_skipped, __ATOMIC_RELAXED);
    const int previous_pick = vita_search_pick_bytes;
    vita_hang::Scope hang(vita_hang::Phase::terrain);
    terrain_call_active = true;
    if (terrain_pick_ab)
        vita_search_pick_bytes = terrain_pick_fixed || optimized;
    const bool grouped_masks = terrain_pick_ab || optimized;
    __atomic_store_n(&vita_search_column_poll_slice, grouped_masks ? 2 : 0, __ATOMIC_RELAXED);
    __atomic_store_n(&vita_search_room_span, grouped_masks ? 3 : 1, __ATOMIC_RELAXED);
    if (vita_terrain_phase_capture)
        terrain_phase_trace = {cpu};
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const uint64_t end = sceKernelGetSystemTimeWide();
    const uint64_t elapsed = end - start;
    __atomic_store_n(&vita_search_column_poll_slice, previous_column, __ATOMIC_RELAXED);
    __atomic_store_n(&vita_search_room_span, previous_room, __ATOMIC_RELAXED);
    vita_search_pick_bytes = previous_pick;
    terrain_call_active = false;

    TerrainCallSample sample{elapsed, id, 0, 0, 0, 0, cpu->r[R_EAX],
        generation == trace_frame_generation && exchanges == frame_work.exchanges &&
            cpu->eip == 0x0053f66cu};
    if (vita_terrain_phase_capture) {
        const auto &cuts = terrain_phase_trace.cuts;
        const unsigned count = terrain_phase_trace.next;
        if (sample.complete && terrain_phase_trace.cpu == cpu && count >= 3 &&
                start <= cuts[0] && std::is_sorted(cuts.begin(), cuts.begin() + count) && cuts[count - 1] <= end) {
            sample.phase_us = {cuts[0] - start, cuts[1] - cuts[0], cuts[2] - cuts[1], end - cuts[2]};
            sample.tail_cuts = count - 3;
            for (unsigned cut = 3; cut < count; ++cut)
                sample.tail_us[cut - 3] = cuts[cut] - cuts[cut - 1];
            sample.tail_us[sample.tail_cuts] = end - cuts[count - 1];
            sample.tail_calls = terrain_phase_trace.tail_calls;
        }
        terrain_phase_trace = {};
    }
    if (sample.complete) {
        sample.pick_skipped = __atomic_load_n(&vita_search_pick_skipped, __ATOMIC_RELAXED) - pick_before;
        sample.exclusion_skipped =
            __atomic_load_n(&vita_search_exclusion_skipped, __ATOMIC_RELAXED) - exclusion_before;
        sample.column = __atomic_load_n(&vita_search_column_iterations, __ATOMIC_RELAXED) - column;
        sample.room = __atomic_load_n(&vita_search_room_iterations, __ATOMIC_RELAXED) - room;
        sample.merged = __atomic_load_n(&vita_search_column_poll_iterations, __ATOMIC_RELAXED) - merged;
        sample.boundaries = __atomic_load_n(&vita_search_room_boundary_groups, __ATOMIC_RELAXED) - boundaries;
        if (sample.column < 100000u || sample.room < 100000u)
            return; // Keep this arm for the next full scan.
        ++terrain_call_sequence;
    }
    const auto slot = terrain_call_count++;
    if (slot >= terrain_calls.size())
        return;
    terrain_calls[slot] = sample;
}

// Clip the completed ownership spans to this invocation, including spans that
// started before it. Unknown or evicted ownership is explicitly censored.
template<typename Sample>
void measure_tick_worker(Sample &sample, uint64_t start, uint64_t end)
{
    const auto &timeline = worker_timeline;
    sample.worker_valid = start >= timeline.discarded_until;
    uint64_t covered = start;
    const auto first = (timeline.next + timeline.slices.size() - timeline.size) %
        timeline.slices.size();
    for (unsigned i = 0; i < timeline.size; ++i) {
        const auto &slice = timeline.slices[(first + i) % timeline.slices.size()];
        const auto left = std::max({start, slice.start, covered});
        const auto right = std::min(end, slice.end);
        if (left >= right)
            continue;
        if (slice.uid < 0)
            sample.worker_valid = false;
        else {
            sample.worker += right - left;
            covered = right;
        }
    }
}

void trace_update_run_clock(X86 *cpu, uint32_t index);

template<unsigned slot, uint32_t return_pc>
void trace_tick_child(X86 *cpu, uint32_t index)
{
    const auto dispatch = [cpu, index] {
        if constexpr (slot == 2) {
            if (vita_update_clock_trace_enabled) {
                trace_update_run_clock(cpu, index);
                return;
            }
        }
        recomp_base_ptrs[index](cpu);
    };
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_perf_main || !tick_batch_active || !gm_valid(sp, 4) || rd32(sp) != return_pc) {
        dispatch();
        return;
    }
    const uint64_t start = sceKernelGetSystemTimeWide();
    dispatch();
    tick_batch_sample.child_us[slot] += sceKernelGetSystemTimeWide() - start;
    ++tick_batch_sample.child_calls[slot];
}

void trace_tick_batch(X86 *cpu, uint32_t index)
{
    const auto sp = cpu->r[R_ESP];
    const uint32_t caller = trace_tick_batch_enabled && vita_perf_main && gm_valid(sp, 4) ? rd32(sp) : 0;
    if (tick_batch_active || (caller != 0x00529b5cu && caller != 0x005299a4u)) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const uint32_t debt = cpu->r[R_ECX] + 0xb8u;
    const auto read_debt = [debt] {
        return (uint64_t(rd32(debt + 4)) << 32) | rd32(debt);
    };
    auto &sample = tick_batch_sample;
    sample = {};
    sample.caller = caller;
    sample.debt_valid = gm_valid(debt, 8);
    if (sample.debt_valid)
        sample.debt_in = read_debt();
    const auto generation = trace_frame_generation;
    tick_batch_active = true;
    const uint64_t start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    const uint64_t end = sceKernelGetSystemTimeWide();
    tick_batch_active = false;
    if (generation != trace_frame_generation) {
        ++frame_work.tick_batch_crossed;
        return;
    }
    sample.elapsed = end - start;
    sample.result = uint8_t(cpu->r[R_EAX]);
    if (sample.debt_valid)
        sample.debt_out = read_debt();
    measure_tick_worker(sample, start, end);
    const auto slot = frame_work.tick_batch_count++;
    frame_work.tick_batch_total += sample.elapsed;
    if (slot < frame_work.tick_batch.size())
        frame_work.tick_batch[slot] = sample;
}

void record_tile_draw(const X86 *cpu)
{
    auto &list = tile_draw_lists[current_tile_list];
    if (!list.complete)
        return;
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t source = cpu->r[R_ESI];
    if (list.count == list.draws.size() || sp < GUEST_NULL_LIMIT || !gm_valid(sp, 32) ||
            rd32(sp) != 0x0056a7c4u || source < GUEST_NULL_LIMIT || !gm_valid(source, 8)) {
        list.complete = false;
        return;
    }
    const TileDraw draw{
        rd32(0x0079d6d4u), source, rd32(source + 4u),
        rd32(sp + 4u), rd32(sp + 8u), rd32(sp + 12u), rd32(sp + 16u),
        rd32(sp + 20u), rd32(sp + 24u), rd32(sp + 28u)
    };
    if (!draw.renderer || !draw.backing || !draw.width || !draw.height ||
            uint64_t(draw.width) * draw.height > GUEST_SIZE) {
        list.complete = false;
        return;
    }
    list.draws[list.count++] = draw;
}

template<CpuGapPhase phase, CpuGapPhase parent_phase = gap_phase_count>
void trace_guest_frame_phase(X86 *cpu, uint32_t index)
{
    if (!trace_cpu_gap || !vita_perf_main ||
            (parent_phase != gap_phase_count && cpu_gap.phase != parent_phase)) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const unsigned parent = cpu_gap.advance(sceKernelGetSystemTimeWide(), phase);
    if constexpr (phase == gap_projection_tiles)
        projection_tile_renderer.observe();
    if constexpr (phase == gap_entity_repeat)
        ++cpu_gap.repeat.entries;
    if constexpr (phase == gap_entity_repeat_blit) {
        ++cpu_gap.repeat.blits;
        projection_repeat_renderer.observe();
    }
    if constexpr (phase == gap_projection_tile_blit) {
        if (trace_tile_reuse)
            record_tile_draw(cpu);
    }
    recomp_base_ptrs[index](cpu);
    cpu_gap.advance(sceKernelGetSystemTimeWide(), parent);
}

void trace_repeat_or_tile_blit(X86 *cpu, uint32_t index)
{
    // The same adapter is used by the terrain tiles and the repeated entity.
    if (vita_perf_main && cpu_gap.phase == gap_entity_repeat) {
        const uint32_t sp = cpu->r[R_ESP];
        if (sp >= GUEST_NULL_LIMIT && gm_valid(sp, 28) && rd32(sp) == 0x0056a7c4u) {
            // The caller passes the clipped bounds in the fifth and sixth stack arguments.
            const int32_t width = static_cast<int32_t>(rd32(sp + 20u));
            const int32_t height = static_cast<int32_t>(rd32(sp + 24u));
            if (width > 0 && height > 0) {
                ++cpu_gap.repeat.rectangles;
                cpu_gap.repeat.rows += static_cast<uint32_t>(height);
                cpu_gap.repeat.pixels += uint64_t(width) * static_cast<uint32_t>(height);
            }
            trace_guest_frame_phase<gap_entity_repeat_blit, gap_entity_repeat>(cpu, index);
            return;
        }
    }
    trace_guest_frame_phase<gap_projection_tile_blit, gap_projection_tiles>(cpu, index);
}

#ifdef VITA_PROJECTION_RASTER_PROBE
void trace_projection_sprite(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (trace_cpu_gap && vita_perf_main &&
            (cpu_gap.phase == gap_projection_tile_blit || cpu_gap.phase == gap_entity_repeat_blit) &&
            sp >= GUEST_NULL_LIMIT && gm_valid(sp, 4) && rd32(sp) == 0x00403cacu) {
        const bool is_tile = cpu_gap.phase == gap_projection_tile_blit;
        const unsigned parent = cpu_gap.advance(sceKernelGetSystemTimeWide(),
            is_tile ? gap_tile_sprite_setup : gap_repeat_sprite_setup);
        cpu_gap.sprite_frame_pointer = sp - 4u; // 005a2790 saves EBP before setting its frame pointer.
        recomp_base_ptrs[index](cpu);
        // An exit from the row loop that bypasses its normal boundary leaves an incomplete split.
        if (cpu_gap.phase == gap_tile_sprite_rows || cpu_gap.phase == gap_repeat_sprite_rows)
            cpu_gap.valid = false;
        cpu_gap.sprite_frame_pointer = 0;
        cpu_gap.advance(sceKernelGetSystemTimeWide(), parent);
        return;
    }
    recomp_base_ptrs[index](cpu);
}
#endif

template<VitaPerfPhase phase>
void measure_guest_routine(X86 *cpu, uint32_t index)
{
    if constexpr (phase == VitaPerfPhase::palette) {
        if (vita_probe_indexed_present && vita_perf_main)
            vita_capture_indexed_input(*cpu);
    }
    VitaPerfScope measurement(phase);
    recomp_base_ptrs[index](cpu);
}

void trace_projection_sort(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_perf_main || !gm_valid(sp, 20) || rd32(sp) != 0x00542377u ||
            rd32(sp + 12) != 4 || rd32(sp + 16) != 0x00542330u) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    const uint32_t elements = rd32(sp + 8);
    const uint64_t start = sceKernelGetSystemTimeWide();
    const auto parent = trace_cpu_gap ? cpu_gap.advance(start, gap_projection_sort) : 0;
    recomp_base_ptrs[index](cpu);
    const uint64_t end = sceKernelGetSystemTimeWide();
    if (trace_cpu_gap)
        cpu_gap.advance(end, parent);
    ++projection_sort.calls;
    projection_sort.time.add(end - start);
    projection_sort_elements += elements;
    projection_sort_max_elements = std::max(projection_sort_max_elements, elements);
}

void trace_update_run_clock(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_perf_main || sp < GUEST_NULL_LIMIT || sp > GUEST_SIZE - 4u ||
            rd32(sp) != match_update_return) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    UpdateRunClock sample;
    const uint64_t query_start = sceKernelGetSystemTimeWide();
    sample.uid = sceKernelGetThreadId();
    sample.clock.begin = vita_trace_run_clock(sample.uid);
    sample.child_us = update_child_us;
    sample.child_calls = update_child_calls;
    sample.start = sceKernelGetSystemTimeWide();
    recomp_base_ptrs[index](cpu);
    sample.end = sceKernelGetSystemTimeWide();
    sample.clock.end = vita_trace_run_clock(sample.uid);
    for (unsigned i = 0; i < update_child_sites; ++i) {
        sample.child_us[i] = update_child_us[i] - sample.child_us[i];
        sample.child_calls[i] = update_child_calls[i] - sample.child_calls[i];
    }
    sample.clock.query_us = sample.start - query_start + sceKernelGetSystemTimeWide() - sample.end;
    completed_update_clock = sample;
}

bool install_perf_hook(uint32_t address, void (*observer)(X86 *, uint32_t))
{
    const int32_t index = recomp_index_of(address);
    if (index < 0 || __atomic_load_n(&recomp_hooked[index], __ATOMIC_ACQUIRE))
        return false;
    __atomic_store_n(&recomp_hook_ptrs[index], observer, __ATOMIC_RELEASE);
    __atomic_store_n(&recomp_hooked[index], 1, __ATOMIC_RELEASE);
    return true;
}

// These two hooks are installed only for the normal play profile when
// telemetry is enabled. The first-update hook is disarmed during gameplay.
VitaRoundCadence natural_round;
int32_t round_start_hook_index = -1;

void rearm_round_start()
{
    __atomic_store_n(&recomp_hooked[round_start_hook_index], 1, __ATOMIC_RELEASE);
}

void trace_round_start(X86 *cpu, uint32_t index)
{
    bool paused = false;
    if (!natural_round.active && vita_controls_match_frame(paused) && !paused) {
        natural_round.begin(sceKernelGetSystemTimeWide());
        __atomic_store_n(&recomp_hooked[index], 0, __ATOMIC_RELEASE);
    }
    recomp_base_ptrs[index](cpu);
}

void trace_round_return(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    const bool from_match_loop = natural_round.active && gm_valid(sp, 4) &&
        rd32(sp) == 0x00572d8du;
    recomp_base_ptrs[index](cpu);
    if (from_match_loop && cpu->r[R_EAX] == 5) {
        natural_round.finish(sceKernelGetSystemTimeWide(), true);
        rearm_round_start();
    }
}

bool install_round_cadence()
{
    round_start_hook_index = recomp_index_of(0x00529f30);
    if (round_start_hook_index < 0 || !install_perf_hook(0x00529f30, &trace_round_start))
        return false;
    if (!install_perf_hook(0x0056ddc0, &trace_round_return)) {
        __atomic_store_n(&recomp_hooked[round_start_hook_index], 0, __ATOMIC_RELEASE);
        return false;
    }
    vita_round_cadence_enabled = true;
    return true;
}

void report_round_cadence(FILE *log, uint64_t now)
{
    const auto window = natural_round.report(now);
    fprintf(log, " round_generation=%u round_begin_us=%llu round_end_us=%llu round_natural=%d"
        " active_window_us=%llu active_frames=%u active_p8_frames=%u active_queued_frames=%u"
        " active_peak_us=%llu active_over100=%u"
        " active_paused_frames=%u round_tail_us=%llu",
        natural_round.generation, (unsigned long long)natural_round.begin_us,
        (unsigned long long)natural_round.end_us, natural_round.natural,
        (unsigned long long)window.duration_us, window.frames, window.p8_frames, window.queued_frames,
        (unsigned long long)window.peak_us, window.over_100ms, window.paused_frames,
        (unsigned long long)natural_round.tail_us);
}

void record_ai_target(AiCallWork &stats, uint32_t target)
{
    if (stats.target == 0)
        stats.target = target;
    else if (target && target != stats.target)
        stats.target = UINT32_MAX;
}

template<typename Dispatch>
void measure_ai_call(size_t slot, uint32_t target, Dispatch dispatch)
{
    const uint32_t turn = ai_worker_turn;
    const uint64_t start = sceKernelGetSystemTimeWide();
    const uint64_t bit = uint64_t{1} << slot;
    const bool outer = turn && !(ai_active_scopes & bit);
    if (outer) {
        ai_active_scopes |= bit;
        ai_scope_start[slot] = start;
        if (slot >= ai_indirect_first)
            ai_scope_target[slot - ai_indirect_first] = target;
    }
    dispatch();
    const uint64_t end = sceKernelGetSystemTimeWide();
    auto &stats = frame_work.ai[slot];
    record_ai_target(stats, target);
    ++stats.calls;
    stats.crossed_turn += turn != ai_worker_turn;
    if (!turn) {
        stats.main += end - start;
    } else if (outer) {
        stats.worker += end - ai_scope_start[slot];
        ai_active_scopes &= ~bit;
    }
}

template<size_t slot>
void trace_ai_call(X86 *cpu, uint32_t index)
{
    constexpr auto site = ai_sites[slot];
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t caller = (ai_worker_turn || vita_perf_main) && gm_valid(sp, 4) ? rd32(sp) : 0;
    auto dispatch = [=] { recomp_base_ptrs[index](cpu); };
    if ((caller >= site.first_return && caller <= site.last_return) ||
            (site.alternate_return && caller == site.alternate_return))
        measure_ai_call(slot, 0, dispatch);
    else
        dispatch();
}

template<size_t first, size_t... slots>
void install_cadence_event_leaves(std::index_sequence<slots...>)
{
    ((cadence_event_leaf_hooks |= static_cast<unsigned>(install_perf_hook(
        cadence_event_sites[first + slots].target, &trace_cadence_event_leaf<first + slots>))
        << (first + slots)), ...);
}

template<size_t... slots>
void install_ai_trace(std::index_sequence<slots...>)
{
    ((ai_hooks |= uint64_t(install_perf_hook(ai_sites[slots].target, &trace_ai_call<slots>)) << slots), ...);
}

// WA 3.8.1's per-record replay flush. Other callers and streams with a
// durability request stay on the original CRT path.
void batch_replay_flush(X86 *cpu, uint32_t index)
{
    constexpr uint32_t replay_return = 0x005703d6;
    constexpr uint64_t flush_interval_us = 250000;
    static uint32_t last_stream;
    static uint64_t last_flush;

    const uint32_t sp = cpu->r[R_ESP];
    if (replay_flush_owner && gm_valid(sp, 8) && rd32(sp) == replay_return) {
        const uint32_t stream = rd32(sp + 4);
        if (stream && gm_valid(stream, 0x20)) {
            const uint32_t flags = rd32(stream + 0x0c);
            const uint32_t cursor = rd32(stream);
            const uint32_t base = rd32(stream + 8);
            const uint32_t capacity = rd32(stream + 0x18);
            const uint64_t now = sceKernelGetSystemTimeWide();
            const bool can_defer = (flags & 0x4027u) == 2 && (flags & 0x108u) &&
                base && capacity && gm_valid(base, capacity) &&
                cursor > base && cursor - base < capacity;
            const bool probing = vita_replay_probe_mode() != VitaReplayProbe::normal;
            const uint64_t age = now - last_flush;
            if (replay_batch_enabled && can_defer && last_stream == stream && age < flush_interval_us) {
                ++replay_flush_deferred;
                cpu->r[R_EAX] = 0;
                cpu->eip = replay_return;
                cpu->r[R_ESP] = sp + 4;
                recomp_return(cpu);
                if (probing)
                    vita_replay_probe_checkpoint(true, cursor - base, cpu->r[R_EAX], age);
                return;
            }
            ++replay_flush_forwarded;
            last_stream = stream;
            last_flush = now;
            const uint32_t previous_stream = active_replay_stream;
            if (vita_write_trace_enabled)
                active_replay_stream = stream;
            const bool queue_active = vita_replay_queue_active();
            if (queue_active)
                vita_replay_set_flush_scope(can_defer);
            recomp_base_ptrs[index](cpu);
            if (queue_active)
                vita_replay_set_flush_scope(false);
            if (vita_replay_probe_mode() == VitaReplayProbe::queued)
                vita_replay_queue_case_flush(cpu->r[R_EAX]);
            active_replay_stream = previous_stream;
            if (probing) {
                const uint32_t end = rd32(stream);
                const uint32_t buffer = rd32(stream + 8);
                if (cpu->r[R_EAX] == 0 && buffer && end >= buffer && end - buffer <= capacity)
                    vita_replay_probe_checkpoint(false, end - buffer, cpu->r[R_EAX], age);
            }
            return;
        }
    }
    recomp_base_ptrs[index](cpu);
}

void record_update_clock_controls()
{
    FILE *log = vita_open_perf_log(VitaPerfLog::update_clocks);
    if (!log)
        return;

    const auto uid = sceKernelGetThreadId();
    const int arm_mhz = scePowerGetArmClockFrequency();
    for (const uint32_t duration : {25000u, 50000u}) {
        for (const bool active : {false, true}) {
            const auto begin = vita_trace_run_clock(uid);
            const uint64_t start = sceKernelGetSystemTimeWide();
            int delay_result = 0;
            if (active) {
                volatile uint32_t value = 1;
                do {
                    for (unsigned i = 0; i < 256; ++i)
                        value = value * 1664525u + 1013904223u;
                } while (sceKernelGetSystemTimeWide() - start < duration);
            } else {
                delay_result = sceKernelDelayThread(duration);
            }
            const uint64_t wall = sceKernelGetSystemTimeWide() - start;
            const auto end = vita_trace_run_clock(uid);
            fprintf(log,
                "update_clock_control uid=%d arm_mhz=%d active=%d target_us=%u wall_us=%llu"
                " begin_rc=%d begin_ticks=%llu end_rc=%d end_ticks=%llu delay_rc=%d\n",
                uid, arm_mhz, active, duration, (unsigned long long)wall,
                begin.result, (unsigned long long)begin.ticks,
                end.result, (unsigned long long)end.ticks, delay_result);
        }
    }
    vita_close_perf_log(VitaPerfLog::update_clocks, log);
}
} // namespace

void vita_trace_ai_worker_turn(uint64_t start)
{
    if (!ai_trace_requested)
        return;
    if (++ai_worker_turn == 0)
        ++ai_worker_turn;
    for (uint64_t active = ai_active_scopes; active; active &= active - 1)
        ai_scope_start[__builtin_ctzll(active)] = start;
}

void vita_trace_ai_worker_yield(uint64_t end)
{
    if (!ai_trace_requested)
        return;
    for (uint64_t active = ai_active_scopes; active; active &= active - 1) {
        const unsigned slot = __builtin_ctzll(active);
        auto &stats = frame_work.ai[slot];
        stats.worker += end - ai_scope_start[slot];
        if (slot >= ai_indirect_first)
            record_ai_target(stats, ai_scope_target[slot - ai_indirect_first]);
    }
}

extern "C" uint64_t vita_object_call_begin(unsigned slot, uint32_t *generation)
{
    if (!vita_perf_main)
        return 0;
    const uint32_t frame = trace_frame_generation;
    if (!in_descendant_scope() || !object_scope_active || object_scope_frame != frame ||
            (object_dispatch_active && object_dispatch_frame == frame))
        return 0;
    *generation = frame;
    object_dispatch_frame = frame;
    object_dispatch_active = true;
    object_tail_seen = false;
    ++focused_descendant_frame.object.calls[slot].entered;
    return sceKernelGetSystemTimeWide();
}

extern "C" void vita_object_tail_target(const X86 *cpu, uint32_t target)
{
    const uint32_t sp = cpu->r[R_ESP];
    if (object_dispatch_active && object_dispatch_frame == trace_frame_generation &&
            !object_tail_seen && gm_valid(sp, 4) && rd32(sp) == 0x00550042u) {
        object_tail_target = target;
        object_tail_seen = true;
    }
}

extern "C" void vita_object_call_end(unsigned slot, uint32_t generation, uint64_t started,
                                      uint32_t target, int returned)
{
    if (object_dispatch_frame == generation)
        object_dispatch_active = false;
    if (generation != trace_frame_generation || !returned)
        return;
    const uint64_t elapsed = sceKernelGetSystemTimeWide() - started;
    auto &call = focused_descendant_frame.object.calls[slot];
    call.time.add(elapsed);
    ++call.returned;
    const auto record = [elapsed](auto &targets, uint32_t pc) {
        for (auto &entry : targets) {
            if (entry.calls && entry.target != pc)
                continue;
            entry.target = pc;
            entry.total += elapsed;
            ++entry.calls;
            break;
        }
    };
    record(call.targets, target);
    if (slot == object_tail_slot && target == 0x0057d230u && object_tail_seen)
        record(focused_descendant_frame.object.final_targets, object_tail_target);
}

extern "C" void vita_trace_ai_dispatch(X86 *cpu, uint32_t target, unsigned slot)
{
    auto dispatch = [=] {
        if (slot == 2) {
            vita_ai_collision_dispatch(cpu, target);
        } else if (target - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && !recomp_frame_watch)
            recomp_shim_call(cpu, target);
        else
            recomp_call(cpu, target);
    };
    if (vita_perf_main || ai_worker_turn)
        measure_ai_call(ai_indirect_first + slot, target, dispatch);
    else
        dispatch();
}

extern "C" void vita_trace_terrain_phase(X86 *cpu, unsigned cut)
{
    if (!vita_perf_main || !terrain_call_active || terrain_phase_trace.cpu != cpu)
        return;
    if (cut != terrain_phase_trace.next || cut >= terrain_phase_trace.cuts.size()) {
        terrain_phase_trace.cpu = nullptr;
        return;
    }
    terrain_phase_trace.cuts[cut] = sceKernelGetSystemTimeWide();
    ++terrain_phase_trace.next;
}

extern "C" void vita_trace_terrain_tail_call(X86 *cpu, uint32_t target, uint32_t return_pc,
                                            unsigned slot)
{
    const bool measure = vita_perf_main && terrain_call_active && terrain_phase_trace.cpu == cpu;
    const auto generation = trace_frame_generation;
    const uint64_t started = measure ? sceKernelGetSystemTimeWide() : 0;
    if (target - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && !recomp_frame_watch)
        recomp_shim_call(cpu, target);
    else
        recomp_call(cpu, target);
    if (measure && generation == trace_frame_generation && terrain_phase_trace.cpu == cpu &&
            cpu->eip == return_pc)
        terrain_phase_trace.tail_calls[slot] = {sceKernelGetSystemTimeWide() - started, target, true};
}

extern "C" void vita_trace_message_tail(X86 *cpu, uint32_t target)
{
    VitaPerfScope measurement(VitaPerfPhase::probe_message_tail);
    recomp_jump(cpu, target);
}

extern "C" void vita_trace_message_call(X86 *cpu, uint32_t target)
{
    VitaPerfScope measurement(VitaPerfPhase::probe_message_call);
    if (trace_cpu_gap && vita_perf_main) {
        if (!message_call_target_seen) {
            message_call_target = target;
            message_call_target_seen = true;
        } else if (message_call_target != target) {
            message_call_target_mixed = true;
        }
    }
    if (target - GUEST_SHIM_BASE < GUEST_SHIM_END - GUEST_SHIM_BASE && !recomp_frame_watch)
        recomp_shim_call(cpu, target);
    else
        recomp_call(cpu, target);
}

bool vita_audio_lanczos_enabled()
{
    return __atomic_load_n(&audio_lanczos_cache_selected, __ATOMIC_RELAXED);
}

void vita_audio_lanczos_select(bool enabled)
{
    audio_lanczos_cache_alternate = false;
    __atomic_store_n(&audio_lanczos_cache_selected, enabled, __ATOMIC_RELAXED);
}

extern "C" uint64_t vita_tick_route_begin()
{
    return vita_perf_main && tick_batch_active ? sceKernelGetSystemTimeWide() : 0;
}

static void record_tick_route(unsigned slot, uint64_t start, uint64_t end, uint32_t target)
{
    TickRouteSample slice;
    measure_tick_worker(slice, start, end);
    if (slot >= tick_batch_sample.route.size())
        return;
    auto &route = tick_batch_sample.route[slot];
    route.elapsed += end - start;
    route.worker += slice.worker;
    route.worker_valid &= slice.worker_valid;
    if (!route.calls)
        route.target = target;
    else if (route.target != target)
        route.target = UINT32_MAX;
    ++route.calls;
}

extern "C" void vita_tick_route_end(unsigned slot, uint64_t start, uint32_t target)
{
    record_tick_route(slot, start, sceKernelGetSystemTimeWide(), target);
}

// Measure the setter's wall time without attributing it to a single mutex.
extern "C" void __real_host_audio_set_volume(int32_t id, int32_t volume);
extern "C" void __wrap_host_audio_set_volume(int32_t id, int32_t volume)
{
    const bool measure_gain = vita_perf_main && (audio_gain_elision_alternate ||
        __atomic_load_n(&vita_audio_gain_elision, __ATOMIC_RELAXED));
    const uint64_t route_start = vita_tick_routes_enabled ? vita_tick_route_begin() : 0;
    const uint64_t start = route_start ? route_start : (measure_gain ? sceKernelGetSystemTimeWide() : 0);
    __real_host_audio_set_volume(id, volume);
    if (!start)
        return;
    const uint64_t end = sceKernelGetSystemTimeWide();
    if (measure_gain) {
        const uint64_t elapsed = end - start;
        audio_gain_setter_time.add(elapsed);
        ++audio_gain_setter_calls;
        audio_gain_setter_delayed += elapsed >= 2000;
    }
    if (route_start)
        record_tick_route(tick_volume_slot, start, end, uint32_t(volume));
}

extern "C" uint64_t vita_match_call_begin(void)
{
    return vita_perf_main && !skip_match_sites ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" uint64_t vita_tick_tail_begin(void)
{
    return vita_perf_main && tick_batch_active ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" void vita_record_column_strip_guard(const X86 *cpu, enum VitaStripGuard reason)
{
    if (!vita_perf_main)
        return;
    auto &sample = column_strip_guard_samples[reason];
    if (sample.calls++)
        return;
    sample.column = cpu->r[R_EDI];
    sample.backedges = cpu->backedge_count;
    const uint32_t sp = cpu->r[R_ESP];
    if (!vita_raster_range(sp, 0x58u))
        return;
    sample.shift = rd32(sp + 0x54u);
    sample.src_pitch = rd32(sp + 0x14u);
    sample.dst_pitch = rd32(sp + 0x18u);
    const uint32_t state = rd32(sp + 0x48u);
    if (vita_raster_range(state, 0x77c4u)) {
        sample.width = rd32(state + 0x5e0u);
        sample.height = rd32(state + 0x77c0u);
    }
}

extern "C" uint64_t vita_draw_site_begin(void)
{
    return vita_perf_main && (vita_draw_site_trace || !skip_match_sites)
        ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" uint64_t vita_simulation_call_begin(void)
{
    return vita_perf_main ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" void vita_match_indirect_call_end(unsigned slot, uint32_t guest_pc, uint64_t start, uint32_t target)
{
    const uint64_t end = sceKernelGetSystemTimeWide();
    const uint64_t elapsed = end - start;
    if (vita_update_clock_trace_enabled && slot >= update_first_slot && slot < update_site_end) {
        update_child_us[slot - update_first_slot] += elapsed;
        ++update_child_calls[slot - update_first_slot];
    }
    if (vita_draw_site_trace && slot < draw_site_frame.size()) {
        auto &site = draw_site_frame[slot];
        site.pc = guest_pc;
        site.total += elapsed;
        ++site.count;
        if (elapsed >= site.maximum) {
            site.maximum = elapsed;
            site.target = target;
        }
    }
    MatchCall &call = match_calls[slot];
    call.guest_pc = guest_pc;
    if (vita_draw_ledger || vita_tick_tail_sites || slot >= projection_first_slot ||
            (vita_draw_site_trace && slot < draw_site_frame.size())) {
        if (!call.calls)
            call.target = target;
        else if (call.target != target)
            call.mixed = true;
    }
    call.time.add(elapsed);
    ++call.calls;
    const auto group = std::upper_bound(match_site_limits.begin() + 1, match_site_limits.end(), slot);
    auto &frame = frame_work.calls[group - (match_site_limits.begin() + 1)];
    frame.total += elapsed;
    if (elapsed > frame.longest) {
        frame.longest = elapsed;
        frame.guest_pc = guest_pc;
        frame.guest_target = target;
        frame.worker = 0;
        frame.worker_valid = false;
        if (vita_tick_tail_sites && guest_pc == 0x0055e44eu)
            measure_tick_worker(frame, start, end);
    }
    if (slot >= tick_callback_first_slot && slot < simulation_setup_first_slot) {
        auto &site = frame_work.tick_callbacks[slot - tick_callback_first_slot];
        site.pc = guest_pc;
        site.total += elapsed;
        ++site.count;
        if (elapsed >= site.maximum) {
            site.maximum = elapsed;
            site.target = target;
        }
    }
    if (guest_pc == draw_update_call)
        ++frame_work.draw_update_calls;
    if (guest_pc == match_update_call) {
        ++frame_work.match_update_calls;
        const uint32_t invocation = ++match_update_invocations;
        auto &sample = frame_work.match_update;
        if (elapsed > sample.end - sample.start) {
            worker_timeline.capture(sample, invocation, start, end);
            sample.owner = {};
            if (completed_update_clock.uid >= 0 && completed_update_clock.start >= start &&
                    completed_update_clock.end <= end)
                sample.owner = completed_update_clock;
        }
        completed_update_clock = {};
    }
}

extern "C" uint64_t vita_draw_ledger_begin(void)
{
    return vita_perf_main ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" void vita_draw_ledger_end(unsigned slot, uint32_t pc, uint64_t start, uint32_t target)
{
    // A rendering call can present before it returns. Its duration belongs
    // to neither of the adjacent frame ledgers.
    if (start > trace_previous_entry)
        vita_match_indirect_call_end(slot, pc, start, target);
}

extern "C" uint64_t vita_event_callback_begin(void)
{
    if (in_descendant_scope()) {
        if (descendant_scope.inside_child)
            return 0;
        descendant_scope.inside_child = true;
        return sceKernelGetSystemTimeWide();
    }
    const auto *scope = current_event_trace();
    return scope && scope->fanout_depth == 1 ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" void vita_event_callback_end(uint64_t start, uint32_t target)
{
    if (in_descendant_scope() && start > trace_previous_entry) {
        const auto elapsed = sceKernelGetSystemTimeWide() - start;
        descendant_scope.inside_child = false;
        auto &work = descendant_scope.work;
        work.children += elapsed;
        ++work.child_calls;
        for (auto &entry : work.targets) {
            if (entry.calls && entry.target != target)
                continue;
            entry.target = target;
            entry.total += elapsed;
            ++entry.calls;
            break;
        }
        return;
    }
    if (auto *scope = current_event_trace(); scope && start > trace_previous_entry) {
        auto &cost = scope->cost;
        const auto elapsed = sceKernelGetSystemTimeWide() - start;
        cost.callbacks += elapsed;
        ++cost.callback_calls;
        add_event_callback(cost, target, elapsed, 1);
    }
}

extern "C" void vita_match_call_end(unsigned slot, uint32_t guest_pc, uint64_t start)
{
    vita_match_indirect_call_end(slot, guest_pc, start, 0);
}

extern "C" void vita_record_sprite_span(uint32_t src, uint32_t dst, uint32_t count, uint32_t key)
{
    if (!vita_perf_main)
        return;
    auto &s = sprite_layout;
    ++s.spans;
    s.indices += count;
    if (count > s.maximum)
        s.maximum = count;
    ++s.length[(count >= 16) + (count >= 64) + (count >= 256)];
    if (key > UINT8_MAX) {
        ++s.wide;
        s.wide_indices += count;
    }
    if (overlaps_sprite_sample(src, count))
        finish_sprite_sample(s.read);
    else if (overlaps_sprite_sample(dst, count))
        finish_sprite_sample(s.overwrite);

    // Sparse samples observe the following eligible spans and palette reads.
    if (s.spans % 127 == 0) {
        s.unobserved += s.sample_start != 0;
        ++s.samples;
        s.sample_start = sceKernelGetSystemTimeWide();
        s.sample_base = dst;
        s.sample_count = count;
    }
}

extern "C" uint64_t vita_entity_projection_begin(uint32_t return_slot, uint32_t caller)
{
    if (!vita_perf_main || return_slot < GUEST_NULL_LIMIT || return_slot > GUEST_SIZE - 4u ||
            rd32(return_slot) != caller)
        return 0;
    entity_projection_sequence = entity_projection_sequence * 1664525u + 1013904223u;
    // Zero means unobserved; one means counted but not timed.
    return (entity_projection_sequence >> 27) ? 1 : sceKernelGetSystemTimeWide();
}

extern "C" uint64_t vita_entity_projection_child_begin(uint64_t parent)
{
    return parent == 1 ? 1 : sceKernelGetSystemTimeWide();
}

extern "C" void vita_entity_projection_end(unsigned route, uint64_t sample)
{
    auto &bucket = entity_projection[route];
    ++bucket.calls;
    if (sample != 1) {
        ++bucket.samples;
        bucket.us += sceKernelGetSystemTimeWide() - sample;
    }
}

#ifdef VITA_PROJECTION_RASTER_PROBE
extern "C" void vita_projection_raster_begin(uint32_t frame_pointer)
{
    if (!vita_perf_main || !cpu_gap.sprite_frame_pointer || cpu_gap.sprite_frame_pointer != frame_pointer)
        return;
    if (cpu_gap.phase == gap_tile_sprite_setup || cpu_gap.phase == gap_repeat_sprite_setup)
        cpu_gap.advance(sceKernelGetSystemTimeWide(), cpu_gap.phase == gap_tile_sprite_setup
            ? gap_tile_sprite_rows : gap_repeat_sprite_rows);
}

extern "C" void vita_projection_raster_end(uint32_t frame_pointer)
{
    if (!vita_perf_main || !cpu_gap.sprite_frame_pointer || cpu_gap.sprite_frame_pointer != frame_pointer)
        return;
    if (cpu_gap.phase == gap_tile_sprite_rows || cpu_gap.phase == gap_repeat_sprite_rows)
        cpu_gap.advance(sceKernelGetSystemTimeWide(), cpu_gap.phase == gap_tile_sprite_rows
            ? gap_tile_sprite_setup : gap_repeat_sprite_setup);
}
#endif

extern "C" void vita_record_sprite_work(enum VitaSpriteWorkPath path, uint32_t width, uint32_t rows)
{
    if (!vita_perf_main)
        return;
    const auto bucket = std::upper_bound(sprite_work_boundaries.begin(), sprite_work_boundaries.end(), width)
        - sprite_work_boundaries.begin();
    auto &work = sprite_work[path][bucket];
    ++work.batches;
    work.rows += rows;
    work.indices += uint64_t(width) * rows;
}

extern "C" uint64_t vita_opaque_copy64_begin(void)
{
    return vita_perf_main ? sceKernelGetSystemTimeWide() : 0;
}

extern "C" void vita_opaque_copy64_end(uint64_t start, uint32_t rows)
{
    opaque_copy64_us += sceKernelGetSystemTimeWide() - start;
    ++opaque_copy64_calls;
    opaque_copy64_rows += rows;
}

extern "C" void vita_record_opaque_batch(unsigned rows)
{
    if (vita_perf_main) {
        ++opaque_batches;
        opaque_batch_rows += rows;
    }
}

extern "C" void vita_record_palette_read(uint32_t src, uint32_t count)
{
    if (vita_perf_main && overlaps_sprite_sample(src, count))
        finish_sprite_sample(sprite_layout.palette);
}

void vita_note_audio_peak_bytes(uint32_t bytes)
{
    if (vita_perf_main) {
        audio_peak_bytes += bytes;
        frame_work.audio_peak_bytes += bytes;
    }
}

void vita_configure_mmio_buffer(FILE *file, const char *path)
{
    if (!mmio_buffer_selected)
        return;
    constexpr char streams[] = "ux0:data/WormsArmageddon/game/DATA/Streams/";
    constexpr auto prefix_length = sizeof streams - 1;
    if (strncasecmp(path, streams, prefix_length) != 0)
        return;
    const char *const name = path + prefix_length;
    const size_t length = std::strlen(name);
    if (length <= 4 || strcasecmp(name + length - 4, ".wav") != 0)
        return;
    constexpr size_t buffer_bytes = 32 * 1024;
    const int result = setvbuf(file, nullptr, _IOFBF, buffer_bytes);
    fprintf(stderr, "vita_mmio_buffer name=%s bytes=%lu rc=%d\n", name,
        static_cast<unsigned long>(buffer_bytes), result);
}

VitaPerfScope::VitaPerfScope(VitaPerfPhase phase, bool enabled) : phase_(phase)
{
    if (enabled && vita_perf.enabled && vita_perf_main &&
            (phase < VitaPerfPhase::scheduler || vita_frame_trace_enabled) &&
            (phase < VitaPerfPhase::probe_peek || trace_cpu_gap)) {
        start_ = sceKernelGetSystemTimeWide();
        if (trace_cpu_gap)
            gap_parent_ = cpu_gap.advance(start_, gap_phase(phase));
    }
}

VitaPerfScope::~VitaPerfScope()
{
    if (!start_)
        return;
    const uint64_t end = sceKernelGetSystemTimeWide();
    if (trace_cpu_gap)
        cpu_gap.advance(end, gap_parent_);
    const uint64_t elapsed = end - start_;
    const unsigned phase_index = static_cast<unsigned>(phase_);
    auto &stats = phases[phase_index];
    stats.time.add(elapsed);
    ++stats.calls;
    if (phase_index >= first_audio_phase && phase_index < after_audio_phases) {
        auto &sample = frame_work.audio_play[phase_index - first_audio_phase];
        sample.time.add(elapsed);
        ++sample.calls;
    } else if (phase_ == VitaPerfPhase::scheduler)
        frame_work.scheduler += elapsed;
    else if (phase_ == VitaPerfPhase::file_read)
        frame_work.file_read += elapsed;
    else if (phase_ == VitaPerfPhase::native_delay)
        frame_work.native_delay += elapsed;
    else if (phase_ == VitaPerfPhase::file_write)
        frame_work.file_write += elapsed;
    else if (phase_ == VitaPerfPhase::file_sync)
        frame_work.file_sync += elapsed;
    else if (phase_ == VitaPerfPhase::surface_diff)
        frame_work.surface_diff += elapsed;
    else if (phase_ == VitaPerfPhase::surface_baseline)
        frame_work.surface_baseline += elapsed;
}

void vita_trace_write(int fd, size_t requested, int64_t written, int error, uint64_t elapsed)
{
    const WriteSample sample{elapsed, active_replay_stream, requested, written, fd, error};
    auto &worst = active_replay_stream ? peak_replay_write : peak_other_write;
    if (elapsed > worst.elapsed)
        worst = sample;
    if (elapsed > frame_work.longest_write.elapsed)
        frame_work.longest_write = sample;
    if (active_replay_stream) {
        replay_write_us += elapsed;
        ++replay_write_calls;
    } else {
        other_write_us += elapsed;
        ++other_write_calls;
    }
}

extern "C" void vita_record_keyed_geometry(uint32_t width, uint32_t rows, uint32_t key,
    uint32_t source, uint32_t target, uint32_t source_pitch, uint32_t target_pitch)
{
    if (!vita_perf_main)
        return;
    const unsigned width_group = unsigned(width >= 64) + unsigned(width > 64) + unsigned(width >= 224);
    const unsigned layout = unsigned(key > UINT8_MAX) |
        (unsigned((source & 15u) != 0) << 1) | (unsigned((target & 15u) != 0) << 2) |
        (unsigned((source_pitch & 15u) != 0) << 3) | (unsigned((target_pitch & 15u) != 0) << 4);
    auto &group = keyed_geometry[width_group * keyed_layout_classes + layout];
    group.rows += rows;
    group.indices += width * rows;
}

void vita_perf_report_guest(FILE *log, uint64_t now)
{
    if (vita_native_fire_motion_mode) {
        fprintf(log, " native_motion_mode=%d native_motion_attempts=%u native_motion_admitted=%u"
            " native_motion_span_groups=%u native_motion_span_steps=%u", vita_native_fire_motion_mode,
            vita_native_fire_motion_attempts, vita_native_fire_motion_admitted,
            vita_native_fire_motion_groups, vita_native_fire_motion_steps);
    }
    fprintf(log, " cadence_only=%d", cadence_only);
    fprintf(log, " mmio_buffer=%d", mmio_buffer_selected);
    if (!vita_perf_main)
        return;
    if (vita_round_cadence_enabled)
        report_round_cadence(log, now);
    SceKernelThreadInfo thread{};
    thread.size = sizeof(thread);
    const int result = sceKernelGetThreadInfo(sceKernelGetThreadId(), &thread);
    fprintf(log, " guest_t_us=%llu thread_rc=%d",
        (unsigned long long)now, result);
    if (result == 0) {
        if (have_thread_info)
            fprintf(log, " main_run_delta=%llu",
                (unsigned long long)(thread.runClocks - previous_run_clocks));
        fprintf(log, " priority=%d affinity=%08x preempt=%u", thread.currentPriority,
            (unsigned)thread.currentCpuAffinityMask, (unsigned)thread.threadPreemptCount);
        previous_run_clocks = thread.runClocks;
        have_thread_info = true;
    }
    for (unsigned i = 0; i < phases.size(); ++i) {
        if (i >= static_cast<unsigned>(VitaPerfPhase::scheduler) && !vita_frame_trace_enabled)
            break;
        if (!vita_audio_play_peak_mode && i >= first_audio_phase && i < after_audio_phases)
            continue;
        const auto &stats = phases[i];
        fprintf(log, " %s_calls=%u %s_total_us=%llu %s_peak_us=%llu",
            phase_names[i], stats.calls, phase_names[i], (unsigned long long)stats.time.total,
            phase_names[i], (unsigned long long)stats.time.maximum);
    }
    if (vita_audio_play_peak_mode)
        fprintf(log, " audio_peak_bytes=%llu", (unsigned long long)audio_peak_bytes);
    audio_peak_bytes = 0;
    phases = {};
    if (vita_palette_spans)
        fprintf(log, " palette_stm=%d", vita_palette_stm);
    vita_async_palette_report(log);
    if (vita_keyed_row_batch || alternate_keyed_rows)
        fprintf(log, " keyed_rows_mode=%d keyed_rows=%u", vita_keyed_row_batch,
            __atomic_exchange_n(&vita_keyed_rows_written, 0, __ATOMIC_RELAXED));

    if (vita_keyed_pair_probe) {
        fprintf(log, " keyed_pair=%d keyed_pair_eligible=%u keyed_pair_admitted=%u",
            __atomic_load_n(&vita_keyed_pair_mode, __ATOMIC_RELAXED),
            __atomic_exchange_n(&vita_keyed_pair_eligible, 0, __ATOMIC_RELAXED),
            __atomic_exchange_n(&vita_keyed_pair_admitted, 0, __ATOMIC_RELAXED));
    }

    if (vita_keyed_geometry_probe) {
        fputs(" keyed_geometry=", log);
        const char *separator = "";
        for (unsigned id = 0; id < keyed_geometry.size(); ++id) {
            const auto &group = keyed_geometry[id];
            if (group.rows) {
                fprintf(log, "%s%u:%u:%llu", separator, id, group.rows, (unsigned long long)group.indices);
                separator = ",";
            }
        }
        keyed_geometry = {};
    }

    if (vita_opaque_batch || alternate_opaque_batch) {
        fprintf(log, " opaque_batch=%d opaque_batches=%u opaque_batch_rows=%u",
            vita_opaque_batch, opaque_batches, opaque_batch_rows);
        opaque_batches = opaque_batch_rows = 0;
    }
    if (vita_opaque_copy64_probe) {
        fprintf(log, " opaque_copy64=%d opaque_copy64_parity=%u opaque_copy64_calls=%u"
                     " opaque_copy64_rows=%u opaque_copy64_us=%llu",
            vita_opaque_copy64_mode, opaque_copy64_parity_cases, opaque_copy64_calls,
            opaque_copy64_rows, (unsigned long long)opaque_copy64_us);
        opaque_copy64_calls = opaque_copy64_rows = 0;
        opaque_copy64_us = 0;
    }
    if (vita_sprite_work_enabled) {
        constexpr std::array names{"keyed_span", "keyed_batch", "opaque_row", "opaque_batch"};
        static_assert(names.size() == sprite_work.size());
        for (size_t path = 0; path < sprite_work.size(); ++path) {
            fprintf(log, " sprite_work_%s=", names[path]);
            bool first = true;
            for (const auto &work : sprite_work[path]) {
                fprintf(log, "%s%u:%u:%llu", first ? "" : ",",
                    work.batches, work.rows, (unsigned long long)work.indices);
                first = false;
            }
        }
        sprite_work = {};
    }
    if (vita_entity_projection_enabled || alternate_entity_projection) {
        fprintf(log, " entity_projection=%d", vita_entity_projection_enabled);
        for (size_t route = 0; route < entity_projection.size(); ++route) {
            const auto &bucket = entity_projection[route];
            if (bucket.calls)
                fprintf(log, " entity_route%u=%u,%u,%llu", static_cast<unsigned>(route),
                    bucket.calls, bucket.samples, (unsigned long long)bucket.us);
        }
        entity_projection = {};
    }
    if (measure_projection_sort_enabled) {
        fprintf(log, " projection_sort_fast=%d projection_sort_calls=%u"
            " projection_sort_us=%llu projection_sort_elements=%llu projection_sort_max_elements=%u",
            vita_projection_sort_fast, projection_sort.calls,
            (unsigned long long)projection_sort.time.total,
            (unsigned long long)projection_sort_elements, projection_sort_max_elements);
        projection_sort = {};
        projection_sort_elements = 0;
        projection_sort_max_elements = 0;
    }
    fprintf(log, " search_room_span=%d search_room_iterations=%u search_room_boundary_groups=%u",
        __atomic_load_n(&vita_search_room_span, __ATOMIC_RELAXED),
        __atomic_exchange_n(&vita_search_room_iterations, 0, __ATOMIC_RELAXED),
        __atomic_exchange_n(&vita_search_room_boundary_groups, 0, __ATOMIC_RELAXED));
    if (vita_sprite_layout) {
        const auto &s = sprite_layout;
        fprintf(log,
            " sprite_spans=%u sprite_indices=%llu sprite_wide=%u sprite_wide_indices=%llu"
            " sprite_span_max=%u sprite_span_2_15=%u sprite_span_16_63=%u"
            " sprite_span_64_255=%u sprite_span_256_plus=%u sprite_samples=%u"
            " sprite_dep_read=%u sprite_dep_write=%u sprite_dep_palette=%u"
            " sprite_dep_unobserved=%u sprite_dep_min_us=%llu",
            s.spans, (unsigned long long)s.indices, s.wide, (unsigned long long)s.wide_indices,
            s.maximum, s.length[0], s.length[1], s.length[2], s.length[3], s.samples,
            s.read, s.overwrite, s.palette, s.unobserved + (s.sample_start != 0),
            (unsigned long long)s.shortest_dependency);
        sprite_layout = {};
    }
}

void vita_trace_coro_exchange(const VitaCoroExchange &exchange)
{
    if (!vita_perf_main)
        return;
    if (vita_match_call_trace || trace_tick_batch_installed)
        worker_timeline.record({exchange.worker_start, exchange.worker_end, exchange.worker_uid,
            exchange.worker_clock});
    ++frame_work.exchanges;
    frame_work.to_worker += exchange.to_worker;
    frame_work.worker += exchange.worker;
    frame_work.to_caller += exchange.to_caller;
    frame_work.caller_wait += exchange.caller_wait;
    if (exchange.worker > frame_work.longest_exchange) {
        frame_work.longest_exchange = exchange.worker;
        frame_work.worker_yield = exchange.worker_yield;
    }
    if (trace_window.last_worker != exchange.worker_uid) {
        if (trace_window.last_worker >= 0)
            ++trace_window.worker_changes;
        trace_window.last_worker = exchange.worker_uid;
    }
}

void vita_trace_coro_unmeasured(uint64_t start, uint64_t end)
{
    if (vita_perf_main && (vita_match_call_trace || trace_tick_batch_installed))
        worker_timeline.record({start, end, -1, {}});
}

void vita_trace_gap_present(uint64_t entry, uint64_t done, bool accepted)
{
    if (!trace_cpu_gap || !vita_perf_main)
        return;
    cpu_gap.advance(entry, cpu_gap.phase);
    if (accepted && cpu_gap.valid && entry >= cpu_gap.begin) {
        auto &window = trace_window;
        for (unsigned i = 0; i < gap_phase_count; ++i)
            window.gap_exclusive[i] += cpu_gap.elapsed[i];
        window.projection_repeat.entries += cpu_gap.repeat.entries;
        window.projection_repeat.blits += cpu_gap.repeat.blits;
        window.projection_repeat.rectangles += cpu_gap.repeat.rectangles;
        window.projection_repeat.rows += cpu_gap.repeat.rows;
        window.projection_repeat.pixels += cpu_gap.repeat.pixels;
        window.gap_exclusive_us += entry - cpu_gap.begin;
        ++window.gap_exclusive_frames;
    }
    // Use the same accepted present and peak selected by vita_trace_present.
    // A rejected present or a non-monotonic stamp invalidates the split.
    auto &window = trace_window;
    if (accepted && entry == window.peak_entry) {
        window.peak_gap_exclusive_valid = cpu_gap.valid && entry >= cpu_gap.begin &&
            entry - cpu_gap.begin == window.gap_peak;
        if (window.peak_gap_exclusive_valid)
            window.peak_gap_exclusive = cpu_gap.elapsed;
    }
    if (trace_tile_reuse) {
        auto &current = tile_draw_lists[current_tile_list];
        const auto &previous = tile_draw_lists[current_tile_list ^ 1u];
        const bool valid = accepted && cpu_gap.valid && current.complete && current.count;
        if (valid && previous_tile_list_valid)
            window.tile_reuse.record(current, previous);
        else if ((current.count || !current.complete) && accepted)
            ++window.tile_reuse.rejected;
        previous_tile_list_valid = valid;
        current_tile_list ^= 1u;
        tile_draw_lists[current_tile_list].reset();
    }
    cpu_gap.elapsed = {};
    cpu_gap.repeat = {};
    cpu_gap.last = cpu_gap.begin = done;
    // A rejected present leaves an unmatched boundary in the regular trace.
    cpu_gap.valid = accepted;
}

void vita_trace_round_confirmed(uint64_t entry, uint64_t done, bool in_match,
    bool paused, bool p8, bool queued)
{
    if (!vita_round_cadence_enabled || !natural_round.active || entry < natural_round.begin_us)
        return;
    if (!in_match && vita_frontend_visible()) {
        natural_round.finish(done, false);
        rearm_round_start();
        return;
    }
    natural_round.confirmed(done, paused, p8, queued);
}

void vita_trace_present(uint64_t entry, uint64_t done, bool paused, bool in_match)
{
    if (!vita_perf_main)
        return;
    if (trace_previous_done) {
        auto &window = trace_window;
        const uint64_t interval = entry - trace_previous_entry;
        const uint64_t gap = entry - trace_previous_done;
        ++window.frames;
        window.match_frames += in_match;
        window.pause_frames += paused;
        window.over_33ms += in_match && !paused && interval > 33333;
        window.over_66ms += in_match && !paused && interval > 66667;
        window.over_100ms += in_match && !paused && interval > 100000;
        if (in_match && !paused) {
            const auto bucket = std::lower_bound(frame_bucket_limits.begin(), frame_bucket_limits.end(), interval);
            if (sample_cadence_object_frame(trace_frame_generation) && !frame_work.exchanges) {
                ++window.cadence_object_frames;
                window.cadence_object_active_frames += frame_work.cadence_object_calls != 0;
                window.cadence_object_us += frame_work.cadence_object_us;
                window.cadence_object_calls += frame_work.cadence_object_calls;
                window.cadence_event_child_us += frame_work.cadence_event_child_us;
                window.cadence_event_child_calls += frame_work.cadence_event_child_calls;
                if (cadence_event_leaf_hooks) {
                    for (unsigned i = 0; i < window.cadence_event_leaves.size(); ++i) {
                        window.cadence_event_leaves[i].us += frame_work.cadence_event_leaves[i].us;
                        window.cadence_event_leaves[i].calls += frame_work.cadence_event_leaves[i].calls;
                    }
                }
                window.cadence_object_draw_us += frame_work.draw;
                window.cadence_object_interval_us += interval;
            }
            auto &timing = window.timing[frame_work.worker != 0];
            timing.time += interval;
            ++timing.counts[bucket - frame_bucket_limits.begin()];
        }
        window.gap += gap;
        window.sim += frame_work.sim;
        window.draw += frame_work.draw;
        window.exchanges += frame_work.exchanges;
        window.to_worker += frame_work.to_worker;
        window.worker += frame_work.worker;
        window.to_caller += frame_work.to_caller;
        window.caller_wait += frame_work.caller_wait;
        if (ai_trace_requested) {
            for (size_t i = 0; i < ai_scope_count; ++i) {
                const auto &call = frame_work.ai[i];
                auto &total = window.ai[i];
                total.main += call.main;
                total.worker += call.worker;
                total.calls += call.calls;
                total.crossed_turn += call.crossed_turn;
                record_ai_target(total, call.target);
            }
        }
        if (focused_event_routes) {
            focused_event_window_us += focused_event_frame.elapsed;
            focused_event_window_calls += focused_event_frame.calls;
        }
        if (focused_descendants) {
            const auto &totals = focused_descendant_frame.totals;
            focused_descendant_window.elapsed += totals.elapsed;
            focused_descendant_window.children += totals.children;
            focused_descendant_window.measured += totals.measured;
        }
        if (gap > window.gap_peak) {
            window.gap_peak = gap;
            window.peak_entry = entry;
            window.peak_interval = interval;
            window.peak_in_match = in_match;
            window.peak_paused = paused;
            window.peak_work = frame_work;
            if (vita_draw_site_trace)
                peak_draw_sites = draw_site_frame;
            if (focused_event_routes) {
                focused_event_peak = focused_event_frame;
                focused_event_peak_mixed = focused_event_mixed;
            }
            if (focused_descendants)
                focused_descendant_peak = focused_descendant_frame;
        }
    }
    if (focused_event_routes) {
        focused_event_frame = {};
        focused_event_mixed = false;
    }
    if (focused_descendants)
        focused_descendant_frame = {};
    frame_work = {};
    ++trace_frame_generation;
    if (vita_draw_site_trace)
        draw_site_frame = {};
    trace_previous_entry = entry;
    trace_previous_done = done;
}

void vita_trace_video_report(uint64_t elapsed)
{
    // The report runs after the current present. Its cost belongs to the next gap.
    if (vita_perf_main)
        frame_work.video_report += elapsed;
}

void vita_trace_report(FILE *log)
{
    if (!vita_perf_main)
        return;
    const auto &w = trace_window;
    const auto &p = w.peak_work;
    if (vita_audio_play_peak_mode) {
        fprintf(log, " audio_play_peak_mode=%d audio_decode_pan=%d peak_audio_peak_bytes=%llu",
            vita_audio_play_peak_mode, vita_audio_decode_pan, (unsigned long long)p.audio_peak_bytes);
        for (size_t i = 0; i < p.audio_play.size(); ++i) {
            const auto &phase = p.audio_play[i];
            fprintf(log, " peak_%s=%llu,%llu,%u", phase_names[first_audio_phase + i],
                (unsigned long long)phase.time.total, (unsigned long long)phase.time.maximum, phase.calls);
        }
    }
    fprintf(log,
        " sprite_neon=%d trace_frames=%u trace_match=%u trace_pause=%u over_33ms=%u over_66ms=%u over_100ms=%u"
        " gap_total_us=%llu sim_scope_us=%llu draw_scope_us=%llu coro_calls=%u"
        " coro_to_worker_us=%llu coro_worker_us=%llu coro_to_caller_us=%llu coro_wait_us=%llu",
        vita_sprite_neon, w.frames, w.match_frames, w.pause_frames, w.over_33ms, w.over_66ms, w.over_100ms,
        (unsigned long long)w.gap, (unsigned long long)w.sim, (unsigned long long)w.draw, w.exchanges,
        (unsigned long long)w.to_worker, (unsigned long long)w.worker,
        (unsigned long long)w.to_caller, (unsigned long long)w.caller_wait);
    fprintf(log,
        " gap_peak_us=%llu peak_t_us=%llu peak_interval_us=%llu peak_match=%d peak_pause=%d"
        " peak_sim_calls=%u peak_sim_us=%llu peak_draw_calls=%u peak_draw_us=%llu"
        " peak_coro_calls=%u peak_coro_wait_us=%llu peak_coro_worker_us=%llu peak_worker_yield=%08x"
        " peak_sched_wait_us=%llu peak_file_read_us=%llu peak_native_delay_us=%llu"
        " peak_file_write_us=%llu peak_file_sync_us=%llu"
        " main_uid=%d worker_uid=%d worker_changes=%u arm_mhz=%d bus_mhz=%d",
        (unsigned long long)w.gap_peak, (unsigned long long)w.peak_entry,
        (unsigned long long)w.peak_interval, w.peak_in_match, w.peak_paused,
        p.sim_calls, (unsigned long long)p.sim, p.draw_calls, (unsigned long long)p.draw,
        p.exchanges, (unsigned long long)p.caller_wait, (unsigned long long)p.worker,
        p.worker_yield, (unsigned long long)p.scheduler, (unsigned long long)p.file_read,
        (unsigned long long)p.native_delay, (unsigned long long)p.file_write,
        (unsigned long long)p.file_sync, sceKernelGetThreadId(), w.last_worker, w.worker_changes,
        scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency());
    for (unsigned i = 0; i < w.timing.size(); ++i) {
        const auto &timing = w.timing[i];
        fprintf(log, " frame_us_%u=%llu frame_bins_%u=", i, (unsigned long long)timing.time, i);
        const char *separator = "";
        for (const auto count : timing.counts) {
            fprintf(log, "%s%u", separator, count);
            separator = ",";
        }
    }
    if (cadence_object_phase < 4)
        fprintf(log, " cadence_object_phase=%u cadence_object_frames=%u cadence_object_active=%u"
            " cadence_object_calls=%u cadence_object_rejected=%u cadence_object_us=%llu"
            " cadence_object_draw_us=%llu cadence_object_interval_us=%llu",
            cadence_object_phase, w.cadence_object_frames, w.cadence_object_active_frames,
            w.cadence_object_calls, w.cadence_object_rejected, (unsigned long long)w.cadence_object_us,
            (unsigned long long)w.cadence_object_draw_us, (unsigned long long)w.cadence_object_interval_us);
    if (cadence_event_callback)
        fprintf(log, " cadence_event_callback=1 cadence_event_child=%d"
            " cadence_event_child_calls=%u cadence_event_child_us=%llu",
            cadence_event_child, w.cadence_event_child_calls, (unsigned long long)w.cadence_event_child_us);
    if (cadence_event_leaf_hooks) {
        fprintf(log, " cadence_event_leaf_hooks=%x", cadence_event_leaf_hooks);
        for (unsigned i = 0; i < w.cadence_event_leaves.size(); ++i) {
            if (!(cadence_event_leaf_hooks & (1u << i)))
                continue;
            const auto &leaf = w.cadence_event_leaves[i];
            fprintf(log, " cadence_event_leaf_%08x=%llu,%u",
                cadence_event_sites[i].target, (unsigned long long)leaf.us, leaf.calls);
        }
    }
    fprintf(log, " peak_surface_diff_us=%llu peak_surface_baseline_us=%llu peak_video_report_us=%llu",
        (unsigned long long)p.surface_diff, (unsigned long long)p.surface_baseline,
        (unsigned long long)p.video_report);
    if (vita_search_column_span || alternate_search_column) {
        fprintf(log, " search_column_span=%d search_column_iterations=%u", vita_search_column_span,
            __atomic_exchange_n(&vita_search_column_iterations, 0, __ATOMIC_RELAXED));
    }
    const int division_mode = __atomic_load_n(&vita_short_division, __ATOMIC_RELAXED);
    if (division_mode || alternate_short_division)
        fprintf(log, " ai_short_division=%d", division_mode);
    if (vita_ai_direct_collision || alternate_ai_direct_collision)
        fprintf(log, " ai_collision_direct=%d", vita_ai_direct_collision);
    if (vita_ai_mask_points || alternate_ai_mask_points) {
        fprintf(log, " ai_mask_points=%d ai_mask_hits=%u", vita_ai_mask_points, vita_ai_mask_hits);
        vita_ai_mask_hits = 0;
    }
    if (vita_object_repeat_span) {
        fprintf(log, " object_repeat_groups=%u object_repeat_steps=%u",
            vita_object_repeat_groups, vita_object_repeat_steps);
        vita_object_repeat_groups = vita_object_repeat_steps = 0;
    }
    if (vita_object_mask_points || alternate_object_mask_points) {
        fprintf(log, " object_mask_points=%d object_mask_hits=%u",
            vita_object_mask_points, vita_object_mask_hits);
        vita_object_mask_hits = 0;
    }
    if (vita_ai_score_points || alternate_ai_score_points) {
        fprintf(log, " ai_score_points=%d ai_score_point_hits=%u",
            vita_ai_score_points, vita_ai_score_point_hits);
        vita_ai_score_point_hits = 0;
    }
    if (vita_ai_drop_mask) {
        fprintf(log, " ai_drop_mask=%d ai_drop_mask_groups=%u ai_drop_mask_hits=%u",
            vita_ai_drop_mask, vita_ai_drop_mask_groups, vita_ai_drop_mask_hits);
        vita_ai_drop_mask_groups = vita_ai_drop_mask_hits = 0;
    }
    if (vita_ai_mask_footprints || alternate_ai_mask_footprints) {
        fprintf(log, " ai_mask_footprints=%d ai_mask_footprint_hits=%u",
            vita_ai_mask_footprints, vita_ai_mask_footprint_hits);
        vita_ai_mask_footprint_hits = 0;
    }
    if (vita_ai_mask_footprint_edges) {
        fprintf(log, " ai_mask_footprint_edges=%d ai_mask_footprint_edge_candidates=%u"
            " ai_mask_footprint_edge_hits=%u", vita_ai_mask_footprint_edges,
            vita_ai_mask_footprint_edge_candidates, vita_ai_mask_footprint_edge_hits);
        vita_ai_mask_footprint_edge_candidates = vita_ai_mask_footprint_edge_hits = 0;
    }
    if (vita_ai_collision_neighborhood_probe) {
        fprintf(log, " ai_collision_neighborhood=%d ai_collision_iterations=%u ai_collision_hits=%u",
            vita_ai_collision_neighborhood, vita_ai_collision_neighborhood_iterations,
            vita_ai_collision_neighborhood_hits);
        vita_ai_collision_neighborhood_iterations = 0;
        vita_ai_collision_neighborhood_hits = 0;
    }
    if (vita_ai_collision_edge_probe) {
        fprintf(log, " ai_collision_edges=%d ai_collision_edge_candidates=%u ai_collision_edge_hits=%u",
            vita_ai_collision_edges, vita_ai_collision_edge_candidates, vita_ai_collision_edge_hits);
        vita_ai_collision_edge_candidates = 0;
        vita_ai_collision_edge_hits = 0;
    }
    if (ai_trace_requested) {
        fprintf(log, " ai_hooks=%llx ai_sliced=1", (unsigned long long)ai_hooks);
        for (size_t i = 0; i < ai_scope_count; ++i) {
            const uint32_t address = i < ai_indirect_first
                ? ai_sites[i].target : ai_indirect_sites[i - ai_indirect_first];
            const auto &call = p.ai[i];
            if (call.calls || call.worker)
                fprintf(log, " ai_%08x=%llu,%llu,%u,%u", address,
                    (unsigned long long)call.main, (unsigned long long)call.worker,
                    call.calls, call.crossed_turn);
            const auto &total = w.ai[i];
            if (total.calls || total.worker)
                fprintf(log, " ai_window_%08x=%llu,%llu,%u,%u", address,
                    (unsigned long long)total.main, (unsigned long long)total.worker,
                    total.calls, total.crossed_turn);
            if (call.target)
                fprintf(log, " ai_target_%08x=%08x", address, call.target);
            if (total.target)
                fprintf(log, " ai_window_target_%08x=%08x", address, total.target);
        }
    }
    if (w.last_worker >= 0) {
        SceKernelThreadInfo worker{};
        worker.size = sizeof(worker);
        const int result = sceKernelGetThreadInfo(w.last_worker, &worker);
        fprintf(log, " worker_rc=%d", result);
        if (result == 0) {
            if (previous_worker_uid == w.last_worker && w.worker_changes == 0)
                fprintf(log, " worker_run_delta=%llu",
                    (unsigned long long)(worker.runClocks - previous_worker_clocks));
            previous_worker_uid = w.last_worker;
            previous_worker_clocks = worker.runClocks;
        } else {
            previous_worker_uid = -1;
        }
    } else {
        previous_worker_uid = -1;
    }
    if (replay_batch_enabled || alternate_replay_batch) {
        fprintf(log, " replay_batch=%d replay_flush_deferred=%u replay_flush_forwarded=%u",
            replay_batch_enabled, replay_flush_deferred, replay_flush_forwarded);
        replay_flush_deferred = replay_flush_forwarded = 0;
    }
    vita_replay_report_queue(log);
    if (trace_tick_batch_enabled || trace_tick_batch_alternate) {
        fprintf(log, " tick_batch=%d tick_batch_peak=%u,%llu,%u", trace_tick_batch_enabled,
            p.tick_batch_count, (unsigned long long)p.tick_batch_total, p.tick_batch_crossed);
        for (unsigned i = 0; i < std::min<unsigned>(p.tick_batch_count, p.tick_batch.size()); ++i) {
            const auto &tick = p.tick_batch[i];
            fprintf(log, " tick%u=%08x,%llu,%llu,%d,%llx,%llx,%d,%u", i, tick.caller,
                (unsigned long long)tick.elapsed, (unsigned long long)tick.worker, tick.worker_valid,
                (unsigned long long)tick.debt_in, (unsigned long long)tick.debt_out, tick.debt_valid,
                unsigned(tick.result));
            for (unsigned child = 0; child < tick.child_us.size(); ++child)
                fprintf(log, ",%llu,%u", (unsigned long long)tick.child_us[child], tick.child_calls[child]);
            for (unsigned slot = 0; slot < tick.route.size(); ++slot) {
                const auto &route = tick.route[slot];
                if (route.calls)
                    fprintf(log, " tr%u_%u=%08x,%llu,%llu,%u,%d", i, slot, route.target,
                        (unsigned long long)route.elapsed, (unsigned long long)route.worker,
                        route.calls, route.worker_valid);
            }
        }
        if (trace_tick_batch_alternate)
            trace_tick_batch_enabled = !trace_tick_batch_enabled;
    }
    const int column_strip = __atomic_load_n(&vita_search_column_strip, __ATOMIC_RELAXED);
    const int column_poll_slice = __atomic_load_n(&vita_search_column_poll_slice, __ATOMIC_RELAXED);
    if (column_poll_slice || alternate_column_poll_slice || terrain_call_ab)
        fprintf(log, " column_poll_slice=%d column_poll_iterations=%u",
            column_poll_slice, __atomic_exchange_n(&vita_search_column_poll_iterations, 0, __ATOMIC_RELAXED));
    if (terrain_call_ab) {
        fprintf(log, " terrain_calls=%u", terrain_call_count);
        if (terrain_pick_fixed)
            fprintf(log, " terrain_pick_fixed=1");
        for (unsigned slot = 0; slot < std::min<unsigned>(terrain_call_count, terrain_calls.size()); ++slot) {
            const auto &sample = terrain_calls[slot];
            fprintf(log, " terrain_call_%u=%u,%llu,%u,%u,%u,%u,%08x,%d",
                slot, sample.id, (unsigned long long)sample.elapsed, sample.column, sample.room,
                sample.merged, sample.boundaries, sample.result, sample.complete);
            if (terrain_pick_ab)
                fprintf(log, " terrain_pick_%u=%u", slot, sample.pick_skipped);
            if (vita_search_exclusion_bytes)
                fprintf(log, " terrain_exclusion_%u=%u", slot, sample.exclusion_skipped);
            if (vita_terrain_phase_capture)
                fprintf(log, " terrain_split_%u=%llu,%llu,%llu,%llu", slot,
                    (unsigned long long)sample.phase_us[0], (unsigned long long)sample.phase_us[1],
                    (unsigned long long)sample.phase_us[2], (unsigned long long)sample.phase_us[3]);
            if (sample.tail_cuts)
                fprintf(log, " terrain_tail_%u=%u,%llu,%llu,%llu,%llu", slot, sample.tail_cuts,
                    (unsigned long long)sample.tail_us[0], (unsigned long long)sample.tail_us[1],
                    (unsigned long long)sample.tail_us[2], (unsigned long long)sample.tail_us[3]);
            for (unsigned call = 0; call < sample.tail_calls.size(); ++call) {
                const auto &tail = sample.tail_calls[call];
                if (tail.returned)
                    fprintf(log, " terrain_tail_call_%u_%u=%08x,%llu", slot, call,
                        tail.target, (unsigned long long)tail.elapsed);
            }
        }
        terrain_call_count = 0;
    }
    if (vita_search_pick_bytes || terrain_pick_ab)
        fprintf(log, " search_pick_skipped=%u",
            __atomic_exchange_n(&vita_search_pick_skipped, 0, __ATOMIC_RELAXED));
    if (vita_search_exclusion_bytes)
        fprintf(log, " search_exclusion_mode=%d search_exclusion_skipped=%u", vita_search_exclusion_bytes,
            __atomic_exchange_n(&vita_search_exclusion_skipped, 0, __ATOMIC_RELAXED));
    if (column_strip || alternate_column_strip) {
        fprintf(log, " column_strip=%d column_strip_iterations=%u column_strip_count=%u",
            column_strip, __atomic_exchange_n(&vita_search_column_strip_iterations, 0, __ATOMIC_RELAXED),
            __atomic_exchange_n(&vita_search_column_strip_count, 0, __ATOMIC_RELAXED));
        if (trace_tick_search_enabled)
            fprintf(log, " peak_tick_strip_iterations=%u", p.longest_tick_search.strip);
    }
    if (vita_search_column_strip_diagnostic) {
        fprintf(log, " column_strip_diagnostic=1");
        for (size_t i = 0; i < column_strip_guard_samples.size(); ++i) {
            const auto &sample = column_strip_guard_samples[i];
            if (sample.calls)
                fprintf(log, " strip_guard_%s=%u,%u,%u,%u,%u,%u,%u,%u",
                    column_strip_guard_names[i], sample.calls, sample.column, sample.backedges,
                    sample.width, sample.height, sample.shift, sample.src_pitch, sample.dst_pitch);
        }
        column_strip_guard_samples = {};
    }
    if (trace_tick_search_enabled) {
        const auto &tick = p.longest_tick_search;
        fprintf(log, " column_groups=%d column_uniform_iterations=%u"
            " peak_tick_search=%llu,%u,%u,%u,%d"
            " peak_tick_search_totals=%u,%llu,%u,%llu",
            __atomic_load_n(&vita_search_column_groups, __ATOMIC_RELAXED),
            __atomic_exchange_n(&vita_search_column_uniform_iterations, 0, __ATOMIC_RELAXED),
            (unsigned long long)tick.elapsed, tick.column, tick.room, tick.uniform, tick.comparable,
            p.tick_search_calls[0], (unsigned long long)p.tick_search_total[0],
            p.tick_search_calls[1], (unsigned long long)p.tick_search_total[1]);
    }
    if (vita_draw_site_trace || alternate_draw_sites) {
        fprintf(log, " draw_sites=%d", vita_draw_site_trace);
        if (vita_draw_site_trace) {
            const auto end = peak_draw_sites.begin() + 4;
            std::partial_sort(peak_draw_sites.begin(), end, peak_draw_sites.end(),
                [](const auto &a, const auto &b) { return a.total > b.total; });
            for (auto it = peak_draw_sites.begin(); it != end && it->count; ++it)
                fprintf(log, " peak_draw_site_%08x=%llu,%llu,%u,%08x", it->pc,
                    (unsigned long long)it->total, (unsigned long long)it->maximum, it->count, it->target);
            peak_draw_sites = {};
        }
    }
    if (vita_draw_ledger || alternate_draw_ledger)
        fprintf(log, " draw_ledger=%d", vita_draw_ledger);
    const bool report_match_sites = vita_match_call_trace || vita_simulation_call_trace ||
        alternate_simulation_sites || vita_draw_site_trace || alternate_draw_sites || vita_draw_ledger;
    if (report_match_sites || vita_tick_tail_sites) {
        fprintf(log, " match_site_detail=%d simulation_sites=%d tick_tail_sites=%d",
            vita_match_call_trace && !skip_match_sites, vita_simulation_call_trace, vita_tick_tail_sites);
        fprintf(log, " peak_draw_measured_us=%llu peak_draw_run_delta=%llu peak_draw_clock_rc=%d"
            " draw_clock_peak_overhead_us=%llu peak_draw_update_calls=%u peak_match_update_calls=%u",
            (unsigned long long)p.longest_draw,
            (unsigned long long)p.longest_draw_run, p.longest_draw_clock_rc,
            (unsigned long long)match_draw_clock_cost.maximum, p.draw_update_calls, p.match_update_calls);
        const auto report = [log](auto first, auto last, const char *label) {
            const auto top = first + std::min<decltype(last - first)>(4, last - first);
            std::partial_sort(first, top, last,
                [](const auto &a, const auto &b) { return a.time.total > b.time.total; });
            for (auto it = first; it != top && it->calls; ++it) {
                fprintf(log, " %s_%08x=%llu,%llu,%u", label, it->guest_pc,
                    (unsigned long long)it->time.total, (unsigned long long)it->time.maximum, it->calls);
                if (it->target)
                    fprintf(log, " %s_target_%08x=%08x,%d", label, it->guest_pc, it->target, it->mixed);
            }
        };
        constexpr std::array peak_names{"match_call", "match_child", "match_stage",
            "match_update", "match_tick", "match_tick_child", "match_tick_work", "match_dispatch", "match_local", "match_local_work", "match_search", "projection_dispatch", "simulation_child", "tick_callback", "simulation_setup"};
        constexpr std::array report_names{"match", "match_child", "match_stage",
            "match_update", "match_tick", "match_tick_child", "match_tick_work", "match_dispatch", "match_local", "match_local_work", "match_search", "projection_dispatch", "simulation_child", "tick_callback", "simulation_setup"};
        static_assert(peak_names.size() == match_site_limits.size() - 1);
        for (size_t group = 0; group < peak_names.size(); ++group) {
            if (!report_match_sites && group != 2 && group != 5 && group != 7 &&
                    match_site_limits[group] != tick_callback_first_slot)
                continue; // 00534910, 00531d00, 0055dc00 and 00546360
            const auto &peak = p.calls[group];
            const char *name = peak_names[group];
            fprintf(log, " peak_%s_total_us=%llu peak_%s_pc=%08x peak_%s_us=%llu",
                name, (unsigned long long)peak.total, name, peak.guest_pc,
                name, (unsigned long long)peak.longest);
            if (peak.guest_target)
                fprintf(log, " peak_%s_target=%08x", name, peak.guest_target);
            if (vita_tick_tail_sites && peak.guest_pc == 0x0055e44eu)
                fprintf(log, " peak_match_dispatch_worker=%llu,%d",
                    (unsigned long long)peak.worker, peak.worker_valid);
            report(match_calls.begin() + match_site_limits[group],
                match_calls.begin() + match_site_limits[group + 1], report_names[group]);
        }
        for (const auto &site : p.tick_callbacks) {
            if (site.count)
                fprintf(log, " peak_tick_callback_%08x=%llu,%llu,%u,%08x", site.pc,
                    (unsigned long long)site.total, (unsigned long long)site.maximum,
                    site.count, site.target);
        }
        const auto &update = p.match_update;
        if (update.invocation) {
            fprintf(log, " peak_update_span=%u,%llu,%llu,%d", update.invocation,
                (unsigned long long)update.start, (unsigned long long)update.end, update.complete);
            const auto &owner = update.owner;
            if (owner.uid >= 0) {
                fprintf(log, " peak_update_owner_clock=%d,%llu,%llu,%d,%llu,%d,%llu,%llu",
                    owner.uid, (unsigned long long)owner.start, (unsigned long long)owner.end,
                    owner.clock.begin.result, (unsigned long long)owner.clock.begin.ticks,
                    owner.clock.end.result, (unsigned long long)owner.clock.end.ticks,
                    (unsigned long long)owner.clock.query_us);
                for (unsigned i = 0; i < update_child_sites; ++i) {
                    if (owner.child_calls[i])
                        fprintf(log, " peak_update_child%u=%u,%llu", i,
                            owner.child_calls[i], (unsigned long long)owner.child_us[i]);
                }
            }
            for (unsigned i = 0; i < update.slices; ++i) {
                const auto &slice = update.worker[i];
                fprintf(log, " peak_update_worker%u=%d,%llu,%llu", i, slice.uid,
                    (unsigned long long)slice.start, (unsigned long long)slice.end);
                if (vita_update_clock_trace_enabled) {
                    fprintf(log, " peak_update_clock_worker%u=%d,%llu,%d,%llu,%llu", i,
                        slice.clock.begin.result, (unsigned long long)slice.clock.begin.ticks,
                        slice.clock.end.result, (unsigned long long)slice.clock.end.ticks,
                        (unsigned long long)slice.clock.query_us);
                }
            }
        }
        match_calls = {};
        match_draw_clock_cost = {};
    }
    if (vita_write_trace_enabled) {
        fprintf(log, " replay_write_calls=%u replay_write_us=%llu other_write_calls=%u other_write_us=%llu",
            replay_write_calls, (unsigned long long)replay_write_us,
            other_write_calls, (unsigned long long)other_write_us);
        auto report_write = [log](const char *name, const WriteSample &sample) {
            if (sample.fd >= 0)
                fprintf(log, " %s=%llu,%08x,%d,%u,%lld,%d", name,
                    (unsigned long long)sample.elapsed, sample.stream, sample.fd,
                    (unsigned)sample.requested, (long long)sample.written, sample.error);
        };
        report_write("worst_replay_write", peak_replay_write);
        report_write("worst_other_write", peak_other_write);
        report_write("peak_gap_write", p.longest_write);
        replay_write_calls = other_write_calls = 0;
        replay_write_us = other_write_us = 0;
        peak_replay_write = peak_other_write = {};
    }
    if (trace_cpu_gap) {
        fprintf(log, " cpu_gap_frames=%u cpu_gap_us=%llu", w.gap_exclusive_frames,
            (unsigned long long)w.gap_exclusive_us);
        unsigned report_phases = trace_projection_repeat ? gap_entity_repeat_blit + 1 : gap_entity_repeat;
#ifdef VITA_PROJECTION_RASTER_PROBE
        report_phases = gap_phase_count;
#endif
        for (unsigned i = 0; i < report_phases; ++i)
            fprintf(log, " cpu_gap_%s_us=%llu", gap_names[i], (unsigned long long)w.gap_exclusive[i]);
        fprintf(log, " peak_gap_exclusive_valid=%d", w.peak_gap_exclusive_valid);
        if (w.peak_gap_exclusive_valid) {
            for (unsigned i = 0; i < gap_phase_count; ++i) {
                if (w.peak_gap_exclusive[i])
                    fprintf(log, " peak_gap_exclusive_%s_us=%llu", gap_names[i],
                        (unsigned long long)w.peak_gap_exclusive[i]);
            }
        }
        if (message_call_target_seen)
            fprintf(log, " message_call_target=%08x message_call_target_mixed=%d",
                message_call_target, message_call_target_mixed);
        message_call_target_seen = false;
        message_call_target_mixed = false;
        if (projection_tile_renderer.seen)
            fprintf(log, " projection_tile_renderer=%08x projection_tile_renderer_mixed=%d",
                projection_tile_renderer.target, projection_tile_renderer.mixed);
        if (trace_projection_repeat) {
            fprintf(log, " projection_repeat_calls=%u projection_repeat_blits=%u projection_repeat_rectangles=%u"
                " projection_repeat_rows=%llu projection_repeat_pixels=%llu",
                w.projection_repeat.entries, w.projection_repeat.blits, w.projection_repeat.rectangles,
                (unsigned long long)w.projection_repeat.rows, (unsigned long long)w.projection_repeat.pixels);
            if (projection_repeat_renderer.seen)
                fprintf(log, " projection_repeat_renderer=%08x projection_repeat_renderer_mixed=%d",
                    projection_repeat_renderer.target, projection_repeat_renderer.mixed);
        }
        if (trace_tile_reuse) {
            const auto &tiles = w.tile_reuse;
            fprintf(log, " tile_reuse_frames=%u tile_reuse_exact_frames=%u tile_reuse_rejected=%u"
                " tile_reuse_draws=%llu tile_reuse_pixels=%llu tile_reuse_keyed_pixels=%llu"
                " tile_reuse_source_pixels=%llu tile_reuse_position_pixels=%llu tile_reuse_exact_pixels=%llu",
                tiles.frames, tiles.same_sequence, tiles.rejected,
                (unsigned long long)tiles.draws, (unsigned long long)tiles.pixels,
                (unsigned long long)tiles.keyed_pixels, (unsigned long long)tiles.same_source_pixels,
                (unsigned long long)tiles.same_position_pixels, (unsigned long long)tiles.same_sequence_pixels);
        }
        projection_tile_renderer = {};
        projection_repeat_renderer = {};
    }
    if (event_descendants_selected || alternate_event_descendants) {
        report_event_descendants(log);
        if (alternate_event_descendants) {
            event_descendants_selected = !event_descendants_selected;
            vita_event_routes = event_descendants_selected;
        }
    } else {
        if (vita_event_routes)
            report_event_routes(log);
        else if (alternate_event_routes)
            fprintf(log, " event_routes=0");
        if (alternate_event_routes)
            vita_event_routes = !vita_event_routes;
    }
    if (focused_descendants)
        report_focused_descendants(log);
    const int gain_elision = __atomic_load_n(&vita_audio_gain_elision, __ATOMIC_RELAXED);
    if (gain_elision || audio_gain_elision_alternate) {
        fprintf(log, " audio_gain_elision=%d audio_gain_skips=%u audio_gain_calls=%u"
            " audio_gain_us=%llu audio_gain_max_us=%llu audio_gain_over_2ms=%u", gain_elision,
            __atomic_exchange_n(&vita_audio_gain_skips, 0u, __ATOMIC_RELAXED), audio_gain_setter_calls,
            (unsigned long long)audio_gain_setter_time.total,
            (unsigned long long)audio_gain_setter_time.maximum, audio_gain_setter_delayed);
        audio_gain_setter_time = {};
        audio_gain_setter_calls = audio_gain_setter_delayed = 0;
    }
    if (audio_gain_elision_alternate)
        __atomic_store_n(&vita_audio_gain_elision, gain_elision ^ 1, __ATOMIC_RELAXED);
    if (audio_lanczos_cache_alternate || vita_audio_lanczos_enabled())
        fprintf(log, " audio_lanczos_cache=%d audio_render_spans=%d",
            vita_audio_lanczos_enabled(), vita_audio_render_spans);
    if (audio_lanczos_cache_alternate)
        __atomic_store_n(&audio_lanczos_cache_selected, !vita_audio_lanczos_enabled(), __ATOMIC_RELAXED);
    trace_window = {};
    if (alternate_match_sites)
        skip_match_sites = !skip_match_sites;
    if (alternate_simulation_sites)
        vita_simulation_call_trace = !vita_simulation_call_trace;
    if (alternate_draw_sites)
        vita_draw_site_trace = !vita_draw_site_trace;
    if (alternate_draw_ledger)
        vita_draw_ledger = !vita_draw_ledger;
    if (alternate_sprite_neon)
        vita_sprite_neon ^= 1;
    if (alternate_entity_projection)
        vita_entity_projection_enabled ^= 1;
    fprintf(log, " entity_keyed_span=%d", vita_entity_keyed_span);
    if (trace_entity_keyed_enabled) {
        fprintf(log, " entity_keyed_work=%u,%llu,%llu", entity_keyed_calls,
            (unsigned long long)entity_keyed_work, (unsigned long long)vita_entity_keyed_pixels);
        entity_keyed_calls = 0;
        vita_entity_keyed_pixels = 0;
        entity_keyed_work = 0;
    }
    if (alternate_entity_keyed_span)
        vita_entity_keyed_span ^= 1;
    if (alternate_projection_sort)
        vita_projection_sort_fast ^= 1;
    if (alternate_opaque_batch)
        vita_opaque_batch ^= 1;
    if (alternate_opaque_copy64)
        vita_opaque_copy64_mode ^= 1;
    if (alternate_replay_batch)
        replay_batch_enabled = !replay_batch_enabled;
    if (alternate_short_division)
        __atomic_store_n(&vita_short_division, division_mode ^ vita_division_short, __ATOMIC_RELAXED);
    if (alternate_reciprocal_division) {
        const int next = division_mode == vita_division_short ? vita_division_reciprocal : vita_division_short;
        __atomic_store_n(&vita_short_division, next, __ATOMIC_RELAXED);
    }
    if (alternate_ai_direct_collision)
        vita_ai_direct_collision ^= 1;
    if (alternate_ai_mask_points)
        vita_ai_mask_points ^= 1;
    if (alternate_object_mask_points)
        vita_object_mask_points ^= 1;
    if (alternate_ai_score_points)
        vita_ai_score_points ^= 1;
    if (vita_ai_short_score) {
        fprintf(log, " ai_short_score_hits=%u", vita_ai_short_score_hits);
        vita_ai_short_score_hits = 0;
    }
    if (alternate_ai_scratch_bulk || vita_ai_scratch_bulk)
        fprintf(log, " ai_scratch_bulk=%d", vita_ai_scratch_bulk);
    if (alternate_ai_scratch_bulk)
        vita_ai_scratch_bulk ^= 1;
    if (alternate_ai_mask_footprints)
        vita_ai_mask_footprints ^= 1;
    if (alternate_ai_collision_neighborhood)
        vita_ai_collision_neighborhood ^= 1;
    if (alternate_ai_collision_edges)
        vita_ai_collision_edges ^= 1;
    if (alternate_search_column)
        __atomic_fetch_xor(&vita_search_column_span, 1, __ATOMIC_RELAXED);
    if (alternate_column_groups)
        __atomic_fetch_xor(&vita_search_column_groups, 1, __ATOMIC_RELAXED);
    if (alternate_column_strip)
        __atomic_store_n(&vita_search_column_strip, column_strip ^ 1, __ATOMIC_RELAXED);
    if (alternate_column_poll_slice)
        __atomic_store_n(&vita_search_column_poll_slice, column_poll_slice ^ 1, __ATOMIC_RELAXED);
    if (alternate_column_poll_boundaries)
        __atomic_store_n(&vita_search_column_poll_slice, column_poll_slice ^ 3, __ATOMIC_RELAXED);
    if (alternate_search_room)
        __atomic_fetch_xor(&vita_search_room_span, 1, __ATOMIC_RELAXED);
    if (alternate_search_room_boundaries)
        __atomic_fetch_xor(&vita_search_room_span, 2, __ATOMIC_RELAXED);
    if (alternate_palette_stm)
        vita_palette_stm ^= 1;
    // When both controls alternate, report all four combinations in order.
    if (alternate_keyed_rows && (!alternate_palette_stm || !vita_palette_stm))
        vita_keyed_row_batch ^= 1;
    if (alternate_keyed_pair)
        __atomic_fetch_xor(&vita_keyed_pair_mode, 1, __ATOMIC_RELAXED);
}

static void configure_replay_flush(const char *writable_profile, bool use_legacy_batch)
{
    const auto probe = vita_replay_probe_mode();
    if (probe != VitaReplayProbe::normal) {
        if (!vita_perf.enabled)
            return;
        replay_flush_owner = install_perf_hook(0x005d3792, &batch_replay_flush);
        replay_batch_enabled = replay_flush_owner &&
            (probe == VitaReplayProbe::batched || probe == VitaReplayProbe::queued);
        fprintf(stderr, "replay probe hook=%d batch=%d\n", replay_flush_owner, replay_batch_enabled);
        return;
    }

    int queue_mode = use_legacy_batch ? 0 : '2';
    if (FILE *option = fopen("ux0:data/WormsArmageddon/replay-queue", "r")) {
        queue_mode = fgetc(option);
        fclose(option);
    }
    const bool queue_requested = queue_mode == '1' || queue_mode == '2';
    int batch_mode = 0;
    if (use_legacy_batch && queue_mode != '2') {
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-replay-batch", "r")) {
            batch_mode = fgetc(option);
            fclose(option);
        }
    }
    if ((!queue_requested && batch_mode != '1' && batch_mode != '2') ||
            !install_perf_hook(0x005d3792, &batch_replay_flush))
        return;

    if (queue_requested && !vita_replay_enable_normal_queue(writable_profile))
        fprintf(stderr, "replay queue unavailable; using synchronous writes\n");
    replay_batch_enabled = batch_mode == '1' ||
        (queue_mode == '2' && vita_replay_queue_active());
    alternate_replay_batch = batch_mode == '2';
    replay_flush_owner = vita_replay_queue_active() || replay_batch_enabled || alternate_replay_batch;
}

static void prepare_division_reciprocals()
{
    for (uint32_t index = 0; index < vita_division_reciprocal_count; ++index)
        vita_division_reciprocals[index] = (uint32_t)((UINT64_C(1) << 32) / (index + 2u));
}

static void configure_play_profile()
{
    vita_palette_spans = vita_palette_stm = 1;
    vita_sprite_spans = vita_sprite_neon = vita_keyed_row_batch = 1;
    vita_opaque_rows = vita_opaque_batch = vita_entity_keyed_span = 1;
    vita_projection_sort_fast = 1;

    vita_object_mask_points = vita_object_repeat_span = 1;
    vita_ai_mask_footprints = vita_ai_score_points = vita_ai_drop_mask = 1;
    vita_ai_collision_neighborhood = vita_ai_collision_edges = 1;
    vita_search_column_span = vita_search_room_span = vita_search_pick_bytes = 1;
    prepare_division_reciprocals();
    __atomic_store_n(&vita_short_division, vita_division_reciprocal, __ATOMIC_RELAXED);

    mmio_buffer_selected = true;
    vita_audio_play_peak_mode = vita_audio_decode_pan = vita_audio_render_spans = 1;
    __atomic_store_n(&vita_audio_gain_elision, 1, __ATOMIC_RELAXED);
    vita_audio_lanczos_select(true);
}


// Native replacement for the guest's _qsort (005d7890) when it sorts the projection command
// list with comparator 00542330. It reproduces the CRT algorithm (median of three, cutoff 8,
// the same partition and tie behaviour), so the resulting order is identical to the guest's,
// including the order of equal keys. Shadow run on hardware: 4,179 sorts, 0 mismatches.
namespace {
struct SortItem { uint32_t ptr, key; };
inline int sort_cmp(const SortItem &a, const SortItem &b) { return static_cast<int32_t>(a.key - b.key); }
inline void sort_swap(SortItem &a, SortItem &b) { const SortItem t = a; a = b; b = t; }
void native_shortsort(SortItem *a, int lo, int hi)
{
    while (hi > lo) {
        int mx = lo;
        for (int p = lo + 1; p <= hi; ++p)
            if (sort_cmp(a[p], a[mx]) > 0)
                mx = p;
        sort_swap(a[mx], a[hi]);
        --hi;
    }
}
void native_qsort(SortItem *a, int num)
{
    if (num < 2)
        return;
    int lostk[64], histk[64], sp = 0, lo = 0, hi = num - 1;
    for (;;) {
        const int size = hi - lo + 1;
        if (size <= 8) {
            native_shortsort(a, lo, hi);
        } else {
            int mid = lo + size / 2;
            if (sort_cmp(a[lo], a[mid]) > 0) sort_swap(a[lo], a[mid]);
            if (sort_cmp(a[lo], a[hi]) > 0) sort_swap(a[lo], a[hi]);
            if (sort_cmp(a[mid], a[hi]) > 0) sort_swap(a[mid], a[hi]);
            int lg = lo, hg = hi;
            for (;;) {
                if (mid > lg) {
                    do ++lg; while (lg < mid && sort_cmp(a[lg], a[mid]) <= 0);
                }
                if (mid <= lg) {
                    do ++lg; while (lg <= hi && sort_cmp(a[lg], a[mid]) <= 0);
                }
                do --hg; while (hg > mid && sort_cmp(a[hg], a[mid]) > 0);
                if (hg < lg)
                    break;
                sort_swap(a[lg], a[hg]);
                if (mid == hg)
                    mid = lg;
            }
            ++hg;
            if (mid < hg) {
                do --hg; while (hg > mid && sort_cmp(a[hg], a[mid]) == 0);
            }
            if (mid >= hg) {
                do --hg; while (hg > lo && sort_cmp(a[hg], a[mid]) == 0);
            }
            if (hg - lo >= hi - lg) {
                if (lo < hg) { lostk[sp] = lo; histk[sp] = hg; ++sp; }
                if (lg < hi) { lo = lg; continue; }
            } else {
                if (lg < hi) { lostk[sp] = lg; histk[sp] = hi; ++sp; }
                if (lo < hg) { hi = hg; continue; }
            }
        }
        if (--sp >= 0) {
            lo = lostk[sp];
            hi = histk[sp];
            continue;
        }
        break;
    }
}
}

static void trace_sort_native(X86 *cpu, uint32_t index)
{
    const uint32_t sp = cpu->r[R_ESP];
    const uint32_t base = rd32(sp + 4), num = rd32(sp + 8), width = rd32(sp + 12), cmp = rd32(sp + 16);
    static SortItem local[2048];
    bool ok = cmp == 0x00542330u && width == 4 && num >= 2 && num <= 2048 && vita_projection_sort_fast &&
        !recomp_slow_calls && !recomp_frame_watch && !g_watch_len && !g_dirty_count &&
        vita_raster_range(base, num * 4);
    for (uint32_t i = 0; ok && i < num; ++i) {
        const uint32_t ptr = rd32(base + 4 * i);
        if (!ptr || !gm_valid(ptr, 8)) {
            ok = false;
            break;
        }
        local[i] = {ptr, rd32(ptr + 4)};
    }
    if (!ok) {
        recomp_base_ptrs[index](cpu);
        return;
    }
    native_qsort(local, static_cast<int>(num));
    for (uint32_t i = 0; i < num; ++i)
        wr32(base + 4 * i, local[i].ptr);
    cpu->r[R_EAX] = 0;
    cpu->eip = rd32(sp);
    cpu->r[R_ESP] = sp + 4;
    recomp_return(cpu);
}

void vita_read_perf_options(const char *writable_profile)
{
    if (FILE *option = fopen("ux0:data/WormsArmageddon/perf-native-motion-consumer", "r")) {
        vita_native_fire_motion_mode = fgetc(option) == '1';
        fclose(option);
    }
    OsStat flag{};
    vita_perf.enabled = os_stat("ux0:data/WormsArmageddon/perf-log", &flag) == 0;
    bool play_profile = vita_replay_probe_mode() == VitaReplayProbe::normal;
    if (play_profile) {
        if (FILE *option = fopen("ux0:data/WormsArmageddon/performance-profile", "r")) {
            play_profile = fgetc(option) == '1';
            fclose(option);
        }
    }
    configure_replay_flush(writable_profile, vita_perf.enabled && !play_profile);
    vita_perf_main = vita_perf.enabled;
    if (play_profile) {
        configure_play_profile();
        vita_ai_native_trajectory = vita_ai_short_score = 1;
        vita_ai_drop_path_mask = vita_crate_landing_search = 1;
        if (FILE *option = fopen("ux0:data/WormsArmageddon/ai-native-trajectory", "r")) {
            vita_ai_native_trajectory = fgetc(option) == '1';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/WormsArmageddon/ai-short-score", "r")) {
            vita_ai_short_score = fgetc(option) == '1';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/WormsArmageddon/ai-drop-path-mask", "r")) {
            vita_ai_drop_path_mask = fgetc(option) == '1';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/WormsArmageddon/crate-landing-search", "r")) {
            vita_crate_landing_search = fgetc(option) == '1';
            fclose(option);
        }
        fprintf(stderr, "play-profile enabled=1 trajectory=%d score=%d crate=%d drop_path=%d replay_queue=%d\n",
            vita_ai_native_trajectory, vita_ai_short_score, vita_crate_landing_search,
            vita_ai_drop_path_mask, vita_replay_queue_active());
        vita_frame_trace_enabled = vita_perf.enabled;
        if (vita_perf.enabled)
            fprintf(stderr, "round-cadence-hooks=%d\n", install_round_cadence());
        // The play profile returns here, so its hooks must be installed here: the code further
        // down is only reached by the non-play perf options.
        if (vita_projection_sort_fast)
            fprintf(stderr, "sort-native-hook=%d\n", install_perf_hook(0x005d7890, &trace_sort_native));
        // On by default (live product telemetry: +2.5 FPS mean, audio and presentation unchanged).
        // The option file selects 0 (off), 1 (on) or 2 (shadow check).
        int async_mode = '1';
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-async-palette", "r")) {
            async_mode = fgetc(option);
            fclose(option);
        }
        if ((async_mode == '1' || async_mode == '2') && vita_async_palette_configure(async_mode - '0'))
            fprintf(stderr, "async-palette-hook=%d\n", install_perf_hook(0x005a2020, &vita_p8_async_hook));
        return;
    }
    if (!vita_perf.enabled)
        return;
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-audio-play-peak", "r")) {
        const int mode = fgetc(option);
        if (mode == '1' || mode == '2')
            vita_audio_play_peak_mode = mode - '0';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-audio-decode-pan", "r")) {
        vita_audio_decode_pan = fgetc(option) == '1';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-audio-repeated-gain", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        __atomic_store_n(&vita_audio_gain_elision, mode == '1', __ATOMIC_RELAXED);
        audio_gain_elision_alternate = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-cadence-only", "r")) {
        cadence_only = fgetc(option) == '1';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-mmio-buffer", "r")) {
        mmio_buffer_selected = fgetc(option) == '1';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-audio-render-spans", "r")) {
        vita_audio_render_spans = fgetc(option) == '1';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-audio-lanczos", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        __atomic_store_n(&audio_lanczos_cache_selected, mode == '1', __ATOMIC_RELAXED);
        audio_lanczos_cache_alternate = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-indexed-present-probe", "r")) {
        vita_probe_indexed_present = fgetc(option) == '1';
        fclose(option);
    }

    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-search-column-span", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_search_column_span = mode == '1';
        alternate_search_column = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-search-room-span", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_search_room_span = mode == '3' ? 3 : (mode == '1' || mode == '4');
        alternate_search_room = mode == '2';
        alternate_search_room_boundaries = mode == '4';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-collision-direct", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_direct_collision = mode == '1';
        alternate_ai_direct_collision = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-mask-points", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_mask_points = mode == '1';
        alternate_ai_mask_points = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-object-repeat-span", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_object_repeat_span = mode == '2' ? 2 : mode == '1';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-object-mask-points", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_object_mask_points = mode == '1';
        alternate_object_mask_points = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-score-points", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_score_points = mode == '1';
        alternate_ai_score_points = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-drop-mask", "r")) {
        vita_ai_drop_mask = fgetc(option) == '1';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-scratch-bulk", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_scratch_bulk = mode == '1';
        alternate_ai_scratch_bulk = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-mask-footprint-edges", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_mask_footprint_edges = mode == '1' ? 1 : mode == '2' ? 2 : 0;
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-mask-footprints", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_mask_footprints = mode == '1';
        alternate_ai_mask_footprints = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-collision-neighborhood", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_collision_neighborhood = mode == '1';
        alternate_ai_collision_neighborhood = mode == '2';
        vita_ai_collision_neighborhood_probe = mode == '1' || mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-collision-edges", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_ai_collision_edges = mode == '1';
        alternate_ai_collision_edges = mode == '2';
        vita_ai_collision_edge_probe = vita_ai_collision_edges || alternate_ai_collision_edges;
    }
    vita_palette_spans = os_stat("ux0:data/WormsArmageddon/perf-palette-spans", &flag) == 0;
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-palette-stm", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_palette_stm = mode == '1';
        alternate_palette_stm = mode == '2';
    }
    vita_sprite_spans = os_stat("ux0:data/WormsArmageddon/perf-sprite-spans", &flag) == 0;
    vita_opaque_rows = os_stat("ux0:data/WormsArmageddon/perf-opaque-rows", &flag) == 0;
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-entity-projection", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_entity_projection_enabled = mode == '1';
        alternate_entity_projection = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-entity-keyed-span", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        if (mode == '3') {
            // Keep the guarded fast path on for cadence validation without dispatch telemetry.
            vita_entity_keyed_span = 1;
        } else if ((mode == '1' || mode == '2') && install_perf_hook(0x005b2b5d, &trace_entity_keyed_render)) {
            trace_entity_keyed_enabled = true;
            vita_entity_keyed_count_pixels = 1;
            vita_entity_keyed_span = mode == '1';
            alternate_entity_keyed_span = mode == '2';
        }
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-projection-sort", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        if ((mode == '1' || mode == '2') && install_perf_hook(0x005d7890, &trace_projection_sort)) {
            measure_projection_sort_enabled = true;
            vita_projection_sort_fast = mode == '1';
            alternate_projection_sort = mode == '2';
        }
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-sprite-work", "r")) {
        vita_sprite_work_enabled = fgetc(option) == '1';
        fclose(option);
    }
    vita_sprite_layout = vita_sprite_spans &&
        os_stat("ux0:data/WormsArmageddon/perf-sprite-layout", &flag) == 0;
    fprintf(stderr, "vita raster: palette_spans=%d sprite_spans=%d opaque_rows=%d\n",
        vita_palette_spans, vita_sprite_spans, vita_opaque_rows);
    vita_perf.fast_present = os_stat("ux0:data/WormsArmageddon/perf-fast-present", &flag) == 0;
    vita_perf.silent_output = os_stat("ux0:data/WormsArmageddon/perf-silent-output", &flag) == 0;
    vita_perf.direct_surface = os_stat("ux0:data/WormsArmageddon/perf-direct-surface", &flag) == 0;
#ifndef WA_VITA_STUB
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-keyed-geometry", "r")) {
        vita_keyed_geometry_probe = fgetc(option) == '1';
        fclose(option);
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-keyed-pairs", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_keyed_pair_probe = mode == '1' || mode == '2';
        __atomic_store_n(&vita_keyed_pair_mode, mode == '1', __ATOMIC_RELAXED);
        alternate_keyed_pair = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-keyed-rows", "r")) {
        const int mode = fgetc(option);
        fclose(option);
        vita_keyed_row_batch = mode == '1';
        alternate_keyed_rows = mode == '2';
    }
    if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-sprite-neon", "r")) {
        const int mode = fgetc(option);
        vita_sprite_neon = mode == '1';
        alternate_sprite_neon = mode == '2';
        fclose(option);
    }
    if (vita_opaque_rows) {
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-opaque-batch", "r")) {
            const int mode = fgetc(option);
            vita_opaque_batch = mode == '1';
            alternate_opaque_batch = mode == '2';
            fclose(option);
        }
    }
    if (vita_opaque_batch || alternate_opaque_batch) {
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-opaque-copy64", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            if (mode == '1' || mode == '2') {
                vita_opaque_copy64_probe = 1;
                opaque_copy64_parity_cases = check_opaque_copy64();
                vita_opaque_copy64_mode = opaque_copy64_parity_cases && mode == '1';
                alternate_opaque_copy64 = opaque_copy64_parity_cases && mode == '2';
            }
        }
    }
    // Entry points for palette expansion and the indexed sprite blitter in the pinned GOG executable.
    if (!cadence_only || vita_probe_indexed_present)
        install_perf_hook(0x005a2020, &measure_guest_routine<VitaPerfPhase::palette>);
    if (!cadence_only)
        install_perf_hook(0x005a2790, &measure_guest_routine<VitaPerfPhase::sprite>);
    vita_frame_trace_enabled = os_stat("ux0:data/WormsArmageddon/perf-frame-trace", &flag) == 0;
    vita_match_call_trace = vita_frame_trace_enabled && !cadence_only &&
        os_stat("ux0:data/WormsArmageddon/perf-match-calls", &flag) == 0;
    if (vita_match_call_trace) {
        if (FILE *mode = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-match-site-detail", "r")) {
            skip_match_sites = fgetc(mode) == '0';
            fclose(mode);
        }
        if (FILE *mode = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-match-site-ab", "r")) {
            alternate_match_sites = fgetc(mode) == '1';
            fclose(mode);
        }
    }
    if (vita_frame_trace_enabled) {
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-tick-batch", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            const bool measure_batch = (vita_match_call_trace && (mode == '1' || mode == '2')) ||
                (cadence_only && mode == '3');
            if (measure_batch &&
                    install_perf_hook(0x00534910, &trace_tick_child<0, 0x00529febu>) &&
                    install_perf_hook(0x00534b40, &trace_tick_child<1, 0x00534a93u>) &&
                    install_perf_hook(0x0052f800, &trace_tick_child<2, 0x00534b31u>) &&
                    install_perf_hook(0x00529f30, &trace_tick_batch)) {
                trace_tick_batch_installed = true;
                trace_tick_batch_enabled = mode != '2';
                vita_tick_routes_enabled = 1;
                trace_tick_batch_alternate = mode == '2';
            }
        }
        if (trace_tick_batch_installed) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-tick-tail-sites", "r")) {
                vita_tick_tail_sites = fgetc(option) == '1';
                fclose(option);
            }
        }
    }
    vita_update_clock_trace_enabled = vita_match_call_trace &&
        os_stat("ux0:data/WormsArmageddon/perf-update-clocks", &flag) == 0 &&
        (trace_tick_batch_installed || install_perf_hook(0x0052f800, &trace_update_run_clock));
    if (vita_update_clock_trace_enabled)
        record_update_clock_controls();
    if (vita_frame_trace_enabled) {
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-terrain-exclusion-bytes", "r")) {
            const int mode = fgetc(option);
            if (mode == '1' || mode == '2')
                vita_search_exclusion_bytes = mode - '0';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-terrain-pick-bytes", "r")) {
            vita_search_pick_bytes = fgetc(option) == '1';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-column-strip", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            if ((mode == '7' || mode == '8' || mode == '9' || mode == 'A' || mode == 'B') &&
                    vita_search_column_span && vita_search_room_span == 1) {
                terrain_call_ab = install_perf_hook(0x0053f8a0, &trace_terrain_call);
                terrain_call_sequence = mode == '7' ? 0 : 1;
                terrain_pick_ab = terrain_call_ab && (mode == 'A' || mode == 'B');
                terrain_pick_fixed = terrain_pick_ab && mode == 'B';
                vita_terrain_phase_capture = terrain_call_ab && (mode == '9' || terrain_pick_ab);
            } else if (mode >= '1' && mode <= '6' && vita_search_column_span) {
                vita_search_column_strip = mode == '1' || mode == '3';
                alternate_column_strip = mode == '2';
                vita_search_column_strip_diagnostic = mode == '3';
                vita_search_column_poll_slice = mode == '4' || mode == '6';
                alternate_column_poll_slice = mode == '5';
                alternate_column_poll_boundaries = mode == '6';
                trace_tick_search_enabled = !trace_tick_batch_installed &&
                    install_perf_hook(0x00529f30, &trace_tick_search);
            }
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-column-groups", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            if ((mode == '1' || mode == '2') && vita_search_column_span &&
                    (trace_tick_search_enabled || (!trace_tick_batch_installed &&
                        install_perf_hook(0x00529f30, &trace_tick_search)))) {
                trace_tick_search_enabled = true;
                vita_search_column_groups = mode == '1';
                alternate_column_groups = mode == '2';
            }
        }
        if (!trace_tick_search_enabled && !trace_tick_batch_installed) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-tick-search", "r")) {
                const int mode = fgetc(option);
                fclose(option);
                if (mode == '1')
                    trace_tick_search_enabled = install_perf_hook(0x00529f30, &trace_tick_search);
            }
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-event-routes", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            if (mode >= '1' && mode <= '7' &&
                    install_perf_hook(0x00553bd0, &trace_event_route) &&
                    install_perf_hook(0x00562f30, &trace_event_fanout)) {
                vita_event_routes = mode != '2';
                alternate_event_routes = mode == '2';
                focused_event_routes = mode >= '3';
                if (mode >= '4') {
                    focused_descendants = install_perf_hook(0x0054f4a0, &trace_focused_descendants);
                    focused_descendants_continuous = focused_descendants && mode >= '5';
                    focused_descendants_selected = focused_descendants_continuous;
                    if (focused_descendants && mode >= '6') {
                        focused_leaf_hooks = unsigned(install_perf_hook(0x005501a0, &trace_focused_leaf_parent));
                        [&]<size_t... slots>(std::index_sequence<slots...>) {
                            ((focused_leaf_hooks |= unsigned(install_perf_hook(focused_leaf_sites[slots].target,
                                &trace_focused_leaf_child<slots>)) << (slots + 1)), ...);
                        }(std::make_index_sequence<focused_leaf_sites.size()>{});
                        focused_leaf_enabled = focused_leaf_hooks == (1u << (focused_leaf_sites.size() + 1u)) - 1u;
                        sample_focused_objects = focused_leaf_enabled && mode == '7';
                    }
                }
                if (!focused_event_routes) {
                    [&]<size_t... slots>(std::index_sequence<slots...>) {
                        ((event_leaf_hooks |= unsigned(install_perf_hook(
                            event_leaf_sites[slots].target, &trace_event_leaf<slots>)) << slots), ...);
                    }(std::make_index_sequence<event_leaf_sites.size()>{});
                }
            }
        }
        if (!vita_event_routes && !alternate_event_routes) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-event-descendants", "r")) {
                const int mode = fgetc(option);
                fclose(option);
                if ((mode == '1' || mode == '2') && install_perf_hook(0x0054f4a0, &trace_event_descendants)) {
                    event_descendants_selected = mode == '1';
                    alternate_event_descendants = mode == '2';
                    vita_event_routes = event_descendants_selected;
                }
            }
        }
        if (!focused_descendants && !event_descendants_selected && !alternate_event_descendants) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-cadence-object", "r")) {
                const int mode = fgetc(option);
                fclose(option);
                if (mode >= '1' && mode <= '4' &&
                        install_perf_hook(0x0054fe20, &trace_cadence_object<false>)) {
                    cadence_object_phase = static_cast<unsigned>(mode - '1');
                } else if (mode >= '5' && mode <= '8' &&
                        install_perf_hook(0x0054f4a0, &trace_cadence_object<true>)) {
                    cadence_object_phase = static_cast<unsigned>(mode - '5');
                    cadence_event_callback = true;
                    cadence_event_child = install_perf_hook(0x005501a0, &trace_cadence_event_child);
                    if (cadence_event_child) {
                        if (FILE *leaves = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-cadence-event-leaves", "r")) {
                            const int sites = fgetc(leaves);
                            fclose(leaves);
                            if (sites == '1')
                                install_cadence_event_leaves<0>(std::make_index_sequence<2>{});
                            else if (sites == '2')
                                install_cadence_event_leaves<2>(std::make_index_sequence<cadence_leaf_count - 2>{});
                        }
                    }
                }
            }
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-draw-ledger", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            vita_draw_ledger = mode == '1';
            alternate_draw_ledger = mode == '2';
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-draw-sites", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            vita_draw_site_trace = mode == '3' ? 3 : mode == '1';
            alternate_draw_sites = mode == '2';
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-simulation-sites", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            vita_simulation_call_trace = mode == '1';
            alternate_simulation_sites = mode == '2';
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-write-trace", "r")) {
            vita_write_trace_enabled = fgetc(option) == '1';
            fclose(option);
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-cpu-gap", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            trace_tile_reuse = mode == '4';
            trace_cpu_gap = mode == '1' || mode == '2' || trace_tile_reuse;
            bool repeat_breakdown = mode == '2' || trace_tile_reuse;
#ifdef VITA_PROJECTION_RASTER_PROBE
            trace_cpu_gap |= mode == '3';
            repeat_breakdown |= mode == '3';
#endif
            if (trace_cpu_gap) {
                if (FILE *detail = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-projection-calls", "r")) {
                    vita_projection_call_trace = vita_match_call_trace && fgetc(detail) == '1';
                    fclose(detail);
                }
                install_perf_hook(0x0059ed90, &trace_guest_frame_phase<gap_prepare>);
                install_perf_hook(0x0056ddc0, &trace_guest_frame_phase<gap_frame_outer>);
                install_perf_hook(0x00572e30, &trace_guest_frame_phase<gap_message_queue>);
                install_perf_hook(0x00572c80, &trace_guest_frame_phase<gap_message_frame>);
                install_perf_hook(0x00572290, &trace_guest_frame_phase<gap_message_keyboard>);
                install_perf_hook(0x00533dc0, &trace_guest_frame_phase<gap_world_draw, gap_message_call>);
                install_perf_hook(0x00542350, &trace_guest_frame_phase<gap_world_projection, gap_world_draw>);
                install_perf_hook(0x0056c5a0, &trace_guest_frame_phase<gap_projection_tiles, gap_world_projection>);
                install_perf_hook(0x0056b080, &trace_guest_frame_phase<gap_projection_entities, gap_world_projection>);
                install_perf_hook(0x0056b8c0, &trace_guest_frame_phase<gap_projection_world_layer, gap_world_projection>);
                trace_projection_repeat = repeat_breakdown &&
                    install_perf_hook(0x0056a7d0, &trace_guest_frame_phase<gap_entity_repeat, gap_projection_entities>);
                const auto blit_observer = trace_projection_repeat ? &trace_repeat_or_tile_blit :
                    &trace_guest_frame_phase<gap_projection_tile_blit, gap_projection_tiles>;
                install_perf_hook(0x00403c60, blit_observer);
#ifdef VITA_PROJECTION_RASTER_PROBE
                if (mode == '3')
                    install_perf_hook(0x005a2790u, &trace_projection_sprite);
#endif
                install_perf_hook(0x005d7890, &trace_guest_frame_phase<gap_projection_sort, gap_world_projection>);
                install_perf_hook(0x005336e0, &trace_guest_frame_phase<gap_world_effects, gap_world_draw>);
                install_perf_hook(0x00535000, &trace_guest_frame_phase<gap_world_overlays, gap_world_draw>);
                install_perf_hook(0x00534f20, &trace_guest_frame_phase<gap_world_overlays, gap_world_draw>);
                install_perf_hook(0x00534e00, &trace_guest_frame_phase<gap_world_overlays, gap_world_draw>);
                install_perf_hook(0x00533c80, &trace_guest_frame_phase<gap_world_overlays, gap_world_draw>);
                install_perf_hook(0x00533a80, &trace_guest_frame_phase<gap_world_overlays, gap_world_draw>);
                install_perf_hook(0x0057cba0, &trace_guest_frame_phase<gap_scene_changes, gap_message_call>);
                install_perf_hook(0x0056cdb0, &trace_guest_frame_phase<gap_view_composition, gap_message_call>);
                install_perf_hook(0x004ed590, &trace_guest_frame_phase<gap_message_wrapper>);
                // The GOG WinMM callback refills the DirectSound stream via MMIO.
                // Restrict its ledger scope to calls entered through WinMM.
                install_perf_hook(0x005753a0, &trace_guest_frame_phase<gap_timer_stream, gap_timer_winmm>);
            }
        }
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-short-division", "r")) {
            const int mode = fgetc(option);
            fclose(option);
            if (mode == '3' || mode == '4') {
                prepare_division_reciprocals();
                alternate_reciprocal_division = mode == '4';
                __atomic_store_n(&vita_short_division,
                    mode == '3' ? vita_division_reciprocal : vita_division_short, __ATOMIC_RELAXED);
            } else {
                __atomic_store_n(&vita_short_division,
                    mode == '1' ? vita_division_short : vita_division_original, __ATOMIC_RELAXED);
                alternate_short_division = mode == '2';
            }
        }
        int ai_trace_mode = 0;
        if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-targets", "r")) {
            ai_trace_mode = fgetc(option);
            fclose(option);
        }
        ai_trace_requested = ai_trace_mode >= '1' && ai_trace_mode <= '5';
        vita_ai_drop_trace = ai_trace_mode == '4';
        if (ai_trace_requested) {
            if (FILE *option = fopen("ux0:data/PluginDevVita/WormsArmageddon/perf-ai-indirect", "r")) {
                vita_ai_indirect_trace = fgetc(option) == '1';
                fclose(option);
            }
        }
        if (vita_ai_drop_trace)
            install_ai_trace(std::index_sequence<0, 12, 38, 39, 47>{});
        else if (ai_trace_mode == '5')
            // Use the parent scopes without timing each neighborhood or score evaluation.
            install_ai_trace(std::index_sequence<0, 7, 20, 38, 41, 43>{});
        else if (ai_trace_mode == '3')
            install_ai_trace(std::index_sequence<0, 7, 11, 20, 36, 38, 39, 41, 43, 44>{});
        else if (ai_trace_mode == '2')
            install_ai_trace(std::index_sequence<0, 11, 20, 38, 41, 43, 44>{});
        else if (ai_trace_requested)
            install_ai_trace(std::make_index_sequence<ai_sites.size()>{});
        // The match loop invokes these for simulation and world/UI drawing.
        install_perf_hook(0x00526500, &trace_match_stage<true>);
        install_perf_hook(0x00529160, &trace_match_stage<false>);
    }
#endif
}

bool vita_install_perf_hook(uint32_t address, void (*observer)(X86 *, uint32_t))
{
    return install_perf_hook(address, observer);
}
