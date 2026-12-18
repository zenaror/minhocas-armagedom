#pragma once

#include <cstdio>

enum class VitaPerfLog { video, audio, update_clocks, count };

FILE *vita_open_perf_log(VitaPerfLog log, bool allow_async = false);
bool vita_perf_log_is_async(VitaPerfLog log, FILE *file);
void vita_close_perf_log(VitaPerfLog log, FILE *file);
bool vita_export_perf_logs();
void vita_close_video_perf_log();
