#!/usr/bin/env bash
set -euo pipefail

if (( $# < 1 || $# > 2 )); then
  echo "Usage: $0 VPK [local-gog-directory]" >&2
  exit 2
fi

vpk=$(realpath "$1")
vita3k=${VITA3K_BIN:-/home/rafael/Tools/Vita3K/run-vita3k.sh}
scratch=$(mktemp -d "${TMPDIR:-/tmp}/wa-vita3k.XXXXXXXX")
printf 'Vita3K profile and logs: %s\n' "$scratch"
mkdir -p "$scratch"/{home,data,config,cache,runtime,tmp}
chmod 700 "$scratch/runtime"
cp -- "$vpk" "$scratch/probe.vpk"

guest_dir="$scratch/data/Vita3K/Vita3K/ux0/data/WormsArmageddon"
mkdir -p "$guest_dir"
if [[ ${WA_VITA_CAPTURE_AUDIO:-0} == 1 ]]; then
  touch "$guest_dir/capture-audio"
fi
if [[ ${WA_VITA_TRACE_RUNTIME:-0} == 1 ]]; then
  touch "$guest_dir/trace-runtime"
fi
if [[ ${WA_VITA_PERF:-0} == 1 ]]; then
  touch "$guest_dir/perf-log"
  if [[ ${WA_VITA_PERF_EXPORT_MCP:-0} == 1 ]]; then
    export_dir="$guest_dir/../PluginDevVita/WormsArmageddon"
    mkdir -p "$export_dir"
    touch "$export_dir/perf-export-mcp"
  fi
  if [[ ${WA_VITA_PERF_PALETTE_SPANS:-0} == 1 ]]; then
    touch "$guest_dir/perf-palette-spans"
  fi
  if [[ ${WA_VITA_PERF_FRAME_TRACE:-0} == 1 ]]; then
    touch "$guest_dir/perf-frame-trace"
    if [[ ${WA_VITA_PERF_MATCH_CALLS:-0} == 1 ]]; then
      touch "$guest_dir/perf-match-calls"
      if [[ ${WA_VITA_PERF_UPDATE_CLOCKS:-0} == 1 ]]; then
        touch "$guest_dir/perf-update-clocks"
      fi
    fi
  fi
  if [[ ${WA_VITA_PERF_SPRITE_SPANS:-0} == 1 ]]; then
    touch "$guest_dir/perf-sprite-spans"
  fi
  if [[ ${WA_VITA_PERF_OPAQUE_ROWS:-0} == 1 ]]; then
    touch "$guest_dir/perf-opaque-rows"
  fi
  if [[ ${WA_VITA_PERF_SPRITE_LAYOUT:-0} == 1 ]]; then
    touch "$guest_dir/perf-sprite-layout"
  fi
  if [[ ${WA_VITA_PERF_FAST_PRESENT:-0} == 1 ]]; then
    touch "$guest_dir/perf-fast-present"
  fi
  if [[ ${WA_VITA_PERF_DIRECT_SURFACE:-0} == 1 ]]; then
    touch "$guest_dir/perf-direct-surface"
  fi
  if [[ ${WA_VITA_PERF_SILENT:-0} == 1 ]]; then
    touch "$guest_dir/perf-silent-output"
  fi
fi
if (( $# == 2 )); then
  game_dir=$(realpath "$2")
  test -f "$game_dir/WA.exe"
  ln -s -- "$game_dir" "$guest_dir/game"
fi

cd "$scratch"
ulimit -c 0
unset VK_DRIVER_FILES SDL_VIDEODRIVER WAYLAND_DISPLAY
export HOME="$scratch/home" XDG_DATA_HOME="$scratch/data" XDG_CONFIG_HOME="$scratch/config"
export XDG_CACHE_HOME="$scratch/cache" XDG_RUNTIME_DIR="$scratch/runtime" XAUTHORITY="$scratch/xauthority"
export SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe
export SHARUN_ALLOW_SYS_VKICD=1 VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json

if [[ ${WA_VITA_CAPTURE_FRAME:-0} == 1 ]]; then
  command -v import >/dev/null
fi
rc=0
timeout -k 4s "${WA_VITA_TIMEOUT:-45s}" xvfb-run -a -f "$XAUTHORITY" -e "$scratch/xvfb.log" \
  -s '-screen 0 1280x800x24 -nolisten tcp' bash -c '
    set -eu
    printf "%s\n" "$DISPLAY" > "$PWD/display"
    if [[ ${WA_VITA_CAPTURE_FRAME:-0} != 1 ]]; then
      exec bwrap "$@"
    fi
    bwrap "$@" &
    emulator_pid=$!
    presentation="$PWD/data/Vita3K/Vita3K/ux0/data/WormsArmageddon/presentation.log"
    while kill -0 "$emulator_pid" 2>/dev/null; do
      if [[ -s $presentation ]]; then
        sleep 0.2
        import -window root "$PWD/first-frame.png" || true
        break
      fi
      sleep 0.2
    done
    wait "$emulator_pid"
  ' _ --die-with-parent --unshare-pid --ro-bind / / --bind "$scratch/tmp" /tmp \
  --ro-bind /tmp/.X11-unix /tmp/.X11-unix --bind "$scratch" "$scratch" --dev /dev --proc /proc \
  --unshare-net --chdir "$scratch" "$vita3k" --frontend sdl -B Vulkan "$scratch/probe.vpk" \
  > "$scratch/emulator.log" 2>&1 || rc=$?

printf 'Vita3K status: %s\n' "$rc"
for file in "$guest_dir"/{startup,runtime,presentation,audio-device}.log "$scratch/emulator.log"; do
  if [[ -f $file ]]; then
    printf '\n%s\n' "$file"
    tail -20 "$file"
  fi
done
exit "$rc"
