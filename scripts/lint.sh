#!/usr/bin/env bash
# scripts/lint.sh — canonical static-analysis entry for reflow_oven (clang-tidy).
#
# Five passes: everything against host-debug (active NUCLEO-F767ZI board), the preserved
# boards/stm32f746g_disco/ against host-disco-debug, and the firmware sources of both boards as the
# ARM compiler sees them, because the host passes skip every target-only block. The last pass covers the bench drill.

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

for preset in host-debug host-disco-debug target-debug target-disco-debug target-drill; do
    db="build/$preset/compile_commands.json"
    # Always refresh it: a leftover from before a CMake or deps.json change gives false errors.
    cmake --preset "$preset" >/dev/null || { echo "lint.sh: error: cannot configure $preset" >&2; exit 1; }
    [ -f "$db" ] || { echo "lint.sh: error: $db missing" >&2; exit 1; }
    # Generated headers must exist before anything can be parsed.
    cmake --build --preset "$preset" --target user_types >/dev/null || { echo "lint.sh: error: cannot generate headers for $preset" >&2; exit 1; }
done
command -v clang-tidy >/dev/null 2>&1 || { echo "lint.sh: error: clang-tidy not found" >&2; exit 2; }

# clang needs to be told which target the GCC command lines in the database are for.
arm_args=(--extra-arg=--target=arm-none-eabi --extra-arg=-isystem/usr/lib/arm-none-eabi/include)

run_tidy() {
    local db_dir="$1"
    shift
    local extra=()
    case "$db_dir" in build/target-*) extra=("${arm_args[@]}") ;; esac
    local files=("$@")
    if [ "${#files[@]}" -eq 0 ]; then
        echo "[lint] FAIL ($db_dir): no source files found" >&2
        exit 1
    fi
    echo "[lint] clang-tidy -p $db_dir (${#files[@]} translation unit(s))"
    set +e
    local out
    out="$(clang-tidy -p "$db_dir" \
        --header-filter='.*/(app|src|include|config|boards|tests)/.*' \
        ${extra[@]+"${extra[@]}"} \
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

# find fails here, not silently inside a process substitution, when a directory is renamed.
sources() { find "$@" -type f -name "*.c" | sort; }
nucleo_files="$(sources app src boards/common boards/nucleo_f767zi tests)"
disco_files="$(sources boards/common boards/stm32f746g_disco src/drivers)"
nucleo_fw="$(sources app src boards/common boards/nucleo_f767zi)"
disco_fw="$(sources boards/common boards/stm32f746g_disco src/app)"
drill_fw="$(grep -rl REFLOW_FAULT_DRILL --include="*.c" src boards | sort)"

# Source paths never contain spaces, so splitting on whitespace is safe.
# shellcheck disable=SC2086
{
    run_tidy "build/host-debug" $nucleo_files
    run_tidy "build/host-disco-debug" $disco_files
    run_tidy "build/target-debug" $nucleo_fw
    run_tidy "build/target-disco-debug" $disco_fw
    run_tidy "build/target-drill" $drill_fw
}
echo "[lint] OK: 0 findings (host and target code, both boards)"
