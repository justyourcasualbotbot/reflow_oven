#!/usr/bin/env bash
# scripts/build.sh — canonical build entry for reflow_oven.
#
# Usage: scripts/build.sh [<preset>|all]   (--help lists the presets)
#   Default: host-debug
#   target-drill (bench only, never with mains; not part of "all") proves the watchdog.
#   For target presets: runs size-report and enforces Gate-1 budgets
#   (flash = text + data <= 800 KiB, RAM = data + bss <= 240 KiB).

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

FLASH_BUDGET_BYTES=$((800 * 1024))
RAM_BUDGET_BYTES=$((240 * 1024))

usage() {
    echo "usage: scripts/build.sh [host-debug|host-release|host-disco-debug|host-asan|target-debug|target-release|target-drill|target-disco-debug|target-disco-release|all]" >&2
}

if [ "$#" -gt 1 ]; then
    echo "build.sh: too many arguments" >&2
    usage
    exit 2
fi

req="${1:-host-debug}"
case "$req" in
    host-debug|host-release|host-disco-debug|host-asan|target-debug|target-release|target-drill|target-disco-debug|target-disco-release)
        presets=("$req") ;;
    all)
        presets=(host-debug host-release host-disco-debug host-asan target-debug target-release target-disco-debug target-disco-release) ;;
    -h|--help) usage; exit 0 ;;
    *)
        echo "build.sh: unknown preset '$req'" >&2
        usage
        exit 2 ;;
esac

is_arm_elf() {
    [ -f "$1" ] || return 1
    [ "$(od -An -tx1 -N4 "$1" 2>/dev/null | tr -d ' ')" = "7f454c46" ] || return 1
    [ "$(od -An -tx1 -j18 -N2 "$1" 2>/dev/null | tr -d ' ')" = "2800" ]
}

build_one() {
    local preset="$1"
    local cache="build/$preset/CMakeCache.txt"
    if [ -f "$cache" ]; then
        local cached_home
        cached_home="$(sed -n 's/^CMAKE_HOME_DIRECTORY:[^=]*=//p' "$cache" | head -n 1)"
        if [ "$cached_home" != "$(pwd)" ] && [ "$cached_home" != "$(pwd -P)" ]; then
            echo "[build] removing stale build/$preset (configured for '${cached_home:-<unknown>}')"
            rm -rf "build/$preset"
        fi
    fi

    echo "[build] configure: cmake --preset $preset"
    cmake --preset "$preset"
    echo "[build] build:     cmake --build --preset $preset"
    cmake --build --preset "$preset"

    if [[ "$preset" == target-* ]]; then
        local elf="build/$preset/reflow_app"
        if ! is_arm_elf "$elf"; then
            echo "build.sh: error: expected ARM ELF at $elf" >&2
            exit 1
        fi
        cmake --build "build/$preset" --target size-report
        local flash ram
        read -r flash ram < <(arm-none-eabi-size --format=berkeley "$elf" | awk 'NR==2 {print $1 + $2, $2 + $3}')
        printf '[build] %s: flash = %d / %d bytes (text+data), RAM = %d / %d bytes (data+bss)\n' \
            "$preset" "$flash" "$FLASH_BUDGET_BYTES" "$ram" "$RAM_BUDGET_BYTES"
        if [ "$flash" -gt "$FLASH_BUDGET_BYTES" ]; then
            echo "build.sh: FAIL: flash budget exceeded ($flash > $FLASH_BUDGET_BYTES bytes)" >&2
            exit 1
        fi
        if [ "$ram" -gt "$RAM_BUDGET_BYTES" ]; then
            echo "build.sh: FAIL: RAM budget exceeded ($ram > $RAM_BUDGET_BYTES bytes)" >&2
            exit 1
        fi
    fi
    echo "[build] OK ($preset)"
}

for p in "${presets[@]}"; do
    build_one "$p"
done
