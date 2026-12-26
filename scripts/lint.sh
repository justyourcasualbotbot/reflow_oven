#!/usr/bin/env bash
# scripts/lint.sh — canonical static-analysis entry for reflow_oven (clang-tidy).
#
# Lints all common sources against host-debug (active NUCLEO-F767ZI board) AND
# lints preserved boards/stm32f746g_disco/ against host-disco-debug so neither
# board support package can rot silently.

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
    echo "usage: scripts/lint.sh" >&2
    exit 2
fi

for preset in host-debug host-disco-debug; do
    db="build/$preset/compile_commands.json"
    # Always refresh it: a leftover from before a CMake or deps.json change gives false errors.
    cmake --preset "$preset" >/dev/null || { echo "lint.sh: error: cannot configure $preset" >&2; exit 1; }
    [ -f "$db" ] || { echo "lint.sh: error: $db missing" >&2; exit 1; }
done
command -v clang-tidy >/dev/null 2>&1 || { echo "lint.sh: error: clang-tidy not found" >&2; exit 2; }

run_tidy() {
    local db_dir="$1"
    shift
    local files=("$@")
    if [ "${#files[@]}" -eq 0 ]; then
        return 0
    fi
    echo "[lint] clang-tidy -p $db_dir (${#files[@]} translation unit(s))"
    set +e
    local out
    out="$(clang-tidy -p "$db_dir" \
        --header-filter='.*/(app|src|include|config|boards|tests)/.*' \
        "${files[@]}" 2>&1)"
    local rc=$?
    set -e
    printf '%s\n' "$out"

    local warnings errors
    warnings="$(printf '%s\n' "$out" | grep -c 'warning:' || true)"
    errors="$(printf '%s\n' "$out" | grep -c 'error:' || true)"

    if [ "$rc" -ne 0 ] || [ "$warnings" -gt 0 ] || [ "$errors" -gt 0 ]; then
        echo "[lint] FAIL ($db_dir): $warnings warning(s), $errors error(s) (rc=$rc)" >&2
        exit 1
    fi
}

mapfile -t nucleo_files < <(find app src boards/common boards/nucleo_f767zi tests -type f -name '*.c' | sort)
mapfile -t disco_files < <(find boards/common boards/stm32f746g_disco src/drivers -type f -name '*.c' | sort)

run_tidy "build/host-debug" "${nucleo_files[@]}"
run_tidy "build/host-disco-debug" "${disco_files[@]}"
echo "[lint] OK: 0 findings (both NUCLEO-F767ZI and STM32F746G-DISCO)"
