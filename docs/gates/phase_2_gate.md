# Phase 2 Gate Guide — Sensing & Safety

**Phase:** 2 — Sensing & Safety · **Status:** **Host & Cross-Build Software COMPLETE (Gates 1–2 GREEN)** · **On-Target Bench Bring-Up (`P2.S2.T3` & `P2.S3.T2` spot-check) READY FOR LEAD BENCH EXECUTION**

---

## What Phase 2 Built & Verified (Committed on `main`)

| Task | Deliverables | Verification |
|---|---|---|
| **`P2.S1.T1` — HAL `spi.h`** | `ws-hal-stm32f7-embedded-c` **`v0.2.0`** (`spi.h`, `src/spi.c` with STM32F7 8-bit `FRXTH`/DR handling, `fake/spi_fake.c`, `tests/spi_test.c`, `examples/spi_transfer.c`, `rcc.h` SPI1/SPI2) + dedicated `deps.json` manifest commit | 5/5 standalone HAL tests + Cortex-M7 `fpv5-sp-d16` cross-check clean; tagged & pushed `v0.2.0` to `ws-base-libs` |
| **`P2.S2.T1` — MAX31855 driver** | `src/drivers/max31855/max31855.{h,c}` (`reflow_drivers` target with PRIVATE HAL), `boards/stm32f746g_disco/board_init.c` default-OFF `PI2` SSR control, `tests/max31855_test.c` | Unity `max31855_test` PASS (positive/0/negative TC & CJC to °C ×100, `OC`→`SENSOR_OPEN`, `SCG`/`SCV`→`SENSOR_SHORT`, stuck-bus/reserved/mismatch/range→`SENSOR_NOISE`, SPI timeout/error→`SPI_COMM`, `PA8` CS recovery) |
| **`P2.S2.T2` — `temp_sampling` system** | `src/include/reflow_events.h`, `src/systems/temp_sampling/temp_sampling.{h,c}`, `tests/temp_sampling_test.c` | Unity `temp_sampling_test` PASS vs in-process `ws-bus` (100 ms cadence, 4-sample moving average, calibration offset, spike/open/short/SPI classification, `8 × 16 B` `DropOldest` inbound queue) |
| **`P2.S3.T1` — `safety_monitor` system** | `src/systems/safety_monitor/safety_monitor.{h,c}`, `tests/safety_monitor_test.c` | Unity `safety_monitor_test` PASS — full **F1–F5** matrix (`testing_spec.md` §4), clear/reset semantics (F3 latched `RUNAWAY_DETECTED` refuses `ClearFault` and requires `ResetFault`), single-handler commands, zero shared state with `oven_control` |
| **`P2.S3.T2` — Fault seam & wiring** | `src/app/app_api.c` (wires `max31855` → `temp_sampling` → `ws-bus` → `safety_monitor` → `ws_board_ssr_set(PI2)` + 1 Hz VCP sensing telemetry + SSR-OFF on panic), `tests/sensing_safety_integration_test.c`, `tests/sim/phase0_sim.c` (Scenario 7 + interactive F1–F5 REPL), `docs/test_guide.md` | 5/5 Unity suites PASS (`host-debug` & `host-release`); `scripts/lint.sh` 0 findings; `scripts/format.sh --check` clean; `reflow_sim --demo` Scenario 7 green; `target-release` **26,720 B / 800 KiB flash**, **5,668 B / 240 KiB RAM**, zero heap symbols |
| **`P2.S2.T3` — On-target sensor bring-up** | `hardware/notes/bringup_sensing.md` | **Escalated to lead bench** once `P1.S2.T1` breadboard wiring passes (no fabricated measurements) |

---

## Pre-Bench Simulation You Can Run Right Now

```bash
scripts/test.sh --sim-demo   # Inspect Scenario 7 (live F1–F5 trips, PI2 SSR lock-off & recovery)
scripts/test.sh --sim        # Interactive REPL: p2demo, sensor <C|open|short_gnd|noise>, heater on/off, clear_fault, reset_fault
```

## Closing Phase 2 (`phase-2` Tag)

Once `P1.S2.T1` breadboard wiring is complete:
1. Run `hardware/notes/bringup_sensing.md` (`B1`–`B6`) on the STM32F746G-DISCO with the wired MAX31855 + K-type probe (H1 3.3 V only — no mains needed!).
2. Fill in and sign `hardware/notes/bringup_sensing.md` (covering both `P2.S2.T3` and the `P2.S3.T2` open-thermocouple spot-check / Gate-4 checklist row #1).
3. Tell the agent to record the bench results and cut the annotated **`phase-2`** tag!
