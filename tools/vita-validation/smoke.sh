#!/usr/bin/env bash
set -euo pipefail
if (( $# < 1 )); then
    echo "Usage: $0 OUTPUT [validation command args...]" >&2
    exit 2
fi
exec "$(dirname "$0")/capture.sh" camera "${VITA_CAPTURE_SECONDS:-200}" "$@"
