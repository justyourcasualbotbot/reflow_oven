# reflow_oven

STM32F746G-DISCO reflow-oven controller (Embedded C17, CMake, FreeRTOS, LVGL).

## Canonical commands

Every human, agent, and CI run uses these scripts verbatim (they execute inside the pinned `stm32` workspace container via `$WS_ROOT/ws-workspaces/stm32/run.sh`):

```sh
scripts/build.sh [host-debug|host-release|target-debug|target-release|all]
scripts/test.sh [--on-target]
scripts/flash.sh [target-debug|target-release]
scripts/monitor.sh
scripts/lint.sh
scripts/format.sh [--check]
```

Sync pinned dependencies into `$WS_ROOT/ws-libs/` before configuring locally:

```sh
"$WS_ROOT/ws-tools/sync.sh" deps.json
```

## Layout

| Path | Purpose |
|---|---|
| `app/main.c` | User entry point — includes ONLY `<user_api.h>` (enforced by CMake) |
| `include/user/` | Public app contract (`user_api.h`, `user_types.h`) |
| `include/system/` | Internal contracts (`isystem.h`, `board.h`, future `systems/<name>/`) |
| `src/app/app_api.c` | Hidden application implementation (HAL-free) |
| `boards/stm32f746g_disco/` | `board_init.c` (`ws_board` target, private HAL), linker script, memory map |
| `config/firmware/` | Tier-1 compile-time firmware config (`app_cfg.h`) |
| `cmake/` | Host & ARM Cortex-M7 (`fpv5-sp-d16`) toolchains, `Dependencies.cmake`, codegen |
| `schemas/deps.schema.json` | Strict JSON schema for `deps.json` |
| `libs/base/` | Standalone workshop copies of base libraries (never consumed directly by the project build) |
| `tests/` | Host Unity unit tests |
| `docs/` | Staged spec set, planning docs, and worklog |
| `hardware/` | Hardware schematics, BOM, wiring (`hardware/wiring/pin_map.md`), safety records |
