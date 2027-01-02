# worklog.md — Reflow Oven Controller (`reflow_oven`)

Append-only execution log — one entry per Task ID (base §1). Never edited after append; mistakes get a correcting later entry. Written by the git sub-agent from the executor's handoff; reviewed by the main agent.

## Entry format

```text
## P<phase>.S<stage>.T<task> — <task title>
- date:
- outcome: done | done-with-notes | escalated | blocked
- tests: <what ran, what passed> (gate status: build / unit / integration / user)
- handoff: tmp/handoff/<task-id>.md
- commit: <sha> (<branch>)
- notes: <anything the next executor or the lead must know — one or two lines>
```

## Log

(No entries yet — execution starts at P0 with `project_plan.md`.)

## P0.S1.T1 — $WS_ROOT tree + sync entry point
- date: 2026-11-08
- outcome: done-with-notes (main agent executed as environment fix — executors inert, see handoff)
- tests: sync.sh idempotence (CLONED→SKIPPED), corrupt/missing/invalid-ref error paths — all pass (exit codes 0 0 1 1)
- handoff: tmp/handoff/P0.S1.T1.md
- commit: n/a (environment, outside the project repo)
- notes: real pins discovered: cmsis_device_f7 v1.2.10, CMSIS_6 v6.4.0; executor-layer probe queued

## P0.S2.T1 — repository scaffold
- date: 2026-11-08
- outcome: done-with-notes (target build deferred: arm-none-eabi-gcc host-absent; workspace image carries it)
- tests: host builds debug+release (-Wall -Wextra -Werror), ctest 1/1 both presets, schema accepts deps.json + rejects 8 broken copies by field name, configure idempotent
- handoff: tmp/handoff/P0.S2.T1.md
- commit: d33407b6c80c24762bff28be91a1f0f5421b7235 (P0.S2.T1 scaffold commit)
- notes: CMSIS pins verified v6.4.0 / v1.2.10; startup is per-device (gcc/startup_stm32f746xx.s); memory map values PROVISIONAL pending datasheet verification

## P0.S1.T2 — workspaces repo + stm32/ workspace
- date: 2026-11-08
- outcome: done (environment work, main-agent executed — deviation recorded in handoff)
- tests: image build ×2 green (baked cross-compile smoke), container smoke: gcc 13.2.1 cross-compile, OpenOCD 0.12.0, mounts + marker verified
- handoff: tmp/handoff/P0.S1.T2.md
- commit: n/a (environment, outside the project repo)
- notes: run.sh hardened twice (TTY, bash -c dispatch); GitHub push target awaits lead

## P0.S3.T1 — base library ws-error-embedded-c (workshop)
- date: 2026-11-08
- outcome: done
- tests: standalone host build clean (-Wall -Wextra -Werror); ctest 1/1; "error_test: 53 checks, 0 failures" (verified independently by main agent too); external consumer include compiles
- handoff: tmp/handoff/P0.S3.T1.md
- commit: 083bf171ae184840b2c95aa3f8e35ab394d52050
- notes: promotion to ws-base-libs BLOCKED on org creation (lead action); /tmp does not persist across executor tool calls — verify in single combined commands

## P0.S4.T1 — ws-hal-stm32f7-embedded-c: rcc + gpio (workshop)
- date: 2026-11-08
- outcome: done
- tests: standalone ctest 2/2 — gpio_test 53 checks, rcc_test 59 checks, 0 failures (main agent independently verified 2/2 out-of-tree); external include check OK; CMSIS-stub syntax pass caught+fixed missing stddef.h
- handoff: tmp/handoff/P0.S4.T1.md
- commit: 4443ae8f59e104c38276405acd978f55075ff025
- notes: registers only in src/; test seams behind WS_HAL_STM32F7_HOST_FAKE in public headers (documented deviation — fixed 10-file surface); VERIFY note: memory map/clock tree provisional until pin-map verification

## P0.S3.T2 — base library ws-bus-embedded-c (workshop)
- date: 2026-11-08
- outcome: done
- tests: standalone ctest 1/1 — "bus_test: 158 checks, 0 failures" (main agent independently verified green out-of-tree); external include check OK
- handoff: tmp/handoff/P0.S3.T2.md
- commit: 23b67ecee22086c9478f1b8683b66f3e0d62d10f
- notes: static-only allocation; publish_from_isr never runs handlers; time source injected (steerable fake in tests); promotion to ws-base-libs blocked on org creation

## P0.S2.T2 — canonical scripts + CI workflow
- date: 2026-11-08
- outcome: done-with-notes
- tests: dual-path verification green (host + container re-entry): build.sh debug/release, test.sh host tier; lint 0 findings; bash -n all; CI YAML parsed; cache-guard fix verified (stale CMakeCache wiped + reconfigured per environment)
- handoff: tmp/handoff/P0.S2.T2.md
- commit: da1c7d4df35e35dc17ff808a4eecfe922cff5107
- notes: container root-ownership bug found+fixed in run.sh (--user mapping) — environment fix by main agent; LEAD DECISIONS pending: format policy (.clang-format vs reformat), ci.yml OWNER placeholder

## P0.S4.T2 — ws-hal-stm32f7-embedded-c: timebase + uart console
- date: 2026-11-08
- outcome: done-with-notes
- tests: standalone ctest 4/4 green (gpio 53, rcc 59, timebase 26→27 after fix, uart) — main agent independently verified; register discipline holds (prose-only mentions outside src/); app_main hello path wired; README extended. Two defects found in review and fixed: missing <stddef.h> in fake/timebase_fake.c; timebase_test accumulation assertion vs fake semantics.
- handoff: tmp/handoff/P0.S4.T2.md (executor report pending — acceptance based on main-agent verification battery)
- commit: e1b31a81a93f3e62d5e8449b8f7745446c1ce64a
- notes: on-target flash + console hello ESCALATED to the bench (lead) — gate-4 item; VERIFY notes carry provisional clock/memory values

## P0.S4.T2 (remediation & gate close) — Phase 0 spec reconciliation, blocker fixes, sim harness, GitHub publish & bench verification
- date: 2026-11-24
- outcome: done
- tests: build.sh all (host-debug/host-release/target-debug/target-release, target-release flash 9688 B / RAM 4504 B), test.sh (Unity + standalone base libs + clean-CI FetchContent offline check), lint.sh (0 findings), format.sh --check (clean), reflow_sim --demo & interactive REPL, on-target flash + reset + disconnect/reconnect VCP "reflow_oven: hello world" on STM32F746G-DISCO (gates 1–4 green)
- handoff: docs/gates/phase_0_gate.md
- commit: main (pushed to origin)
- notes: reconciled specs (incl. ws-workspaces org model); hardened ws-error/ws-bus/ws-hal-stm32f7 (216 MHz PLL w/ bit-29 RMW, TIM2 64-bit timebase, USARTv2 ICR ORE clear, fpv5-sp-d16, heap link ban) and published v0.1.0 to ws-base-libs; published ws-workspaces/stm32 v0.1.0 and ws-tools; removed libs/base/ workshop copies; installed /etc/udev/rules.d/49-stlink.rules for ST-Link/V2-1 PID 3752.

## P1.S1.T1 — KiCad feasibility spike
- date: 2026-11-24
- outcome: done
- tests: kicad/kicad:8.0 (kicad-cli 8.0.9) ERC 0 violations, BOM CSV, netlist, SVG, PDF on tmp/kicad_spike/spike.kicad_sch (zero Python, no C++ wrapper needed)
- handoff: hardware/notes/kicad_spike.md
- commit: main
- notes: project-local sym-lib-table + reflow_oven.kicad_sym required for 0-warning containerized ERC; S-expression files contain no ;; comments.

## P1.S1.T2 — power chain design
- date: 2026-11-24
- outcome: done-with-notes (awaiting lead H3 desk-review sign-off in hardware/safety/hazard_analysis.md §5 before S1.2 energising)
- tests: kicad-cli 8.0.9 ERC 0 violations on hardware/schematics/power_chain.kicad_sch; machine-generated hardware/bom/power_chain_bom.csv (19 rows); all 13 ws-docs datasheets verified (TO_COLLECT.md COMPLETE)
- handoff: hardware/safety/hazard_analysis.md
- commit: main
- notes: H3 primary (J1/F1/U1 D2410PG/K1 thermal cut-out/J2 heater/PS1 PMT-12V35W2BA, 4.0 kVAC isolation) + H2 LM2596TV-ADJG buck (R1=1.00k, R2=3.09k -> 5.03V to DISCO JP2 with JP1=5V ext).

## P1.S1.T3 — control-side design
- date: 2026-11-24
- outcome: done
- tests: kicad-cli 8.0.9 ERC 0 violations on hardware/schematics/control_side.kicad_sch; machine-generated hardware/bom/control_side_bom.csv (14 rows); netlist connectivity verified; hardware/wiring/pin_map.md fully verified against UM1907 Rev 8 + DS10916 Rev 5 + RM0385 (schematic freeze gate passed)
- handoff: hardware/wiring/breadboard_wiring.md
- commit: main
- notes: SAFETY FIX — rejected draft PB4 (NJTRST has internal pull-up ON at reset per RM0385 §7.4.4); promoted PI2 (Arduino D8, CN7.1, Hi-Z at reset) + R2=10k pull-down for fail-safe default-OFF SSR drive.

## P1.S2.T1 — breadboard assembly + staged energising
- date: 2026-11-25
- outcome: escalated (bench hardware assembly & measurements require lead — agents never fabricate measurements)
- tests: bench verification checklist prepared (hardware/safety/verification_record_power.md, 12 unpowered + 10 staged-power + 6 fail-safe checks)
- handoff: hardware/safety/verification_record_power.md
- commit: main
- notes: awaits lead desk-review sign-off (hazard_analysis.md §5) and breadboard assembly/measurements per hardware/wiring/breadboard_wiring.md.

## P1.S2.T2 — oven modification + H3 sign-off
- date: 2026-11-25
- outcome: escalated (H3 mains wiring, heat-gun cut-out proof, and written H3 sign-off require lead — agents never sign H3 records)
- tests: H3 oven wiring guide (hardware/wiring/oven_wiring.md, incl. D2410PG & PMT torque/spacing specs) and formal H3 sign-off record (hardware/safety/signoff_h3.md) prepared
- handoff: hardware/safety/signoff_h3.md
- commit: main
- notes: depends on P1.S2.T1 sign-off and receipt of to-procure parts (F1 ceramic fuse + IP2X holder, K1 250-300C thermal cut-out in docs/procurement.md). Phase 1 closes on tag phase-1 after lead signs all three safety records.

## P2.S1.T1 — HAL spi.h (ws-hal-stm32f7-embedded-c v0.2.0)
- date: 2026-11-25
- outcome: done
- tests: standalone ws-hal-stm32f7 CTest 5/5 PASS (rcc, gpio, timebase, uart, spi) + spi_transfer_example + Cortex-M7 fpv5-sp-d16 cross-check; reflow_oven build.sh all + test.sh green (gates 1–2)
- handoff: deps.json
- commit: 3980858 (main)
- notes: added SPI1 (APB2) & SPI2 (APB1) synchronous master driver with STM32F7 8-bit CR2.DS=7/FRXTH=1 and 8-bit DR access, automatic prescaler <= max_hz, optional MOSI/MISO, bounded timeouts, and fake busy/timeout/bus-error seams; tagged & pushed v0.2.0 to ws-base-libs/ws-hal-stm32f7-embedded-c; dedicated manifest commit bumped deps.json.

## P2.S2.T1 — MAX31855 driver
- date: 2026-11-25
- outcome: done
- tests: build.sh all (4 presets), test.sh (smoke_test + max31855_test PASS), lint.sh (0 findings), format.sh --check clean (gates 1–2)
- handoff: src/drivers/max31855/max31855.h
- commit: eba29e9 (main)
- notes: isolated in reflow_drivers with PRIVATE HAL; pure ws_max31855_decode_frame() maps 14-bit TC (0.25 C) & 12-bit CJC (0.0625 C) to centi-C and OC/SCG/SCV/noise/SPI_COMM faults; added default-OFF PI2 SSR control in ws_board.

## P2.S2.T2 — temp_sampling system
- date: 2026-11-25
- outcome: done
- tests: build.sh all, test.sh (3/3 Unity suites PASS), lint.sh (0 findings) (gates 1–2)
- handoff: src/systems/temp_sampling/temp_sampling.h
- commit: 7397efa (main)
- notes: HAL-free ws_isystem_t system at 100 ms cadence, 4-sample moving average, calibration offset command on 8x16 B DropOldest inbound queue, fault classification, publishes TemperatureSampled + HealthChanged on ws-bus.

## P2.S3.T1 — safety_monitor system
- date: 2026-11-25
- outcome: done
- tests: build.sh all, test.sh (4/4 Unity suites PASS incl. full F1–F5 matrix), lint.sh (0 findings) (gates 1–2)
- handoff: src/systems/safety_monitor/safety_monitor.h
- commit: 86b0a19 (main)
- notes: independent watchdog (zero shared state with oven_control), 8x32 B DropOldest queue, single-handler ClearFault/ResetFault commands with role-aware actor fields, F1–F5 enforcement, F3 latched RUNAWAY_DETECTED requires ResetFault.

## P2.S3.T2 — fault seam, integration wiring & host simulator
- date: 2026-11-25
- outcome: done-with-notes (host & cross-build complete; on-target open-TC spot-check awaits P1.S2.T1 bench wiring)
- tests: build.sh all (target-release 26720 B flash / 5668 B RAM, zero heap symbols), test.sh (5/5 Unity suites PASS incl. sensing_safety_integration_test), lint.sh (0 findings), reflow_sim --demo Scenario 7 green (gates 1–2)
- handoff: docs/test_guide.md
- commit: 7f0ce6c (main)
- notes: wired max31855 -> temp_sampling -> ws-bus -> safety_monitor -> ws_board_ssr_set(PI2) into app_api.c with 1 Hz VCP sensing telemetry & SSR-OFF panic backstop; sim-demo caught and fixed heater_commanded_on latch reset on F1/F2 trip.

## P2.S2.T3 — on-target sensor bring-up
- date: 2026-11-25
- outcome: escalated (physical MAX31855 breadboard wiring & live thermocouple measurements require lead after P1.S2.T1)
- tests: bench bring-up procedure & measurement record prepared (hardware/notes/bringup_sensing.md, checks B1–B6 incl. open-TC PI2 hold-off spot-check)
- handoff: hardware/notes/bringup_sensing.md
- commit: main
- notes: awaits P1.S2.T1 breadboard completion; Phase 2 closes on tag phase-2 once lead completes and signs hardware/notes/bringup_sensing.md.

## P1.S1.T2 (desk-review sign-off) — Project Lead approves schematics & hazard analysis for S1.2 breadboard
- date: 2026-11-25
- outcome: done-with-notes (desk review approved; P1.S2.T1 breadboard verification & P1.S2.T2 H3 oven sign-off remain pending)
- tests: lead reviewed power_chain.kicad_sch, control_side.kicad_sch, and hardware/safety/hazard_analysis.md
- handoff: hardware/safety/hazard_analysis.md
- commit: main
- notes: recorded lead desk-review sign-off in hazard_analysis.md §5; breadboard (verification_record_power.md) and H3 oven (signoff_h3.md) remain unsigned while lead assembles breadboard and finalizes F1/K1 part selection (flagged RS 222-8247 opens at 220C — too low for SAC305 245C peak).

## P1.S2.T1 (bench update) & Plan Amendment — DISCO 3.3 V short & pivot to NUCLEO-F767ZI + Web UI first
- date: 2026-12-09
- outcome: done-with-notes (plan amended; P1.S2.T1 resumes Stage 3–4 on NUCLEO-F767ZI via new Stage S2.4)
- tests: bench Stages 1–3 passed on STM32F746G-DISCO (Alt Option C buck P3=5.10 V, P5=2 mA, P6=25 C; Stage 3 P7=5.01 V, P8=3.31 V, P9=172 mA, P10 hello, F1–F5 PASS) prior to 0.085 Ohm short on DISCO 3.3 V rail (U9 LAN8742A area)
- handoff: docs/project_plan.md
- commit: main
- notes: preserved all completed P0, P1 S1.1, P1 S1.2 Stages 1–3, and P2 software tasks intact; verified ws-hal-stm32f7-embedded-c v0.2.0 already supports SPI1, USART6, and 8 MHz HSE bypass PLL (only WS_UART_3 + configurable STM32F767xx define needed for v0.3.0); inserted Stage S2.4 (P2.S4.T1–T3) for NUCLEO-F767ZI board pivot & bench resume; reordered Phases 3–8 to Control+host_link -> Interactive Web UI (USB) -> ESP32 Wireless Bridge -> Dedicated Screen+Storage+Roles -> Release -> Oven-Made PCB. Lead ratified all 4 decisions (2026-12-09): thin local C++23 server (Boost.Asio/Boost.Beast) + lift-lab frontend stack (React 19 + TS 5.9 + Vite 8 + Tailwind v4 + uplot + Zustand + TanStack Router + Biome + Vitest + Playwright); link-loss governed by safety_monitor + K1; self-contained ESP32 in ESP-IDF C/C++ with shared C17 wire protocol lib; replacement STM32F746G-DISCO in Phase 6 + external display connector on Phase 8 custom PCB.

## P2.S4.T1 — NUCLEO-F767ZI docs, verified pin map & ws-hal-stm32f7-embedded-c v0.3.0
- date: 2026-12-09
- outcome: done
- tests: standalone ws-hal-stm32f7 CTest 5/5 PASS (incl. 8 MHz HSE bypass -> 216 MHz PLL, WS_UART_3 APB1 vs APB2 BRR verification) + arm-none-eabi-gcc cross-check clean for BOTH STM32F746xx and STM32F767xx; reflow_oven test.sh green (5/5 Unity suites)
- handoff: hardware/wiring/pin_map_nucleo_f767zi.md
- commit: b90dcdc (main); ws-hal-stm32f7-embedded-c v0.3.0 (2c61b95)
- notes: downloaded UM1974, DS11532, RM0410, and ES0334 directly into $WS_ROOT/ws-docs/ and updated TO_COLLECT.md; verified every NUCLEO-F767ZI pin against primary docs (incl. PF12 Hi-Z at reset per RM0410 §6.4.1/§6.4.4, PA5 free of LD1 load with default SB119 OFF/SB120 ON, B1 PC13 active-HIGH pull-down per STM32CubeF7 BSP, USART3 PD8/PD9 AF7 on APB1 54 MHz, reserved Phase 5 USART6 PG14/PG9 AF8).

## P2.S4.T2 — boards/nucleo_f767zi/ target, board-configured MAX31855 & multi-board build
- date: 2026-12-09
- outcome: done
- tests: scripts/build.sh all (all 7 presets green: host-debug/release, host-disco-debug, target-debug/release [NUCLEO-F767ZI: 27,348 B flash / 5,688 B RAM], target-disco-debug/release [STM32F746G-DISCO: 27,132 B flash / 5,680 B RAM], zero heap symbols on both ELFs); scripts/test.sh (5/5 Unity suites PASS on BOTH Nucleo and DISCO host presets); scripts/lint.sh (0 clang-tidy findings across both boards); scripts/format.sh --check (25/25 files clean); reflow_sim --demo Scenarios 1–7 green on NUCLEO-F767ZI
- handoff: boards/nucleo_f767zi/board_pins.h
- commit: 529ff4d (main)
- notes: refactored max31855.c and host tests/sim to read active board pins from boards/<board>/board_pins.h (removing hardcoded DISCO SPI2/PI1/PB14/PA8/PI2); added ws_board_name(), ws_board_led_set() (LD1/LD2/LD3 on Nucleo), and ws_board_abort_button_pressed() (B1 PC13 on Nucleo, PI11 on DISCO) while keeping HAL strictly PRIVATE to ws_board and reflow_drivers.

## P2.S4.T3 — Nucleo Stage 3–4 wiring guide, schematics & workbook addendum (ready for bench)
- date: 2026-12-09
- outcome: escalated (all agent docs & 0-ERC schematics complete; live Nucleo Stage 3–4 bench verification, P1.S2.T1 sign-off, P2.S2.T3 B1–B6, and phase-2 tag require lead at bench)
- tests: kicad-cli 8.0.9 ERC 0 errors / 0 warnings on stage3_nucleo_ssr.kicad_sch and stage4_nucleo_max31855.kicad_sch; PDF/SVG exported and PNG visually verified clean
- handoff: hardware/wiring/breadboard_wiring_nucleo_f767zi.md
- commit: main
- notes: added NUCLEO_F767ZI_IF symbol to reflow_oven.kicad_sym; authored explicit breadboard_wiring_nucleo_f767zi.md (incl. Step 0 USB-only flash check, UM1974 §7.4.2 E5V power-up order, and reuse of passed Stage 2 Alt Option C 5.10 V buck + BC547B SSR driver); added Nucleo Resume Addendum to bench_bringup_workbook.md and updated bringup_sensing.md with unsigned bench tables.

## P2.S4.T3 (bench verification) & 2026-12-10 Plan Amendment — NUCLEO-F767ZI Stage 4 verified; Stage 5 H3 deferred to S5.4 post-wireless flashing
- date: 2026-12-10
- outcome: done-with-notes (low-voltage bench checks sufficient to start Phase 3; Stage 5 H3 mains deferred by lead to S5.4)
- tests: recorded lead's real NUCLEO-F767ZI bench readings in bench_bringup_workbook.md & bringup_sensing.md: N-U4 (5V=11.14 kOhm, 12V=7.05 kOhm — exact common-GND return path, zero direct short), N-U11 (8.12 kOhm CS pull-up), N-F6 (VCC=3.3 V, CS=3.30 V), B4/B5 (open-TC tripped faults=0x0022 and stayed latched on reconnect as designed), B6 (fault cleared cleanly on B2 RESET)
- handoff: docs/project_plan.md
- commit: main
- notes: lead decided to keep electronics on the bench through Phases 3–5 and defer Stage 5 (P1.S2.T2 H3 240 VAC oven install) until ESP32-S3 wireless STM32 flashing (P5.S2.T3, noting STM32F7 AN2606 USART6 constraint with Flash IAP Option A vs gated AN3155 Option B) is working, so the hardware moves into the oven enclosure once; added Stage S5.4 (P5.S4.T1 mandatory post-relocation low-voltage re-check R1–R6 in bench_bringup_workbook.md §5.0 + P5.S4.T2 deferred Stage 5 H3 sign-off & first supervised wireless oven run) across project_plan.md, project_understanding.md, and bench_bringup_workbook.md. Ready to begin Phase 3 (P3.S1.T1).

## Phase 2 Gate Closeout (`phase-2` tag) — Lead sign-off on `P1.S2.T1` (low-voltage bench) & `P2.S2.T3`
- date: 2026-12-10
- outcome: done
- tests: lead verified B1–B3 (room-temp TC/CJC plausible, board/IC cool, touching IC rises CJC, pinching probe rises TC) alongside previously verified N-U4/N-U11/N-F6/B4/B5/B6 and signed off P1.S2.T1 & P2.S2.T3
- handoff: docs/gates/phase_2_gate.md
- commit: phase-2 (annotated tag)
- notes: recorded lead sign-offs in hardware/notes/bringup_sensing.md and hardware/safety/bench_bringup_workbook.md, refreshed docs/gates/phase_2_gate.md, and cut annotated tag `phase-2`. Proceeding immediately into Phase 3 Stage 1 (P3.S1.T1).

## P3.S1.T1 — HAL `timer.h` (`v0.4.0`) + windowed SSR heater output driver
- date: 2026-12-10
- outcome: done
- tests: ws-hal-stm32f7-embedded-c v0.4.0 standalone 6/6 ctest + STM32F746xx/STM32F767xx cross-check PASS; reflow_oven 7/7 CMake presets green (target-release 27,412 B flash / 5,688 B RAM, target-disco-release 27,196 B flash / 5,680 B RAM, heater_output.c.obj 2,872 B text / 27 B RAM, zero heap symbols); 6/6 Unity suites PASS across host-debug, host-release, and host-disco-debug (incl. 7 tests in heater_output_test covering default-off at init/re-init, 2 s window boundaries, mid-window buffering, immediate 0% cut, min-off-time clamping & post-force_off hold, min-on sliver suppression, and end-to-end TIM6 + board SSR GPIO PF12/PI2); clang-tidy 0 findings (both boards); clang-format clean
- handoff: src/drivers/heater_output/heater_output.h
- commit: main
- notes: released ws-hal-stm32f7-embedded-c v0.4.0 (37dbd1d) with APB1 basic timers TIM6/TIM7 (exact zero-drift PSC=35/ARR=59999 for 20 ms at 108 MHz, Cortex-M7 ARM AN321 SR read-back + DSB/ISB barriers, NVIC priority 6 for FreeRTOS safety) and pinned in deps.json; implemented HAL-free behavioral API in src/drivers/heater_output/heater_output.{h,c} with Tier-1 defaults in config/firmware/app_cfg.h (2000 ms window, 20 ms tick = 1x 50 Hz AC cycle, 200 ms min-off, 100 ms min-on). Ready for P3.S2.T1 (profile engine).

## Spec Sync & Pre-`P3.S2.T1` Alignment (`2026-12-19` / `2026-12-25`)
- date: 2026-12-25
- outcome: done
- tests: spec byte-parity verified against `/srv/ai/projects/tech-specs/` (`base_tech_spec.md`, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, `hardware_tech_spec.md`, `web_ui_tech_spec.md`); `scripts/test.sh` (6/6 Unity suites across `host-debug`, `host-release`, `host-disco-debug` with explicit finite CTest timeouts) via `memguard`
- handoff: docs/project_plan.md
- commit: main (spec-sync + CTest timeout alignment commits)
- notes: synced `docs/base_tech_spec.md`, `docs/embedded_c_tech_spec.md`, `docs/embedded_system_spec.md`, staged `docs/web_ui_tech_spec.md`, and aligned `docs/testing_spec.md` (incl. Phase 6 Storage/Logs/GUI Gate-4 checklist renumbering) + `docs/project_plan.md` (removed pre-commit notice banner; aligned Phase 4 C++23 lib discovery to live `ws-base-libs` org scan); relaxed `docs/agent_workflow.md` §1 per lead decision to allow small inline edits/review fixes; added explicit finite CTest `TIMEOUT` properties in `CMakeLists.txt` and `CMakePresets.json` per `embedded_c_tech_spec.md` §3.2. Also noted prior commit SHAs for `P3.S1.T1` (`b8985b3`, `0a070df`), `phase-2` (`3f84e2a`), and unlogged fixes (`5b4799e`, `3ef14e2`, `efbf00d`). Ready for `P3.S2.T1`.

## P3.S1.T2 — heater safety interlock (from the 2026-12-26 full-repo audit)
- date: 2026-12-26
- outcome: done-with-notes (all host gates pass; on-target `target-drill`, normal-boot check, and lead re-review of the amended H3 safety records are pending, so the branch is not merged)
- tests: 8/8 Unity suites on host-debug, host-release and host-disco-debug; clang-tidy 0 findings; all target presets incl. `target-drill` build; removal check: each fix was taken out in turn and a test failed every time; ws-hal 8/8 and ws-bus 2/2 ctest, ws-bus clean under thread, address and UB sanitizers
- handoff: docs/test_guide.md (S3-HW-1, S3-HW-2)
- commit: see branch P3.S1.T2-heater-safety-interlock
- notes: `ws_board` is now the only owner of the SSR pin; `force_off` latches until `safety_monitor` releases it; duty must be refreshed every 3 s; IWDG (1 s nominal) and CPU fault handlers added; F15/F16 limits are provisional until tuned on the dummy load; the watchdog does NOT cover a debugger halt. deps.json pins unreleased library commits until their PRs merge and are tagged. `Dependencies.cmake` now prefers per-version checkouts in `$WS_ROOT/ws-cache/libs/`. `test.sh` no longer claims base-library suites that did not run.

## P3.S1.T2 (review follow-up) — F16 window, re-init, and dependency lookup
- date: 2026-12-26
- outcome: done-with-notes (same open items as the entry above)
- tests: 8/8 Unity suites on all three host presets; clang-tidy 0 findings; all target presets build; undoing each new fix makes a test fail; `Dependencies.cmake` checked with tag, commit and branch pins, and with libraries listed in the wrong order
- handoff: docs/test_guide.md (S3-HW-1, S3-HW-2)
- commit: see branch P3.S1.T2-heater-safety-interlock
- notes: F16 now measures over a full 120 s sliding window, so 0.25 C/s is caught at any phase. Re-initialising `heater_output` applies the longer of the old and new minimum off times. `Dependencies.cmake` accepts branch pins again and loads `ws-io-embedded-c` right after `ws-error-embedded-c`.

## P3.S1.T2 (closeout) — bench drill passed, safety records approved
- date: 2026-12-26
- outcome: done
- tests: lead ran the `target-drill` watchdog and CPU fault drill on the NUCLEO-F767ZI SELV bench and reported all checks passed (user gate); all host gates and CI as in the entries above
- handoff: hardware/safety/hazard_analysis.md, hardware/safety/fail_safe_record.md
- commit: see branch P3.S1.T2-heater-safety-interlock
- notes: lead re-reviewed and approved both amended safety records by chat. ws-bus-embedded-c v0.2.0 and ws-hal-stm32f7-embedded-c v0.5.0 are released and pinned by tag. `flash.sh` now says so when the ST-Link is present but the STM32 has no power (JP3 on E5V with the bench supply off). F15/F16 limits still need tuning on the dummy load (P3.S4.T1).

## P3.S1.T3 — shared MAX31855 driver
- date: 2026-12-26
- outcome: done-with-notes (all host gates pass; on-target check S3-HW-3 pending, so the branch is not merged)
- tests: 8/8 Unity suites on all three host presets; clang-tidy 0 findings; all target presets build; ws-hal 9/9 ctest with ws-io and 8/8 without; deliberate faults in the wiring and the adapter were each caught by a test
- handoff: docs/test_guide.md (S3-HW-3)
- commit: see branch P3.S1.T3-shared-max31855-driver
- notes: driver decoding matches the removed in-project driver on 200 million frames, except that readings above 1372 C (end of the K-type range) are now rejected as noise. The app now waits 200 ms before the first reading (datasheet tCONV_PU). `lint.sh` refreshes its build description on every run. deps.json pins an unreleased ws-hal commit until v0.6.0 is tagged.

## P3.S1.T3 — closeout: bench check passed, ws-hal v0.6.0 released
- date: 2026-12-26
- outcome: done
- tests: lead ran S3-HW-3 on the NUCLEO-F767ZI SELV bench and reported a pass (user gate); all host gates re-run with every library pinned by tag
- handoff: docs/test_guide.md (S3-HW-3)
- commit: see branch P3.S1.T3-shared-max31855-driver
- notes: ws-hal-stm32f7-embedded-c v0.6.0 is the same commit the bench check used (1225a43), so nothing changed after the test. `ws-tools` `sync.sh` now also keeps one checkout per pinned version in `$WS_ROOT/ws-cache/libs/`, and the project's CMake uses those first. max31855 is listed as bench-verified in the `ws-drivers-embedded-c` catalog.

## P3.S1.T4 — audit hardening
- date: 2026-12-26
- outcome: done-with-notes (all host gates pass; repeat of S3-HW-3 on the bench pending, so the branch is not merged)
- tests: 8/8 Unity suites on host-debug, host-release, host-disco-debug and host-asan; clang-tidy 0 findings on host and target code; all target presets build; deliberate faults in the latch, the restart handling, the config checks and the header generator were each caught, and planted bugs were found by the sanitizers and by the target lint
- handoff: docs/test_guide.md (S3-HW-3)
- commit: see branch P3.S1.T4-audit-hardening
- notes: safety_monitor used to drop latched faults when the app restarted; they now stay until ResetFault or an MCU reset. `initialize()` can be repeated on the same bus or a reset one, is refused while the system runs, and leaves the heater OFF when it fails. `ws_app_start()` takes no argument and `ws_app_panic()` never returns, as in embedded_c_tech_spec.md §8.1. `user_types.h` is generated; edit `include/system/reflow_types.h` instead. base_tech_spec.md now allows collection repositories (lead decision).

## P3.S1.T4 — closeout: bench check passed
- date: 2026-12-27
- outcome: done
- tests: lead ran S3-HW-3 on the NUCLEO-F767ZI SELV bench and supplied the log (user gate); CI green on the same firmware with the pinned stm32 v0.2.0 toolchain
- handoff: docs/test_guide.md (S3-HW-3)
- commit: see branch P3.S1.T4-audit-hardening
- notes: plugging the probe back in turned faults=0x0022 into 0x002A. The extra bit is SENSOR_NOISE: at least one 10 Hz sample was rejected between two 1 Hz log lines, most likely contact bounce. The fault latched and the SSR stayed OFF, as designed; only the guide's expected value was incomplete, and it now says so. That code did not change in this task. RESET cleared all faults.

## P3.S2.T1 — profile engine & built-in/RAM profiles
- date: 2026-12-27
- outcome: done-with-notes (all host gates pass; lead approval pending, so the branch is not merged)
- tests: 10/10 Unity suites on host-debug, host-release, host-disco-debug and host-asan; clang-tidy 0 findings on host and target code; all target presets build; 54 deliberate faults in the engine and the system were each caught by a test (five needed a stronger test first)
- handoff: src/systems/oven_control/oven_control.h
- commit: see branch P3.S2.T1-profile-engine
- notes: lead chose the starter profiles, edit limits, slow-oven rule and end-of-run temperature (project_understanding.md §14). `oven_control` is built and tested but not started by the app: P3.S2.T2 wires it in together with the control loop. Its command slots grew from 32 B to 128 B so a profile is saved in one message. Events have their own DropOldest queue (review finding): a refused sample would fail temp_sampling and starve the watchdog. New events `ProfileSelected` and `CommandRejected`. Targets may not fall from one segment to the next, and ramps below 0.1 C/s are refused. Second review: Opus 5.6 instead of Neon (Antigravity quota, lead approved): 0 critical, 0 major, 5 minor, all addressed (3 test gaps closed, one static assert, three limits documented). Third review: Neon `high` on 6ade429: 0 critical, 0 major, 2 minor. Fixed on the lead's decision (2026-12-30): a default profile outside the limits can no longer be selected and raises a warning; Neon reviewed that change too (0 critical, 0 major, 2 minor, both fixed). Declined: a ramp-time overflow that needs a reading near -42,850 C.

## P3.S2.T1 — closeout: approved by the lead
- date: 2026-12-30
- outcome: done
- tests: CI green on 2668138; 10/10 Unity suites on four host presets, all target presets build, clang-tidy 0 findings, 54 deliberate faults caught. Not run on the board: the app does not start `oven_control` until P3.S2.T2
- handoff: docs/project_plan.md (contract for P3.S2.T2 under P3.S2.T1)
- commit: see branch P3.S2.T1-profile-engine
- notes: lead approved the merge to main (Gate 4). 2668138 moves one check from initialize to setup as the last review suggested; it was checked by its author and CI only. Open for P3.S2.T2: calibration offset limit, a new abort reason for an inhibited heater, and re-initializing `oven_control` when a setting changes a profile limit.

## P3.S2.T2 — PID, heater window, override and Tier-2 settings
- date: 2026-12-30
- outcome: done-with-notes (all host gates pass; board check S3-HW-4 and lead approval pending, so the branch is not merged)
- tests: 12/12 Unity suites on host-debug, host-release, host-disco-debug and host-asan; clang-tidy 0 findings; all target presets build (57 KiB flash, 8 KiB RAM); 134 deliberate faults were each caught by a test. The new `control_loop_test` runs the real application on a simulated oven
- handoff: docs/project_plan.md (notes under P3.S2.T2), docs/test_guide.md (S3-SIM-1, S3-HW-4)
- commit: see branch P3.S2.T2-control-loop
- notes: `oven_control` now runs in the app and is part of the watchdog feed. The PID gains come from a simulated oven and must be tuned on the dummy load. `HeaterWindowUpdated` keeps saying ON through pauses shorter than 5 s at duty 0: every OFF restarts the rate-of-rise check (F3), so a loop switching between 0 and a little heat would have blinded it. The button is also sampled in the 20 ms heater interrupt, so a short tap is not missed. The calibration limit went from 50 to 10 C. There is no `scheduler.*`, because `heater_output` already owns the window. Neon review (`high`) of 253b045: 0 critical, 3 major, 3 minor. Fixed: repeated overrides reset the time limits; a segment could ramp from below the oven temperature; `oven_control` could miss changed safety limits, so it now reads them every step; F4 is checked at once when the limit drops; weak test assertions; stale comments. The F15 finding is a tuning note for P3.S4.T1.

## P3.S2.T2 — browser simulator (addition requested by the lead)
- date: 2026-12-31
- outcome: done-with-notes (for the lead's test pass; `--board` was tried only with made-up serial lines, because no board was connected)
- tests: 13/13 suites on host-debug, host-release, host-disco-debug and host-asan; the new `ui_sim_test` reaches all ten fault codes through the real application and checks the bridge and the board parser; clang-tidy 0 findings; `--sim`, `--sim-demo` and `--sim-run` unchanged. In a browser: a full SAC305 run (peak 236.5 C, 912 s, as in `--sim-run`), a broken wire during a run, and recovery with `ResetFault`. Neon review (`high`): 0 critical, 6 major, 6 minor, all fixed. Second Neon review: fit to commit, 5 minor, fixed afterwards and checked by their author and the tests only
- handoff: docs/test_guide.md (S3-SIM-2)
- commit: see branch P3.S2.T2-control-loop
- notes: host tooling only; no firmware source changed. `reflow_ui_sim` runs the real application on the simulated oven and speaks one text command per line in, JSON lines out; `tests/sim/ui/bridge.py` paces it and serves the page. The bridge runs on the host because the build container publishes no ports. The page has its own chart and icons instead of Chart.js, Tailwind and Lucide, because this repository holds no fetched files. F5, F15 and F16 are shown but cannot be changed: the firmware has no command for them. `--board` draws the serial telemetry of the real board, view only.

## P3.S2.T2 — live board check and board-view fixes
- date: 2026-12-31
- outcome: done-with-notes (S3-HW-4 passed; the lead's simulator pass and merge approval are pending)
- tests: S3-HW-4 on the NUCLEO-F767ZI SELV bench with `target-debug` of 68d32b4, run by a fresh Opus 5.6 agent, log checked again by the orchestrator. 717 readings in one unbroken stretch of 12 min 2 s: all `state=VALID faults=0x0000 ssr=OFF`, longest gap 1.01 s, chamber 27.00 to 27.50 C. PF12 (SSR drive) read 0 in latch and pin in every decoded read, with the CPU running. The lead pressed `B1` several times: no effect, and `D1` stayed dark. Six restarts at the start of the log (`reset pin`) were the lead pressing RESET by mistake; the stretch starts after them. After the fixes: 13/13 suites on host-debug, `ui_sim_test` 20/20, and on the board: Ctrl-C, SIGTERM and closing the terminal leave no container behind, no page control can send a command, and a restart is logged in the right order
- handoff: docs/test_guide.md (S3-HW-4, S3-SIM-2)
- commit: see branch P3.S2.T2-control-loop
- notes: the first use of `--sim-ui --board` on real hardware found four faults, all fixed; no firmware source changed. (1) Stopping it left the monitor container running and reading the serial port, so the next reader lost data: bash does not run a trap while it waits in `cat`, so `scripts/monitor.sh` now waits for `cat` in the background. (2) The simulator's fault buttons were still visible for a real board; the bridge refused every press. (3) Greyed-out controls still worked from the keyboard. (4) Boot lines were logged with the uptime of the boot before. Neon review (`high`) of these fixes: 0 critical, 3 major, 5 minor, all fixed (among them: quick repeated restarts were not shown, and closing the terminal still left the reader running). `scripts/monitor.sh` now exits 1 with a message when the board is unplugged; it used to exit 0. Second Neon review: those eight resolved; it found 1 major and 1 minor in the new tests only (a signal ignored by the caller, cleanup), fixed afterwards and checked by their author and the tests only. Not tested on the board: a run or a fault, because this firmware cannot start a run there, and a cold power-on.

## P3.S2.T2 — fixed port for the browser simulator
- date: 2026-12-31
- outcome: done
- tests: 13/13 suites on host-debug, host-release, host-disco-debug and host-asan, `ui_sim_test` 21/21; started on 20740, and a second start refused with a message
- handoff: docs/test_guide.md (S3-SIM-2)
- commit: see branch P3.S2.T2-control-loop
- notes: lead decision: `--sim-ui` listens on 20740, reserved with `portmap` as `reflow-oven-sim-ui`, and the lead's computer reaches it through a tunnel from its own port 20000. Port 20000 on the development machine belongs to another project. A busy port is now an error instead of a move to the next free one, which a tunnel would not follow and which could take a port reserved for something else. Not reviewed by another model: a small change to host tooling.

## P3.S2.T2 — correction: same tunnel port at both ends
- date: 2026-12-31
- outcome: done
- tests: none needed (documentation only)
- handoff: docs/test_guide.md (S3-SIM-2)
- commit: see branch P3.S2.T2-control-loop
- notes: replaces the tunnel described in the entry above. Lead decision: the simulator uses port 20740 on both machines, `ssh -L 20740:127.0.0.1:20740 <user>@<host>`, because port 20000 will be forwarded for the other project.

## P3.S2.T2 — closeout: approved by the lead
- date: 2027-01-01
- outcome: done
- tests: S3-HW-4 passed on the NUCLEO-F767ZI SELV bench (firmware of 68d32b4; only a comment in the firmware source has changed since). The lead tried the browser simulator and approved it. CI green on b29fcc3; 13/13 suites on four host presets, all target presets build, clang-tidy 0 findings. A real run on the board is not tested: nothing can start one there until P3.S3.T1
- handoff: docs/project_plan.md (notes for P3.S3.T1, P3.S4.T1 and P6 under P3.S2.T2)
- commit: see branch P3.S2.T2-control-loop
- notes: lead approved the merge to main (Gate 4). Two comments from the last engine review are corrected, in `profile_engine.c` and its test. Left as it is: a hold that starts right at the end of the allowed 120 s lateness, in a segment to the highest target, can end less than 100 ms early. Open: the PID gains are provisional until they are tuned on the dummy load (P3.S4.T1).

## P3.S3.T1 — host link: serial protocol, `host_link`, and tools to use it
- date: 2027-01-02
- outcome: done-with-notes (software complete; the lead's board check S3-HW-5 and merge approval are pending)
- tests: 16/16 suites on host-debug, host-release, host-disco-debug and host-asan; clang-tidy 0 findings; all target presets build (74 KB flash, 14 KB RAM). New: `reflow_proto_test` (every field of every message, every single-byte error, noise), `host_link_test`, and `link_loop_test`, where the real application on a simulated oven is operated only through its UART. About 75 deliberate faults in the new code were each caught by a test, six of them only after better tests; two more change nothing visible. On the NUCLEO-F767ZI SELV bench, without starting a run: 397 telemetry frames in 40 s without a gap, 27 commands answered within 0.2 s, SSR never ON, and the text console back after the computer left; 28 minutes of watching before the review fixes (16,910 frames) and 15 minutes after them (8,957 frames, none missing) without a fault. `reflow_proto` also compiles and works from C++23 (g++ 15, clang 21)
- handoff: docs/protocol_host_link.md, docs/test_guide.md (S3-HW-5), docs/project_plan.md (notes for P3.S4.T1, P4 and P5 under P3.S3.T1)
- commit: see branch P3.S3.T1-host-link
- notes: lead decisions in docs/project_understanding.md §14. The first review (Neon) found three critical faults, all fixed and now covered by tests: a flood of commands kept `B1` from aborting, the same flood hid the heater state from `safety_monitor` (F3, F5, F15), and a delayed `StartRun` could start the heater after a break or restart. It also found five major ones in the tools, the page and the checks of `GetStatus` and `KeepAlive`, fixed as well. A second review confirmed the critical fixes and found four major faults, all fixed: `StartRun` was possible before the first telemetry after a start, and `reflow_link` took the wrap of the clock for a restart, sent commands before it knew the board's time, and sent a command whose predecessor the oven had refused. One of these fixes made the link drop on the real board whenever a millisecond passed while it read, which no test with a standing clock could show; fixed, with a test. A third review found the firmware sound, and two major faults around it, fixed: two tests of the tools checked nothing, and `reflow_link` took a lost answer for a yes. The fourth review: fit to commit. Left as it is: `reflow_link` may miss a restart of the oven after more than 24 days of uptime, for a minute and a half in every 100 minutes; after a full line, the computer may get one old event before the newest 16. The message structs moved from `reflow_events.h` to `reflow_messages.h`, so bus and wire share one definition. The UART got an interrupt-driven mode in the public `ws-hal-stm32f7-embedded-c` `v0.7.0` (two Neon reviews: 3 major and 3 minor fixed, then fit to release). The old firmware, just before it was replaced, showed `faults=0x0408` after 97 minutes: `SENSOR_NOISE` and `UNCOMMANDED_HEAT`, heater OFF. The cause is unknown, because flashing cleared it; the lead was asked. CI: the toolchain image, a 770 MB download, is now fetched by its own job and kept; before, one run hung and another hit the new 30-minute limit.

## P3.S3.T1 — actions in T3 Code
- date: 2027-01-02
- outcome: done
- tests: 16/16 suites on host-debug, host-release, host-disco-debug and host-asan, run through the `Run tests` action's own command; `test_stop_ends_the_page_server_only` is new. Each start action (simulator, board view, board control) was started and stopped from a shell, and left no container, process or open port behind; no run was started. The lead confirmed the buttons in T3 Code
- handoff: README.md, docs/test_guide.md (S3-SIM-2)
- commit: see branch P3.S3.T1-host-link
- notes: lead request. `t3.json` has actions to start the simulator, the board view and the board control, to stop any of them, and to run the tests. T3 Code keeps its own copy of the actions. `scripts/test.sh --sim-ui --stop` is new: it stops the page server on the port and leaves any other program there alone. Not reviewed by another model: a small change to host tooling.

## P3.S3.T1 — closeout: approved by the lead
- date: 2027-01-02
- outcome: done
- tests: S3-HW-5 passed on the NUCLEO-F767ZI SELV bench, all six steps, run by the lead with the firmware of 8113caa. CI green on 8113caa
- handoff: docs/project_plan.md (notes for P3.S4.T1, P4 and P5 under P3.S3.T1)
- commit: see branch P3.S3.T1-host-link
- notes: lead approved the merge to main (Gate 4). The `faults=0x0408` that the entry for the host link left open: the lead touched the thermocouple that afternoon, and during the tests before. That fits both faults, a jumping reading and a rise with the heater OFF.

## P3.S3.T1 — smaller toolchain image
- date: 2027-01-02
- outcome: done
- tests: in the new image: 16/16 suites on host-debug, host-release, host-disco-debug and host-asan; clang-tidy 0 findings; format check clean; all target presets build. The target-debug, target-release, target-disco-debug and target-disco-release firmware is identical, byte for byte, to the firmware built with the old image
- handoff: .github/workflows/ci.yml
- commit: see branch P3.S3.T1-toolchain-image
- notes: lead decision: `ws-workspaces/stm32` `v0.3.0` leaves out the C++ library for ARM, which C firmware does not use. The image is 2.45 GB instead of 5.25 GB. STM32 C++ firmware gets its own image, `stm32-cpp`, when a project first needs it; the lead's embedded C++20 spec says so.
