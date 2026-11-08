#!/usr/bin/env bash
# scripts/monitor.sh — canonical serial-console entry for reflow_oven.
#
# Usage: scripts/monitor.sh
#   Streams the ST-Link/V2-1 VCP serial console at 115200 8N1.
#   Device: /dev/ttyACM0, falling back to /dev/ttyUSB0 (override: MONITOR_DEV).
#   The image has no screen/minicom — stty + cat only. Ctrl-c exits cleanly
#   and restores the original tty settings.
#
# Every human/agent/CI invocation goes through this script; on the host it
# re-execs inside the workspace container (see the guard below).

set -euo pipefail

# --- container guard (identical in every scripts/*.sh) ----------------------
# Outside the sanctioned workspace container, re-exec inside it; inside the
# container WS_WORKSPACE=stm32 is set by run.sh and the real work runs below.
if [ "${WS_WORKSPACE:-}" != "stm32" ]; then
  exec ~/ws/ws-workspaces/stm32/run.sh "scripts/$(basename "$0") $*"
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$(dirname "$SCRIPT_DIR")"

usage() {
  echo "usage: scripts/monitor.sh   (override device with MONITOR_DEV=/dev/ttyXXX)" >&2
}

if [ "$#" -ne 0 ]; then
  echo "monitor.sh: unexpected argument '$1'" >&2
  usage
  exit 2
fi

# --- serial device detection ------------------------------------------------
dev="${MONITOR_DEV:-}"
if [ -z "$dev" ]; then
  for d in /dev/ttyACM0 /dev/ttyUSB0; do
    [ -e "$d" ] && { dev="$d"; break; }
  done
fi
if [ -z "$dev" ] || [ ! -e "$dev" ]; then
  echo "monitor.sh: error: no serial device found (looked for /dev/ttyACM0, /dev/ttyUSB0)" >&2
  echo "monitor.sh:   hint: connect the ST-Link/V2-1 VCP, or set MONITOR_DEV=/dev/ttyXXX" >&2
  exit 1
fi

saved="$(stty -F "$dev" -g 2>/dev/null)" \
  || { echo "monitor.sh: error: cannot read tty settings for $dev (permissions?)" >&2; exit 1; }
restore() { stty -F "$dev" "$saved" 2>/dev/null || true; }
trap 'restore' EXIT
trap 'restore; echo; echo "[monitor] closed ($dev)."; exit 0' INT TERM

stty -F "$dev" 115200 raw -echo -echoe -echok \
  || { echo "monitor.sh: error: cannot configure $dev at 115200 baud" >&2; exit 1; }

echo "[monitor] streaming $dev at 115200 8N1 (raw) — ctrl-c to exit"
cat "$dev" || true
echo
echo "[monitor] stream ended ($dev)."
