#!/usr/bin/env bash
# scripts/flash.sh — canonical flashing entry for reflow_oven.
#
# Usage: scripts/flash.sh [debug|release]        (default: debug)
#   Programs the newest ELF under build/<preset>/ via OpenOCD with the
#   workspace config (/home/botnet/ws/ws-workspaces/stm32/openocd_stm32f7.cfg,
#   or $WS_ROOT/ws-workspaces/stm32/openocd_stm32f7.cfg inside the container;
#   override with OPENOCD_CFG):
#       openocd -f <cfg> -c "program <elf> verify reset exit"
# Clear errors (exit 1) when no ELF is built or no device is attached;
# unknown preset -> usage on stderr, exit 2.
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
  echo "usage: scripts/flash.sh [debug|release]   (default: debug)" >&2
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

preset="${1:-debug}"
case "$preset" in
  debug|release) ;;
  -h|--help) usage; exit 0 ;;
  *)
    echo "flash.sh: unknown preset '$preset' (expected debug|release)" >&2
    usage
    exit 2 ;;
esac

# ARM (target) ELF check: ELF magic 7f454c46, e_machine == EM_ARM (0x0028).
is_arm_elf() {
  [ -f "$1" ] || return 1
  [ "$(od -An -tx1 -N4 "$1" 2>/dev/null | tr -d ' ')" = "7f454c46" ] || return 1
  [ "$(od -An -tx1 -j18 -N2 "$1" 2>/dev/null | tr -d ' ')" = "2800" ]
}

[ -d "build/$preset" ] || die "build/$preset does not exist — run 'scripts/build.sh $preset' first"

# --- newest ELF under build/$preset/ ---------------------------------------
elf=""
mapfile -t _cands < <(find "build/$preset" -type f \
  -not -path '*/CMakeFiles/*' -not -path '*/_deps/*' 2>/dev/null)
for cand in "${_cands[@]}"; do
  [ "$(od -An -tx1 -N4 "$cand" 2>/dev/null | tr -d ' ')" = "7f454c46" ] || continue
  if [ -z "$elf" ] || [ "$cand" -nt "$elf" ]; then elf="$cand"; fi
done
[ -n "$elf" ] || die "no ELF under build/$preset — run 'scripts/build.sh $preset' first"
is_arm_elf "$elf" || die "$elf is not an ARM ELF (host build?) — flashing needs a target (arm-none-eabi) build"

# --- OpenOCD config + tooling ----------------------------------------------
cfg=""
for c in "${OPENOCD_CFG:-}" \
         "${WS_ROOT:-$HOME/ws}/ws-workspaces/stm32/openocd_stm32f7.cfg" \
         "$HOME/ws/ws-workspaces/stm32/openocd_stm32f7.cfg"; do
  [ -n "$c" ] && [ -f "$c" ] && { cfg="$c"; break; }
done
[ -n "$cfg" ] || die "OpenOCD config not found (tried OPENOCD_CFG, \$WS_ROOT/ws-workspaces/stm32/openocd_stm32f7.cfg) — set OPENOCD_CFG"
command -v openocd >/dev/null 2>&1 \
  || die "openocd not on PATH — flashing needs the target toolchain (run inside the workspace container)"

# --- device probe (clear 'no device' error before programming) -------------
if ! probe_out="$(openocd -f "$cfg" -c 'init; shutdown' 2>&1)"; then
  echo "flash.sh: error: no device attached (OpenOCD could not reach the ST-Link/target)" >&2
  printf '%s\n' "$probe_out" | tail -n 8 | sed 's/^/flash.sh:   openocd: /' >&2
  echo "flash.sh:   hint: connect the STM32F746G-DISCO (on-board ST-Link/V2-1 on /dev/bus/usb) and retry" >&2
  exit 1
fi

echo "[flash] device detected — programming $elf (verify reset exit)"
openocd -f "$cfg" -c "program $elf verify reset exit" \
  || die "programming failed for $elf (see OpenOCD output above)"
echo "[flash] OK: $elf programmed (verified), target reset and running"
