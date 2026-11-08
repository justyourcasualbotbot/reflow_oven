#!/usr/bin/env bash
# scripts/lint.sh — canonical static-analysis entry for reflow_oven.
#
# Usage: scripts/lint.sh
#   clang-tidy over the host build's compile_commands.json (build/debug),
#   covering the translation units under app/ src/ tests/ and, via
#   --header-filter, the project headers under app/ src/ include/ config/
#   boards/ tests/ (third_party/ is never flagged).
#   The debug preset is built first if the compile DB is missing; a still
#   missing compile_commands.json is a clear error. Any warning is a finding
#   and makes the script exit non-zero.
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

if [ "$#" -ne 0 ]; then
  echo "lint.sh: unexpected argument '$1'" >&2
  echo "usage: scripts/lint.sh" >&2
  exit 2
fi

# --- compile database (host build) -----------------------------------------
db="build/debug/compile_commands.json"
if [ ! -f "$db" ]; then
  echo "[lint] $db missing — building the debug preset first"
  scripts/build.sh debug
fi
if [ ! -f "$db" ]; then
  echo "lint.sh: error: $db still missing after building the debug preset — cannot lint" >&2
  exit 1
fi

if ! command -v clang-tidy >/dev/null 2>&1; then
  echo "lint.sh: error: clang-tidy not found on PATH — install clang-tidy or run inside the workspace container" >&2
  exit 2
fi

mapfile -t files < <(find app src tests -type f -name '*.c' | sort)
if [ "${#files[@]}" -eq 0 ]; then
  echo "[lint] no .c files under app/ src/ tests/ — nothing to lint"
  exit 0
fi

echo "[lint] clang-tidy -p build/debug (${#files[@]} translation unit(s)); warnings are findings"
set +e
out="$(clang-tidy -p build/debug \
  --header-filter='.*/(app|src|include|config|boards|tests)/.*' \
  "${files[@]}" 2>&1)"
rc=$?
set -e
printf '%s\n' "$out"

warnings="$(printf '%s\n' "$out" | grep -c 'warning:' || true)"
errors="$(printf '%s\n' "$out" | grep -c 'error:' || true)"

if [ "$rc" -ne 0 ] || [ "$warnings" -gt 0 ] || [ "$errors" -gt 0 ]; then
  echo "[lint] FAIL: $warnings warning(s), $errors error(s) (clang-tidy exit code $rc)" >&2
  exit 1
fi
echo "[lint] OK: 0 findings"
