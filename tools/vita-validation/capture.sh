#!/usr/bin/env bash
set -euo pipefail
if (( $# < 3 )); then
    echo "Usage: $0 audio|camera SECONDS OUTPUT [command args...]" >&2
    exit 2
fi
kind=$1
seconds=$2
output=$3
shift 3
mkdir -p "$(dirname "$output")"
case "$kind" in
    audio)
        source_name=${VITA_AUDIO_SOURCE:-alsa_input.usb-Sonos_Electronics_Inc._Sonos_USB-C_Line-in_Adapter-00.analog-stereo}
        args=(-f pulse -i "$source_name" -ar 48000 -ac 2)
        ;;
    camera)
        args=(-f v4l2 -framerate 30 -i "${VITA_CAMERA:-/dev/video0}" -c:v libx264 -preset ultrafast -crf 18)
        ;;
    *) echo "Unknown capture type: $kind" >&2; exit 2 ;;
esac
ffmpeg -n -loglevel error "${args[@]}" -t "$seconds" "$output" &
capture_pid=$!
stop_capture() {
    if kill -0 "$capture_pid" 2>/dev/null; then
        kill -INT "$capture_pid" 2>/dev/null || true
    fi
    wait "$capture_pid" || true
}
trap stop_capture EXIT
if (( $# )); then
    "$@"
fi
wait "$capture_pid"
trap - EXIT
