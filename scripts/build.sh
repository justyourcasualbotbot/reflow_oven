#!/usr/bin/env bash
# scripts/build.sh — canonical build entry for reflow_oven.
#
# Usage: scripts/build.sh [debug|release]        (default: debug)
#   1. cmake --preset <preset>
#   2. cmake --build build/<preset>
#   3. when the target toolchain (arm-none-eabi) is present: run the
#      size-report target and print flash/RAM totals (flash = text + data,
#      RAM = data + bss) for a target (ARM) ELF.
# Unknown preset -> usage on stderr, exit 2.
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
  echo "usage: scripts/build.sh [debug|release]   (default: debug)" >&2
}

if [ "$#" -gt 1 ]; then
  echo "build.sh: too many arguments" >&2
  usage
  exit 2
fi

preset="${1:-debug}"
case "$preset" in
  debug|release) ;;
  -h|--help) usage; exit 0 ;;
  *)
    echo "build.sh: unknown preset '$preset' (expected debug|release)" >&2
    usage
    exit 2 ;;
esac

# ARM (target) ELF check: ELF magic 7f454c46, e_machine == EM_ARM (0x0028).
is_arm_elf() {
  [ -f "$1" ] || return 1
  [ "$(od -An -tx1 -N4 "$1" 2>/dev/null | tr -d ' ')" = "7f454c46" ] || return 1
  [ "$(od -An -tx1 -j18 -N2 "$1" 2>/dev/null | tr -d ' ')" = "2800" ]
}

# --- stale build-dir guard --------------------------------------------------
# build/<preset> is shared between the host checkout and the container's /work
# mount. A CMakeCache.txt generated in the other environment poisons configure
# ("The source /work/CMakeLists.txt does not match the source ... used to
# generate cache"). Build dirs are disposable (gitignored): drop the stale one
# and configure fresh. (test.sh / lint.sh build through this script, so every
# canonical build path is covered.)
cache="build/$preset/CMakeCache.txt"
if [ -f "$cache" ]; then
  cached_home="$(sed -n 's/^CMAKE_HOME_DIRECTORY:[^=]*=//p' "$cache" | head -n 1)"
  if [ "$cached_home" != "$(pwd)" ] && [ "$cached_home" != "$(pwd -P)" ]; then
    echo "[build] note: build/$preset was configured for '${cached_home:-<unknown>}' (different environment) — removing it and configuring fresh"
    if ! rm -rf "build/$preset"; then
      # Stale files may belong to the other environment (e.g. container uid
      # 65534 on the bind mount) and be undeletable from here. The sanctioned
      # container entry can always remove them: retry the cleanup there, then
      # continue this build in the current environment.
      cleaned=0
      runsh=""
      for r in "${WS_ROOT:-$HOME/ws}/ws-workspaces/stm32/run.sh" "$HOME/ws/ws-workspaces/stm32/run.sh"; do
        [ -f "$r" ] && { runsh="$r"; break; }
      done
      if [ -n "$runsh" ]; then
        echo "[build] note: retrying the stale build/$preset cleanup through the workspace container"
        if bash "$runsh" "rm -rf build/$preset" && [ ! -e "build/$preset" ]; then
          cleaned=1
        fi
      fi
      if [ "$cleaned" -ne 1 ]; then
        echo "build.sh: error: cannot remove stale build/$preset (files owned by the other environment; workspace-container cleanup failed too)" >&2
        echo "build.sh:   remedy: remove it manually (e.g. 'sudo rm -rf build/$preset' — build dirs are disposable) and re-run" >&2
        exit 1
      fi
    fi
  fi
fi

echo "[build] configure: cmake --preset $preset"
cmake --preset "$preset"
echo "[build] build:     cmake --build build/$preset"
cmake --build "build/$preset"

# --- size report (flash/RAM) when the target toolchain is present -----------
if command -v arm-none-eabi-size >/dev/null 2>&1; then
  echo "[build] size-report: flash = text + data, RAM = data + bss"
  cmake --build "build/$preset" --target size-report
  elf="build/$preset/reflow_app"
  if is_arm_elf "$elf"; then
    arm-none-eabi-size --format=berkeley "$elf" | awk 'NR==2 {printf "[build] flash = %d bytes (text+data), RAM = %d bytes (data+bss)\n", $1 + $3, $2 + $3}'
  fi
else
  echo "[build] note: arm-none-eabi-size not on PATH — size report skipped (host-only build)" >&2
fi

echo "[build] OK ($preset)"
