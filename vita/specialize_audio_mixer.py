"""Attach Vita-specific mixer paths to the pinned host mixer."""
from pathlib import Path
import sys


def specialize_repeated_gain(source):
    replacements = (
        ("const int32_t MAX_AUDIO_CHANNELS = 256;",
         "const int32_t MAX_AUDIO_CHANNELS = 256;\n"
         "// Mirrors only gain already applied to the local player. Every write is\n"
         "// serialized by g_api_mutex, including Play and ring rescheduling.\n"
         "std::optional<float> vita_applied_gain[MAX_AUDIO_CHANNELS];"),
        ("        p.volume = job.volume;",
         "        p.volume = job.volume;\n"
         "        vita_applied_gain[job.id] = job.volume;"),
        ("            p.volume = volume;",
         "            p.volume = volume;\n"
         "            vita_applied_gain[id] = volume;"),
        ('    audio_check_unlocked("setting a player\'s volume");\n'
         "    if (g_ops)\n"
         "        return;\n"
         "    std::lock_guard<std::mutex> render(g_render_mutex);\n"
         "    g_players[id].volume = gain;",
         '    audio_check_unlocked("setting a player\'s volume");\n'
         "    if (g_ops)\n"
         "        return;\n"
         "    auto &published = vita_applied_gain[id];\n"
         "    if (__atomic_load_n(&vita_audio_gain_elision, __ATOMIC_RELAXED) &&\n"
         "            published && memcmp(&*published, &gain, sizeof gain) == 0) {\n"
         "        __atomic_fetch_add(&vita_audio_gain_skips, 1u, __ATOMIC_RELAXED);\n"
         "        return;\n"
         "    }\n"
         "    std::lock_guard<std::mutex> render(g_render_mutex);\n"
         "    g_players[id].volume = gain;\n"
         "    published = gain;"),
    )
    for original, replacement in replacements:
        if source.count(original) != 1:
            raise ValueError(f"unexpected mixer gain assignment: {original}")
        source = source.replace(original, replacement)
    return ('#include <optional>\n#include <cstdint>\n'
            'extern "C" { extern int vita_audio_gain_elision; extern uint32_t vita_audio_gain_skips; }\n'
            + source)


def specialize_play_peak(source):
    start = source.index('extern "C" void host_audio_play(const HostAudioPlay *p)')
    end = source.index("\n}", start)
    body = source[start:end]
    lock = "    std::lock_guard<std::mutex> api(g_api_mutex);"
    scan_start = body.index("    double peak = 0.0;")
    scan_end = body.index("\n\n    Job job;", scan_start)
    scan = body[scan_start:scan_end]
    prefix, suffix = "    double peak = 0.0;\n    {\n", "\n    }"
    if not scan.startswith(prefix) or not scan.endswith(suffix):
        raise ValueError("unexpected mixer Play peak scan")
    baseline = scan[len(prefix):-len(suffix)]
    baseline = "".join("    " + line for line in baseline.splitlines(keepends=True))
    body = (body[:scan_start] +
            "    if (peak_mode) vita_note_audio_peak_bytes(p->bytes);\n"
            "    double peak = 0.0;\n"
            "    {\n"
            "        VitaPerfScope scan(VitaPerfPhase::audio_peak_scan, peak_mode != 0);\n"
            "        if (peak_mode == 1) {\n"
            "            peak = vita_pcm_peak(static_cast<const uint8_t *>(p->pcm), p->bytes, p->bits);\n"
            "        } else {\n" + baseline + "\n        }\n    }" +
            body[scan_end:])
    if body.count(lock) != 1:
        raise ValueError("unexpected mixer Play lock")
    body = body.replace(lock,
        "    const int peak_mode = vita_audio_play_peak_mode;\n"
        "    VitaPerfScope play(VitaPerfPhase::audio_play, peak_mode != 0);\n" + lock)
    include_dir = Path(__file__).resolve().parent
    return (f'#include "{include_dir / "audio_pcm_peak.h"}"\n'
            f'#include "{include_dir / "performance.h"}"\n'
            "void vita_note_audio_peak_bytes(uint32_t bytes);\n" + source[:start] + body + source[end:])


def specialize(source):
    source = specialize_play_peak(specialize_repeated_gain(source))
    replacements = (
        ("float *l, float *r) {", "float *l, float *r, VitaLanczosCache *cache) {"),
        ("const float frac = float(pos - i);",
         "const float frac = float(pos - i);\n"
         "    const auto *weights = cache ? &cache->weights(frac, lanczos3) : nullptr;"),
        ("const float w = lanczos3(frac - float(k));",
         "const float w = weights ? (*weights)[k + 2] : lanczos3(frac - float(k));"),
        ("uint32_t frames) {\n    for (uint32_t i = 0; i < frames && p.playing; ++i) {",
         "uint32_t frames, VitaLanczosCache *cache) {\n"
         "    for (uint32_t i = 0; i < frames && p.playing; ++i) {"),
        ("sample_at(s, p.pos, &l, &r);", "sample_at(s, p.pos, &l, &r, cache);"),
        ("for (auto &entry : g_players) {\n            if (entry.second.playing)",
         "VitaLanczosCache *cache = nullptr;\n"
         "        if (!g_music && vita_audio_lanczos_enabled()) {\n"
         "            static VitaLanczosCache weights_cache;\n"
         "            uint32_t fpscr;\n"
         '            __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));\n'
         "            if (weights_cache.prepare(fpscr)) {\n"
         "                cache = &weights_cache;\n"
         "                vita_note_cached_audio_block();\n"
         "            }\n"
         "        }\n"
         "        for (auto &entry : g_players) {\n"
         "            if (entry.second.playing)"),
        ("render_player(entry.first, entry.second, left, right, frames);",
         "render_player(entry.first, entry.second, left, right, frames, cache);"),
    )
    for original, replacement in replacements:
        if source.count(original) != 1:
            raise ValueError(f"unexpected mixer signature: {original}")
        source = source.replace(original, replacement)
    header = Path(__file__).resolve().with_name("audio_lanczos_cache.h")
    return f'#include "{header.as_posix()}"\n' + source


if __name__ == "__main__":
    original, output = map(Path, sys.argv[1:])
    source = specialize(original.read_text())
    if not output.exists() or output.read_text() != source:
        output.write_text(source)
