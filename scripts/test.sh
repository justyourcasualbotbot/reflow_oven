#!/usr/bin/env bash
# scripts/test.sh — canonical test entry for reflow_oven.
#
# Usage: scripts/test.sh [--on-target | --sim | --sim-demo | --sim-run [args] | --sim-ui [args] | --link [args]]
#   Host tier (default): builds host-debug, host-release, host-disco-debug and host-asan (address
#   and undefined-behaviour sanitizers) and runs the
#   Unity CTest suites for each. Base libraries are tested in their own repositories.
#   --on-target: additionally probes/flashes target-debug ELF via OpenOCD when attached.
#   --sim:       builds host-debug and launches the interactive human simulation harness.
#   --sim-demo:  builds host-debug and runs the non-interactive guided simulation trace.
#   --sim-run:   runs the real application on a simulated oven and prints the reflow run. The
#                arguments after it go to the simulator, for example: sac305 button=100
#   --sim-ui:    the same simulated oven in the browser; prints the address to open. Add --board to
#                watch the real board instead (view only), --board --control to command it as well,
#                --help for the other options. --stop ends it from another terminal.
#   --link:      watch and command the real board from this terminal. Type start sac305, abort,
#                override 190, role admin, ... or quit. StartRun switches the heater output on.

set -euo pipefail

# The page is served from here, not from the build container, because that has no open ports.
# build.sh enters the container by itself.
if [ "${1:-}" = "--sim-ui" ]; then
    shift
    cd "$(dirname "$0")/.."
    [ "${1:-}" = "--stop" ] || scripts/build.sh host-debug
    exec python3 -B tests/sim/ui/bridge.py "$@"
fi
if [ "${1:-}" = "--link" ]; then
    shift
    cd "$(dirname "$0")/.."
    scripts/build.sh host-debug
    exec ./build/host-debug/reflow_link "$@"
fi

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
    echo "usage: scripts/test.sh [--on-target | --sim | --sim-demo | --sim-run [args] | --sim-ui [args] | --link [args]]" >&2
}

if [ "${1:-}" = "--sim-run" ]; then
    shift
    scripts/build.sh host-debug
    exec ./build/host-debug/reflow_run_sim "$@"
fi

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

for p in host-debug host-release host-disco-debug host-asan; do
    scripts/build.sh "$p"
    echo "[test] ctest --preset $p"
    ctest --preset "$p"
done

echo "[test] host tier: project suites green (base libraries are tested by their own repos)"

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
