#!/usr/bin/env bash
# scripts/lint.sh — canonical static-analysis entry for reflow_oven (clang-tidy).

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

db="build/host-debug/compile_commands.json"
if [ ! -f "$db" ]; then
    echo "[lint] $db missing — building host-debug first"
    scripts/build.sh host-debug
fi
[ -f "$db" ] || { echo "lint.sh: error: $db missing" >&2; exit 1; }
command -v clang-tidy >/dev/null 2>&1 || { echo "lint.sh: error: clang-tidy not found" >&2; exit 2; }

mapfile -t files < <(find app src boards tests -type f -name '*.c' | sort)
if [ "${#files[@]}" -eq 0 ]; then
    echo "[lint] no .c files found — nothing to lint"
    exit 0
fi

echo "[lint] clang-tidy -p build/host-debug (${#files[@]} translation unit(s))"
set +e
out="$(clang-tidy -p build/host-debug \
    --header-filter='.*/(app|src|include|config|boards|tests)/.*' \
    "${files[@]}" 2>&1)"
rc=$?
set -e
printf '%s\n' "$out"

warnings="$(printf '%s\n' "$out" | grep -c 'warning:' || true)"
errors="$(printf '%s\n' "$out" | grep -c 'error:' || true)"

if [ "$rc" -ne 0 ] || [ "$warnings" -gt 0 ] || [ "$errors" -gt 0 ]; then
    echo "[lint] FAIL: $warnings warning(s), $errors error(s) (rc=$rc)" >&2
    exit 1
fi
echo "[lint] OK: 0 findings"
