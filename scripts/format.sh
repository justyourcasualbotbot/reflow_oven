#!/usr/bin/env bash
# scripts/format.sh — canonical formatting entry for reflow_oven.
#
# Usage: scripts/format.sh [--check]
#   default:  clang-format -i over the *.c / *.h files in app/ src/ include/
#             config/ boards/ tests/ (plus root-level *.c/*.h; third_party/
#             is never touched).
#   --check:  dry run (--dry-run --Werror); any file that would change is a
#             finding and the script exits non-zero.
# Missing clang-format degrades with a clear note (exit 2).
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

if ! command -v clang-format >/dev/null 2>&1; then
  echo "format.sh: error: clang-format not found on PATH — install clang-format or run inside the workspace container" >&2
  exit 2
fi

mapfile -t files < <(
  {
    find app src include config boards tests -type f \( -name '*.c' -o -name '*.h' \) 2>/dev/null
    find . -maxdepth 1 -type f \( -name '*.c' -o -name '*.h' \) 2>/dev/null
  } | sort -u
)

if [ "${#files[@]}" -eq 0 ]; then
  echo "[format] no .c/.h files found under app/ src/ include/ config/ boards/ tests/ — nothing to do"
  exit 0
fi

if [ "$check" -eq 1 ]; then
  echo "[format] --check: clang-format --dry-run --Werror (${#files[@]} file(s))"
  set +e
  clang-format --dry-run --Werror "${files[@]}"
  rc=$?
  set -e
  if [ "$rc" -ne 0 ]; then
    echo "[format] FAIL: files need formatting — run 'scripts/format.sh' to fix" >&2
    exit 1
  fi
  echo "[format] OK: all ${#files[@]} file(s) already formatted"
else
  echo "[format] clang-format -i (${#files[@]} file(s))"
  clang-format -i "${files[@]}"
  echo "[format] OK: formatted ${#files[@]} file(s)"
fi
