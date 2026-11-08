#!/usr/bin/env bash
# scripts/test.sh — canonical test entry for reflow_oven.
#
# Usage: scripts/test.sh [--on-target]
#   host tier (always):   build both presets (via scripts/build.sh), then run
#                         ctest for both — debug and release.
#   --on-target:          additionally attempt the on-target smoke via OpenOCD
#                         against the workspace config. Missing hardware (or a
#                         missing OpenOCD) is a graceful note, never a failure.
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
  echo "usage: scripts/test.sh [--on-target]" >&2
}

on_target=0
for arg in "$@"; do
  case "$arg" in
    --on-target) on_target=1 ;;
    -h|--help) usage; exit 0 ;;
    *)
      echo "test.sh: unknown argument '$arg'" >&2
      usage
      exit 2 ;;
  esac
done

# ARM (target) ELF check: ELF magic 7f454c46, e_machine == EM_ARM (0x0028).
is_arm_elf() {
  [ -f "$1" ] || return 1
  [ "$(od -An -tx1 -N4 "$1" 2>/dev/null | tr -d ' ')" = "7f454c46" ] || return 1
  [ "$(od -An -tx1 -j18 -N2 "$1" 2>/dev/null | tr -d ' ')" = "2800" ]
}

# --- host tier: build both presets, run ctest for both ----------------------
for p in debug release; do
  scripts/build.sh "$p"
done
for p in debug release; do
  echo "[test] ctest --preset $p"
  ctest --preset "$p"
done
echo "[test] host tier: debug + release suites green"

# --- on-target tier (optional; graceful when hardware is absent) ------------
if [ "$on_target" -eq 1 ]; then
  cfg=""
  for c in "${OPENOCD_CFG:-}" \
           "${WS_ROOT:-$HOME/ws}/ws-workspaces/stm32/openocd_stm32f7.cfg" \
           "$HOME/ws/ws-workspaces/stm32/openocd_stm32f7.cfg"; do
    [ -n "$c" ] && [ -f "$c" ] && { cfg="$c"; break; }
  done

  if ! command -v openocd >/dev/null 2>&1; then
    echo "[test] on-target: NOTE — openocd not on PATH; on-target smoke skipped (not a failure)" >&2
  elif [ -z "$cfg" ]; then
    echo "[test] on-target: NOTE — OpenOCD config not found (set OPENOCD_CFG); on-target smoke skipped (not a failure)" >&2
  else
    echo "[test] on-target: probing target via OpenOCD ($cfg)"
    if ! probe_out="$(openocd -f "$cfg" -c 'init; targets; reset run; shutdown' 2>&1)"; then
      echo "[test] on-target: NOTE — no device attached (OpenOCD probe failed); on-target smoke skipped (not a failure)" >&2
      printf '%s\n' "$probe_out" | tail -n 8 | sed 's/^/[test]   openocd: /' >&2
    else
      printf '%s\n' "$probe_out" | sed 's/^/[test]   /'
      # Newest ARM ELF under build/ (target build); without one the smoke is
      # probe-only — host presets do not produce a flashable image.
      elf=""
      for cand in build/*/reflow_app; do
        [ -f "$cand" ] || continue
        is_arm_elf "$cand" || continue
        if [ -z "$elf" ] || [ "$cand" -nt "$elf" ]; then elf="$cand"; fi
      done
      if [ -n "$elf" ]; then
        echo "[test] on-target: device detected — programming $elf (verify reset exit)"
        openocd -f "$cfg" -c "program $elf verify reset exit" \
          || { echo "test.sh: on-target smoke FAILED: could not program $elf" >&2; exit 1; }
        echo "[test] on-target: OK — $elf programmed (verified), reset and running"
      else
        echo "[test] on-target: device detected, but no ARM ELF under build/ — probe-only smoke (not a failure)"
      fi
    fi
  fi
fi

echo "[test] OK"
