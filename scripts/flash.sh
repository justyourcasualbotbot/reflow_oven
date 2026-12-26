#!/usr/bin/env bash
# scripts/flash.sh — canonical flashing entry for reflow_oven.
#
# Usage: scripts/flash.sh [target-debug|target-release]   (default: target-debug)
# Uses $WS_ROOT/ws-workspaces/stm32/openocd_stm32f7.cfg (override: OPENOCD_CFG).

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

usage() {
    echo "usage: scripts/flash.sh [target-debug|target-release|target-drill|target-disco-debug|target-disco-release]   (default: target-debug)" >&2
}

die() {
    echo "flash.sh: error: $*" >&2
    exit 1
}

if [ "$#" -gt 1 ]; then
    echo "flash.sh: too many arguments" >&2
    usage
    exit 2
fi

preset="${1:-target-debug}"
case "$preset" in
    target-debug|target-release|target-drill|target-disco-debug|target-disco-release) ;;
    -h|--help) usage; exit 0 ;;
    *)
        echo "flash.sh: unknown target preset '$preset' (expected target-debug|target-release|target-drill|target-disco-debug|target-disco-release)" >&2
        usage
        exit 2 ;;
esac

is_arm_elf() {
    [ -f "$1" ] || return 1
    [ "$(od -An -tx1 -N4 "$1" 2>/dev/null | tr -d ' ')" = "7f454c46" ] || return 1
    [ "$(od -An -tx1 -j18 -N2 "$1" 2>/dev/null | tr -d ' ')" = "2800" ]
}

elf="build/$preset/reflow_app"
[ -f "$elf" ] || die "$elf not found — run 'scripts/build.sh $preset' first"
is_arm_elf "$elf" || die "$elf is not an ARM ELF"

ws_root="${WS_ROOT:-$HOME/ws}"
cfg=""
for c in "${OPENOCD_CFG:-}" "$ws_root/ws-workspaces/stm32/openocd_stm32f7.cfg"; do
    [ -n "$c" ] && [ -f "$c" ] && { cfg="$c"; break; }
done
[ -n "$cfg" ] || die "OpenOCD config not found (set OPENOCD_CFG or check \$WS_ROOT/ws-workspaces/stm32/)"
command -v openocd >/dev/null 2>&1 || die "openocd not on PATH"

if ! probe_out="$(openocd -f "$cfg" -c 'init; shutdown' 2>&1)"; then
    # ST-Link runs from USB, the STM32 may not: tell "no board" apart from "board without power".
    volts="$(sed -n 's/.*Target voltage: \([0-9.]*\).*/\1/p' <<<"$probe_out" | head -n 1)"
    if [ -n "$volts" ] && awk -v v="$volts" 'BEGIN { exit !(v < 2.7) }'; then
        echo "flash.sh: error: ST-Link found, but the STM32 has no power (target voltage $volts V, expected about 3.3 V)" >&2
        echo "flash.sh:   JP3 on E5V: unplug USB, switch the bench supply on, check green LD6, then plug USB back in." >&2
        echo "flash.sh:   LD6 already on: check that JP5 (IDD) is fitted." >&2
    elif [ -n "$volts" ]; then
        echo "flash.sh: error: ST-Link found and the STM32 has power ($volts V), but it does not respond" >&2
    else
        echo "flash.sh: error: no device attached (OpenOCD could not reach ST-Link)" >&2
    fi
    printf '%s\n' "$probe_out" | tail -n 8 | sed 's/^/flash.sh:   openocd: /' >&2
    exit 1
fi

echo "[flash] programming $elf (verify reset exit)"
openocd -f "$cfg" -c "program $elf verify reset exit" || die "programming failed for $elf"
echo "[flash] OK: $elf programmed and running"
