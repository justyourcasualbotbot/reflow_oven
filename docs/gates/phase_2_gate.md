# Phase 2 Gate Guide — Sensing & Safety

**Phase:** 2 — Sensing & Safety · **Status:** **COMPLETE — `phase-2` TAGGED (2026-12-10)** · **Active Board:** `NUCLEO-F767ZI` (`STM32F746G-DISCO` preserved in CI)

---

## What Phase 2 Built & Verified (Committed on `main`, Tagged `phase-2`)

| Task | Deliverables | Verification |
|---|---|---|
| **`P2.S1.T1` — HAL `spi.h`** | `ws-hal-stm32f7-embedded-c` **`v0.2.0`** (`spi.h`, `src/spi.c` with STM32F7 8-bit `FRXTH`/DR handling, `fake/spi_fake.c`, `tests/spi_test.c`, `examples/spi_transfer.c`, `rcc.h` SPI1/SPI2) + `deps.json` pin | 5/5 standalone HAL tests + Cortex-M7 `fpv5-sp-d16` cross-check clean |
| **`P2.S2.T1` — MAX31855 driver** | `src/drivers/max31855/max31855.{h,c}` (`reflow_drivers` target with PRIVATE HAL), default-OFF SSR control, `tests/max31855_test.c` | Unity `max31855_test` PASS (positive/0/negative TC & CJC to °C ×100, `OC`→`SENSOR_OPEN`, `SCG`/`SCV`→`SENSOR_SHORT`, stuck-bus/reserved/mismatch/range→`SENSOR_NOISE`, SPI timeout/error→`SPI_COMM`, CS recovery) |
| **`P2.S2.T2` — `temp_sampling` system** | `src/include/reflow_events.h`, `src/systems/temp_sampling/temp_sampling.{h,c}`, `tests/temp_sampling_test.c` | Unity `temp_sampling_test` PASS vs in-process `ws-bus` (100 ms cadence, 4-sample moving average, calibration offset, spike/rebase recovery, open/short/SPI classification, `8 × 16 B` `DropOldest` inbound queue) |
| **`P2.S3.T1` — `safety_monitor` system** | `src/systems/safety_monitor/safety_monitor.{h,c}`, `tests/safety_monitor_test.c` | Unity `safety_monitor_test` PASS — full **F1–F5** matrix (`testing_spec.md` §4), freshness guards on stale queued samples & `OVERTEMP` clear, `HeaterWindowUpdated` timestamp checks, F3 latched `RUNAWAY_DETECTED` requiring `ResetFault`, single-handler commands, zero shared state with `oven_control` |
| **`P2.S3.T2` — Fault seam & wiring** | `src/app/app_api.c` (wires `max31855` → `temp_sampling` → `ws-bus` → `safety_monitor` → `ws_board_ssr_set` + 1 Hz VCP telemetry + SSR-OFF on panic + `LD1`/`LD3` status LEDs), `tests/sensing_safety_integration_test.c`, `tests/sim/phase0_sim.c` (Scenario 7), `docs/test_guide.md` | High-reasoning review `APPROVE`; 5/5 Unity suites PASS; `scripts/lint.sh` 0 findings; `scripts/format.sh --check` clean; `reflow_sim --demo` Scenario 7 green |
| **`P2.S4.T1–T3` — `NUCLEO-F767ZI` Board Pivot** | `ws-hal-stm32f7-embedded-c` **`v0.3.0`** (`WS_UART_3` APB1 + `WS_HAL_STM32F7_DEVICE`), `boards/nucleo_f767zi/**`, `boards/stm32f746g_disco/board_pins.h`, board-configured `max31855.c`, `pin_map_nucleo_f767zi.md`, `breadboard_wiring_nucleo_f767zi.md`, 0-ERC `stage3_nucleo_ssr` & `stage4_nucleo_max31855` schematics | All 7 CMake presets build clean (`NUCLEO-F767ZI` `target-release`: **27,348 B flash / 5,688 B RAM**; `STM32F746G-DISCO` `target-disco-release`: **27,132 B flash / 5,680 B RAM**; zero heap symbols on both) |
| **`P2.S2.T3` — On-target sensor bring-up** | `hardware/notes/bringup_sensing.md` & `hardware/safety/bench_bringup_workbook.md` (Nucleo Addendum) | **PASSED & SIGNED OFF BY LEAD (2026-12-10):** `N-U4` (`11.14 kΩ` / `7.05 kΩ`), `N-U11` (`8.12 kΩ`), `N-F6` (`VCC=3.3 V`, `CS=3.30 V`, IC cool), `B1–B3` (room temp plausible, touching IC raises CJC, pinching probe raises TC), `B4/B5` (open-TC trips `0x0022` and stays latched on reconnect), `B6` (clears cleanly on `B2` RESET). Gate-4 row #1 satisfied. |

---

## Gate Summary

- **Gate 1 (Build & Budgets):** PASS across both `NUCLEO-F767ZI` and `STM32F746G-DISCO`.
- **Gate 2 (Unit, Lint, Format):** PASS (5/5 Unity suites on all 3 host presets, 0 `clang-tidy` findings, 25/25 `clang-format` clean).
- **Gate 3 & Gate 4 Row #1 (On-Target Bench & Lead Sign-Off):** PASS & signed off 2026-12-10 (`P1.S2.T1` low-voltage bench & `P2.S2.T3` live sensing).
- **Tag:** **`phase-2`** cut and pushed to `origin`.
- **Next:** Phase 3 — Control & Framed Serial Protocol (`P3.S1.T1` HAL `timer.h` + 2 s windowed SSR output).
