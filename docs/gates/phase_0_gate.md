# Phase 0 Gate Guide — what you do at this gate

**Phase:** 0 — Foundations · **Status:** **ACCEPTED & TAGGED (`phase-0`, 2026-11-24)** — all Phase 0 gates (build, unit, integration, host simulator, GitHub repos/tags, and ST-Link bench verification on STM32F746G-DISCO) passed and signed off by the lead.

---

## What Phase 0 built & verified

| Piece | What it is / does |
|---|---|
| **Spec set** (`~/Projects/tech-specs/` → `docs/`) | Audited and reconciled: `base_tech_spec.md`, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, `hardware_tech_spec.md`. |
| **Workspace container** (`$WS_ROOT/ws-workspaces/stm32/`) | Pinned ARM toolchain (`arm-none-eabi-gcc 13.2.1`), CMake, Ninja, clang-tidy, clang-format, OpenOCD. |
| **`sync.sh`** (`$WS_ROOT/ws-tools/sync.sh`) | Materialises `deps.json` pins (`ref`/`tag` + fallbacks) into `$WS_ROOT/ws-libs/` — linked by CMake, never copied into the repo tree. |
| **`ws-error-embedded-c`** | `WS_ERROR_TYPE` typed error values (`code`, `severity`, `message`, `source`), `WS_OK`/`WS_FAILED`/`WS_ERR`/`WS_ERR_OK`, examples, standalone tests. |
| **`ws-bus-embedded-c`** | Static per-queue pub/sub (`WS_BUS_QUEUE_STORAGE`), single-handler commands, ISR deferral, 64-bit timestamps, `WS_ERROR_TYPE` errors, examples, standalone tests. |
| **`ws-hal-stm32f7-embedded-c`** | Full RCC (25 MHz HSE bypass → 216 MHz PLL + Over-Drive + 7 Flash WS), glitch-free GPIO, TIM2 64-bit timebase (SysTick free for FreeRTOS), multi-instance UART with bounded timeouts, fakes, examples, standalone tests + Cortex-M7 `fpv5-sp-d16` cross-check. |
| **4-artifact app layer + `ws_board`** | `app/main.c` (`<user_api.h>` only), `src/app/app_api.c` (HAL-free), `boards/stm32f746g_disco/board_init.c` (`ws_board` target with private HAL), DS10916 Rev 5 linker script + `malloc` link ban. |
| **Canonical scripts & CI** (`scripts/*.sh`, `.github/workflows/ci.yml`) | Four CMake presets (`host-debug`, `host-release`, `target-debug`, `target-release`), Gate-1 flash (`text+data <= 800 KiB`) / RAM (`data+bss <= 240 KiB`) budget checks, Unity host tests, `clang-tidy`, and `.clang-format` enforcement. |

---

## Completed & Remaining Gate-0 Checklist

### 1. GitHub repositories & tags — DONE
- `justyourcasualbotbot/reflow_oven` (private) — wired & pushed (`main`)
- `ws-base-libs/ws-error-embedded-c` (public) — pushed (`main` + `v0.1.0`)
- `ws-base-libs/ws-bus-embedded-c` (public) — pushed (`main` + `v0.1.0`)
- `ws-base-libs/ws-hal-stm32f7-embedded-c` (public) — pushed (`main` + `v0.1.0`)
- `ws-workspaces/stm32` (public) — pushed (`main` + `v0.1.0`)
- `justyourcasualbotbot/ws-tools` (private) — pushed (`main`)
- Workshop copies under `libs/base/` removed from `reflow_oven`; all base libs linked strictly from `$WS_ROOT/ws-libs/` via `deps.json`.

### 2. Simulated pre-bench test — READY (`docs/test_guide.md`)
- Run `scripts/test.sh --sim-demo` (guided walkthrough) or `scripts/test.sh --sim` (interactive REPL) to inspect clock-tree bring-up, bus routing & command isolation, ISR defer/dispatch, overflow policies, 64-bit TIM2 rollover, and fault-injection error wording + recovery.

### 3. Bench test on STM32F746G-DISCO — VERIFIED
- Host udev rule `/etc/udev/rules.d/49-stlink.rules` installed (`0483:3752` USB + VCP) and `ws-workspaces/stm32/run.sh` updated to forward `/dev/ttyACM*` + `plugdev`/`dialout`.
- Flashed `build/target-debug/reflow_app` via OpenOCD (`Verified OK`), observed `reflow_oven: hello world` at 115200 8N1 over `/dev/ttyACM0`, and verified hardware reset + USB disconnect/reconnect + monitor recovery.

### 4. Accept planning docs & tag `phase-0` — DONE
Planning docs (`docs/project_understanding.md`, `testing_spec.md`, `git_workflow.md`, `project_plan.md`, `agent_workflow.md`) accepted by the lead on 2026-11-24 and Phase 0 closed on annotated tag **`phase-0`**.
