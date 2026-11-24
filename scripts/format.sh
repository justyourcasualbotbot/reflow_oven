#!/usr/bin/env bash
# scripts/format.sh — canonical formatting entry for reflow_oven (clang-format).
#
# Usage: scripts/format.sh [--check]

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
    echo "usage: scripts/format.sh [--check]" >&2
}

check=0
for arg in "$@"; do
    case "$arg" in
        --check) check=1 ;;
        -h|--help) usage; exit 0 ;;
        *)
            echo "format.sh: unknown argument '$arg'" >&2
            usage
            exit 2 ;;
    esac
done

command -v clang-format >/dev/null 2>&1 || {
    echo "format.sh: error: clang-format not found on PATH" >&2
    exit 2
}

mapfile -t files < <(
    find app src include config boards tests libs/base \
        -type f \( -name '*.c' -o -name '*.h' \) 2>/dev/null | sort -u
)

if [ "${#files[@]}" -eq 0 ]; then
    echo "[format] no .c/.h files found"
    exit 0
fi

if [ "$check" -eq 1 ]; then
    echo "[format] --check: clang-format --dry-run --Werror (${#files[@]} file(s))"
    set +e
    clang-format --dry-run --Werror "${files[@]}"
    rc=$?
    set -e
    if [ "$rc" -ne 0 ]; then
        echo "[format] FAIL: run 'scripts/format.sh' to fix" >&2
        exit 1
    fi
    echo "[format] OK: all ${#files[@]} file(s) formatted"
else
    echo "[format] clang-format -i (${#files[@]} file(s))"
    clang-format -i "${files[@]}"
    echo "[format] OK: formatted ${#files[@]} file(s)"
fi
