#!/usr/bin/env bash
# scripts/monitor.sh — canonical serial-console entry for reflow_oven (115200 8N1).

set -euo pipefail

if [ "${WS_WORKSPACE:-}" != "stm32" ]; then
    ws_root="${WS_ROOT:-$HOME/ws}"
    cmd="scripts/$(basename "$0")"
    for arg in "$@"; do
        cmd+=" $(printf '%q' "$arg")"
    done
    exec "$ws_root/ws-workspaces/stm32/run.sh" "$cmd"
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$(dirname "$SCRIPT_DIR")"

if [ "$#" -ne 0 ]; then
    echo "usage: scripts/monitor.sh   (override device with MONITOR_DEV=/dev/ttyXXX)" >&2
    exit 2
fi

dev="${MONITOR_DEV:-}"
if [ -z "$dev" ]; then
    for d in /dev/ttyACM0 /dev/ttyUSB0; do
        [ -e "$d" ] && { dev="$d"; break; }
    done
fi
if [ -z "$dev" ] || [ ! -e "$dev" ]; then
    echo "monitor.sh: error: no serial device found (/dev/ttyACM0 or /dev/ttyUSB0)" >&2
    exit 1
fi

saved="$(stty -F "$dev" -g 2>/dev/null)" || {
    echo "monitor.sh: error: cannot read tty settings for $dev" >&2
    exit 1
}
restore() { stty -F "$dev" "$saved" 2>/dev/null || true; }
trap 'restore' EXIT
close() {
    trap '' INT TERM HUP
    kill $(jobs -p) 2>/dev/null || true
    wait || true
    { echo; echo "[monitor] closed ($dev)."; } 2>/dev/null || true
    exit 0
}
trap 'close' INT TERM HUP

stty -F "$dev" 115200 raw -echo -echoe -echok
echo "[monitor] streaming $dev at 115200 8N1 (raw) — ctrl-c to exit"
# bash runs a trap only between commands, so cat must not be the one it waits in: a stopped
# monitor would keep reading the port, and the next one would lose data to it.
cat "$dev" &
wait "$!" || true
echo "monitor.sh: error: $dev closed; is the board still plugged in?" >&2
exit 1
