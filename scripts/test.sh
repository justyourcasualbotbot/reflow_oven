#!/usr/bin/env bash
# scripts/test.sh — canonical test entry for reflow_oven.
#
# Usage: scripts/test.sh [--on-target | --sim | --sim-demo]
#   Host tier (default): builds host-debug & host-release, runs Unity CTest suites
#   for both, and runs standalone host test suites for workshop base libraries.
#   --on-target: additionally probes/flashes target-debug ELF via OpenOCD when attached.
#   --sim:       builds host-debug and launches the interactive human simulation harness.
#   --sim-demo:  builds host-debug and runs the non-interactive guided simulation trace.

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
    echo "usage: scripts/test.sh [--on-target | --sim | --sim-demo]" >&2
}

on_target=0
sim_mode=""
for arg in "$@"; do
    case "$arg" in
        --on-target) on_target=1 ;;
        --sim) sim_mode="interactive" ;;
        --sim-demo) sim_mode="demo" ;;
        -h|--help) usage; exit 0 ;;
        *)
            echo "test.sh: unknown argument '$arg'" >&2
            usage
            exit 2 ;;
    esac
done

if [ -n "$sim_mode" ]; then
    scripts/build.sh host-debug
    if [ "$sim_mode" = "demo" ]; then
        exec ./build/host-debug/reflow_sim --demo
    fi
    exec ./build/host-debug/reflow_sim
fi

for p in host-debug host-release host-disco-debug; do
    scripts/build.sh "$p"
    echo "[test] ctest --preset $p"
    ctest --preset "$p"
done

# Standalone workshop base-library suites (built out-of-tree under /tmp).
ws_root="${WS_ROOT:-$HOME/ws}"
if [ -d libs/base/ws-error-embedded-c ]; then
    echo "[test] standalone base libs"
    tmp_root="$(mktemp -d)"
    trap 'rm -rf "$tmp_root"' EXIT

    cmake -S libs/base/ws-error-embedded-c -B "$tmp_root/ws-error" -G Ninja >/dev/null
    cmake --build "$tmp_root/ws-error" >/dev/null
    ctest --test-dir "$tmp_root/ws-error" --output-on-failure

    if [ -d libs/base/ws-bus-embedded-c ]; then
        cmake -S libs/base/ws-bus-embedded-c -B "$tmp_root/ws-bus" -G Ninja \
            -DWS_ERROR_DIR="$(pwd)/libs/base/ws-error-embedded-c" >/dev/null
        cmake --build "$tmp_root/ws-bus" >/dev/null
        ctest --test-dir "$tmp_root/ws-bus" --output-on-failure
    fi

    if [ -d libs/base/ws-hal-stm32f7-embedded-c ]; then
        cmsis_args=()
        for base in "$ws_root/ws-libs" "$(pwd)/build/target-debug/_deps" "$(pwd)/build/target-release/_deps"; do
            if [ -d "$base/cmsis_device_f7/Include" ] && [ -d "$base/CMSIS_6/CMSIS/Core/Include" ]; then
                cmsis_args=(-DCMSIS_INCLUDE_DIRS="$base/cmsis_device_f7/Include;$base/CMSIS_6/CMSIS/Core/Include")
                break
            elif [ -d "$base/cmsis_device_f7-src/Include" ] && [ -d "$base/CMSIS_6-src/CMSIS/Core/Include" ]; then
                cmsis_args=(-DCMSIS_INCLUDE_DIRS="$base/cmsis_device_f7-src/Include;$base/CMSIS_6-src/CMSIS/Core/Include")
                break
            fi
        done
        cmake -S libs/base/ws-hal-stm32f7-embedded-c -B "$tmp_root/ws-hal" -G Ninja \
            -DWS_ERROR_DIR="$(pwd)/libs/base/ws-error-embedded-c" \
            "${cmsis_args[@]}" >/dev/null
        cmake --build "$tmp_root/ws-hal" >/dev/null
        ctest --test-dir "$tmp_root/ws-hal" --output-on-failure
    fi
fi

echo "[test] host tier: project + base-lib suites green"

if [ "$on_target" -eq 1 ]; then
    cfg=""
    for c in "${OPENOCD_CFG:-}" \
             "$ws_root/ws-workspaces/stm32/openocd_stm32f7.cfg"; do
        [ -n "$c" ] && [ -f "$c" ] && { cfg="$c"; break; }
    done
    if ! command -v openocd >/dev/null 2>&1; then
        echo "[test] on-target: NOTE — openocd not on PATH; skipped" >&2
    elif [ -z "$cfg" ]; then
        echo "[test] on-target: NOTE — OpenOCD config not found; skipped" >&2
    elif ! probe_out="$(openocd -f "$cfg" -c 'init; targets; reset run; shutdown' 2>&1)"; then
        echo "[test] on-target: NOTE — no device attached; skipped" >&2
        printf '%s\n' "$probe_out" | tail -n 6 | sed 's/^/[test]   openocd: /' >&2
    else
        scripts/build.sh target-debug
        scripts/flash.sh target-debug
    fi
fi

echo "[test] OK"
