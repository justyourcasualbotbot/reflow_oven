# reflow_oven

Reflow-oven controller firmware in C17. It runs on a **NUCLEO-F767ZI**. The STM32F746G-DISCO board support is kept building for the planned touchscreen (Phase 6). FreeRTOS is planned; today the firmware is a simple loop.

**Safety:** a computer on the serial port can start a run, which switches the heater output on. Read `hardware/safety/` before connecting mains.

## Canonical commands

Every human, agent, and CI run uses these scripts verbatim (they execute inside the pinned `stm32` workspace container via `$WS_ROOT/ws-workspaces/stm32/run.sh`):

```sh
scripts/build.sh [<preset>|all]        # default: host-debug; --help lists the presets
scripts/test.sh                        # host tests on every host preset, one of them with sanitizers
scripts/test.sh --sim                  # try the firmware on the PC, no board needed
scripts/test.sh --sim-ui               # the firmware on a simulated oven, in the browser
scripts/test.sh --sim-ui --stop        # stop that page from another terminal
scripts/test.sh --link                 # watch and command the real board from the terminal
scripts/flash.sh [target-debug|target-release]
scripts/monitor.sh                     # serial output from the board
scripts/lint.sh
scripts/format.sh [--check]
```

`t3.json` offers the browser page and the tests as actions in T3 Code. T3 keeps its own copy, so after changing the file, import the action again (Settings → Projects → Actions).

Before the first build, and after any change to `deps.json`, fetch the pinned libraries:

```sh
"$WS_ROOT/ws-tools/sync.sh" deps.json
```

## Layout

| Path | Purpose |
|---|---|
| `app/main.c` | User entry point — includes ONLY `<user_api.h>` (enforced by CMake) |
| `include/user/` | Public app contract (`user_api.h`). `user_types.h` is generated in the build folder from the headers listed in `cmake/generate_user_types.cmake` |
| `include/system/` | Internal contracts (`isystem.h`, `board.h`, `reflow_types.h`) |
| `src/app/app_api.c` | Hidden application implementation (HAL-free) |
| `src/systems/` | `temp_sampling`, `safety_monitor`, `oven_control` (runs reflow profiles and controls the heat) and `host_link` (a computer on the serial port), which talk over the message bus |
| `src/protocol/reflow_proto/` | Every message of the oven and its wire format, shared with the computer and the later ESP32. Described in `docs/protocol_host_link.md` |
| `src/drivers/` | Drivers still private to this project (`heater_output`). Look in the [driver catalog](https://github.com/ws-base-libs/ws-drivers-embedded-c/blob/main/CATALOG.md) before adding one |
| `boards/<board>/`, `boards/common/` | Per-board `board_init.c` (`ws_board` target, private HAL), linker script, memory map |
| `config/firmware/` | Tier-1 compile-time firmware config (`app_cfg.h`) |
| `cmake/` | Host & ARM Cortex-M7 (`fpv5-sp-d16`) toolchains, `Dependencies.cmake`, codegen |
| `schemas/deps.schema.json` | Strict JSON schema for `deps.json` |
| `tests/` | Host Unity unit tests |
| `docs/` | Staged spec set, planning docs, and worklog |
| `hardware/` | Hardware schematics, BOM, wiring (`hardware/wiring/pin_map.md`), safety records |
