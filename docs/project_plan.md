# project_plan.md — Reflow Oven Controller (`reflow_oven`)

**Status:** accepted (2026-11-24) · **Amended:** 2026-12-09 (`NUCLEO-F767ZI` pivot + Web UI → ESP32 → Screen), **2026-12-10** (defer Stage 5 H3 mains until post-Phase 5 ESP32 wireless STM32 flashing + add `S5.4` Bench-to-Oven Transfer & Re-Verification Gate) & **2026-12-19** (full spec sync: `base_tech_spec.md`, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, staged `web_ui_tech_spec.md`; aligned Gate 3.5 / Gate 4A–4B, manifest/org-scan/lifecycle rules, §13.1 ESP-IDF quarantine, and Phase 4+ D22 Multi-Display Contract) · **Date:** 2026-11-07 · **Inputs:** `base_tech_spec.md` §8–§9/§13, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, `hardware_tech_spec.md`, `web_ui_tech_spec.md` (Phase 4+), `project_understanding.md`, `testing_spec.md`, `git_workflow.md`

> **2026-12-09 / 2026-12-10 Strategic Pivot & Sequencing Notes (Lead-Directed):**
> - **Completed work preserved untouched:** Phase 0 (`phase-0`), Phase 1 S1.1 (design + desk review signed 2026-11-25), Phase 1 S1.2 Stages 1–4 low-voltage bench checks (`P1.S2.T1`: passed Stages 1–3 on DISCO prior to `U9` short; Stage 4 `N-U4`/`N-U11`/`N-F6` + live `B4`/`B5`/`B6` fault-latch & reset verified on `NUCLEO-F767ZI` 2026-12-10), and Phase 2 `S2.1–S2.4` software/HAL/multi-board work remain intact — nothing is re-run from Phase 0.
> - **2026-12-10 Bench-to-Oven Sequencing Amendment:** **Stage 5 (`P1.S2.T2`, H3 240 VAC mains & oven modification) is deferred until after Phase 5 ESP32 wireless bridge + wireless STM32 flashing is working**, so the hardware moves from the bench breadboard into the oven enclosure **once** without pulling the controller back out to re-flash via USB ST-Link. Before energizing 240 VAC mains, new Stage **`S5.4`** executes a mandatory **Post-Relocation Low-Voltage Re-Check** (`bench_bringup_workbook.md` §5.0 `R1–R6`) to confirm nothing was loosened or miswired during transfer, then completes Stage 5 (`P1.S2.T2`) and the first supervised wireless oven run.
> - **Re-sequenced roadmap:** `P3` Control + framed `host_link` serial protocol (bench dummy load) → `P4` Interactive Web UI over USB (bench dummy load, no screen) → `P5` ESP32 wireless bridge + **wireless STM32 flashing** (`S5.1–S5.3` on bench) → **`S5.4` Bench-to-Oven Transfer, Re-Verification (`R1–R6`) & Stage 5 H3 Mains (`P1.S2.T2`)** → `P6` Dedicated on-oven screen (`STM32F746G-DISCO`) + SD storage + roles → `P7` Integration & Release → `P8` Oven-Made PCB.
> - **Safety & constraint invariants unchanged:** STM32 remains the **sole** real-time thermal control & safety authority (`F1–F5`, hardware `BC547B` pull-down, `K1` 250–300 °C cut-out, `F1` ceramic fuse). Neither the Web UI nor the ESP32 holds safety authority or drives the SSR; wireless STM32 flashing enforces **defense-in-depth (ALL four required simultaneously)**: oven strictly `IDLE`, `SSR=OFF`, authenticated LAN command, **AND a physical intent switch/button** (so no remote user or agent can ever re-flash without physical presence at the oven). Physical abort (`B1` / `PC13`) + status LEDs (`LD1–LD3`) remain on the STM32. Zero Python in project scripts; Gate-1 budgets stay conservative (**≤ 800 KB flash / ≤ 240 KB RAM**) across both F767 and F746 targets.

### Phase Overview

| Phase | Scope | Current Status |
|---|---|---|
| **Phase 0** | Foundations (`$WS_ROOT`, workspace, `ws-error`/`ws-bus`/`ws-hal`, hello VCP) | **COMPLETE (`phase-0`)** |
| **Phase 1** | Hardware design (`S1.1`) + low-voltage bench (`S1.2` Stages 1–4); Stage 5 H3 (`P1.S2.T2`) deferred to `S5.4` | **S1.1 + Stages 1–4 DONE** · Stage 5 → `S5.4` |
| **Phase 2** | Sensing & Safety (`S2.1–S2.3`) + `NUCLEO-F767ZI` pivot (`S2.4`) | **COMPLETE** (bench `N-F6`, `B4/B5/B6` verified) |
| **Phase 3** | Control (`oven_control`, PID, 2 s window) + shared C17 protocol + `host_link` (bench dummy load) | **NEXT** |
| **Phase 4** | Interactive Web UI + thin local C++23 server over USB (bench dummy load only, no screen) | Planned |
| **Phase 5** | ESP32 (`ESP-IDF` C/C++) wireless bridge + **wireless STM32 flashing** (`S5.1–S5.3` on bench) + **`S5.4` Bench-to-Oven Transfer, Low-Voltage Re-Check (`R1–R6`) & Stage 5 H3 Mains (`P1.S2.T2`)** | Planned |
| **Phase 6** | Dedicated on-oven touchscreen (`STM32F746G-DISCO`), SD storage & unified roles | Planned |
| **Phase 7** | Full-system soak, Gate-4 closeout, real PCB reflow & Release | Planned |
| **Phase 8** | Oven-made custom PCB & external display connector | Planned |

**Conventions.** Task IDs are `P<phase>.S<stage>.T<task>` (git commit prefixes use them). Each task is a few hours' work with one deliverable. Briefs are **self-contained** (an executor reads only its stage context + task brief — never the specs). Steps are a **floor, not a script**; the implementer fills the rest to industry standards. **Outputs** are the task's exclusive files-touched surface — touching anything else is an escalation. Every task closes through the four gates (build → unit → integration → user test; `testing_spec.md`). Cross-cutting every task: role-aware contract seams (actor fields present now, enforcement only in P6) · hardware gates wherever energy is involved · host-first simulation (host/Web UI mock first; LVGL PC simulator before any panel in P6) · one commit per task via the git sub-agent.

**Pinned cross-task decisions** (compulsory names — never invented by an executor): message/command names `project_understanding.md` §3.2 · per-system error enums §10 · config tables `k_<periph>_cfg` (`embedded_c_tech_spec.md` §4) · budgets §4 (flash ≤ 800 KB, RAM ≤ 240 KB held across both `nucleo_f767zi` and `stm32f746g_disco`, sampling 100 ms/20 ms, control 1 s/100 ms, touch ≤ 100 ms in P6) · canonical commands `scripts/{build,test,flash,monitor,lint,format}.sh` · lib names `ws-error-embedded-c`, `ws-bus-embedded-c`, `ws-hal-stm32f7-embedded-c`.

---

## Phase 0 — Foundations *(COMPLETE — `phase-0`, 2026-11-24)*

**Gate:** hello-world firmware builds, flashes, and says hello over the console; base libs standalone-tested; CI green.

### S0.1 Family layout bootstrap

**P0.S1.T1 — `$WS_ROOT` + sync + docs store**
- **Deliverable:** `~/ws/` tree (`ws-libs/ ws-sandboxes/ ws-workspaces/ ws-tools/ ws-docs/`), a `sync` entry point in `ws-tools/` that materialises `deps.json` pins into `$WS_ROOT`, and the empty shared docs store.
- **Outputs:** `~/ws/**` (outside the repo), `ws-tools/sync.sh` (workshop repo).
- **Steps:** 1) create the tree; 2) write `sync.sh` (read `deps.json`, materialise pinned refs into `$WS_ROOT/ws-libs/` per `embedded_c_tech_spec.md` §10); 3) document one usage example in its README.
- **Tests:** running sync with a sample pin materialises the pinned checkout; idempotent re-run is a no-op.
- **Learn:** the workshop-vs-cache split — a dependency is *linked*, never copied.

**P0.S1.T2 — `ws-workspaces/stm32` workspace**
- **Deliverable:** `ws-workspaces/stm32` repository (in the `ws-workspaces` org, cloned to `$WS_ROOT/ws-workspaces/stm32/`): pinned Docker image (arm-none-eabi-gcc ≥ 13.2, CMake, Ninja, clang-tidy, **OpenOCD** — Python tooling ruled out, lead decision; flash/debug automation driven through C++ where scripted) and build/flash/monitor entry points.
- **Outputs:** `ws-workspaces/stm32/**` (its own repo in `ws-workspaces` — outside this project tree).
- **Steps:** 1) Dockerfile with pinned toolchain; 2) entry points wrapping build/flash/monitor; 3) verify image builds and compiles a trivial ARM image; 4) record hardware attachment (on-board ST-Link via USB).
- **Tests:** containerized hello-world cross-build; flash dry-run report.
- **Depends:** P0.S1.T1 (workspace sees `$WS_ROOT`).
- **Learn:** environment-as-code — "builds on my machine" dies here.

**P0.S1.T3 — `ws-base-libs` org (lead actions)**
- **Deliverable:** the `ws-base-libs` GitHub organisation exists; publish flow documented.
- **Outputs:** request block for the lead (per `git_workflow.md` §8 style), org verified, README of the flow.
- **Steps:** 1) hand the lead the exact creation block; 2) verify; 3) document workshop → tag → consume flow for the lib tasks ahead.

### S0.2 Repo scaffold

**P0.S2.T1 — repository + skeleton**
- **Deliverable:** `reflow_oven` repo with the full directory skeleton, `deps.json`, toolchain files (target + host), `CMakePresets.json` (`host-debug`/`host-release`/`target-debug`/`target-release`), `.gitignore`, README (canonical commands).
- **Outputs:** repo root scaffold (`CMakeLists.txt`, `cmake/`, `src/`, `tests/`, `config/`, `deps.json`, `README.md`, `.gitignore`).
- **Steps:** 1) lead creates the GitHub repo (request block, `git_workflow.md` §8); 2) scaffold per `embedded_c_tech_spec.md` §12; 3) empty `main` app builds for target and host; 4) size/stack report wired into the build.
- **Tests:** both builds pass with `-Wall -Wextra -Werror`; size report prints.
- **Learn:** the layout is law — where a file lives tells you what it is.

**P0.S2.T2 — canonical scripts + CI**
- **Deliverable:** the six `scripts/` wrappers (running in the workspace container) and a GitHub Actions workflow running gates 1–2 on push/PR.
- **Outputs:** `scripts/*.sh`, `.github/workflows/ci.yml`.
- **Steps:** 1) wrappers per `project_understanding.md` §8; 2) Actions workflow invoking the same scripts; 3) badge/status check.
- **Tests:** CI green on the scaffold; a deliberately broken build turns it red.

### S0.3 Base libraries (workshop → publish → consume)

**P0.S3.T1 — `ws-error-embedded-c`**
- **Deliverable:** typed error value lib: error struct (code + static message + source), severity classes (Recoverable/Degraded/Fatal), `WS_OK`/`WS_FAILED` idiom; standalone host tests; published `v0.1.0` and pinned.
- **Outputs:** `libs/base/ws-error-embedded-c/**` (workshop), then org repo + `deps.json` pin.
- **Steps:** 1) header + impl per `embedded_c_tech_spec.md` §6; 2) host tests (construction, severity, trace); 3) README + quirks; 4) publish, tag, pin, verify consumption.
- **Tests:** standalone host tests green; stub-consumer build against the fetched pin.
- **Learn:** errors are values — a failure is data you route, never a crash you hope against.

**P0.S3.T2 — `ws-bus-embedded-c`**
- **Deliverable:** pub/sub primitive: static message queues, publish/subscribe by type, correlation ids, `publish_from_isr` (enqueue + defer), declared overflow policies (DropOldest/DropNewest/reject), steerable-clock host tests; published and pinned.
- **Outputs:** `libs/base/ws-bus-embedded-c/**`, `deps.json` pin.
- **Steps:** 1) message header shape per `embedded_c_tech_spec.md` §9 (type/source/timestamp/correlation); 2) queue + dispatch; 3) ISR-safe path; 4) tests incl. overflow and correlation; 5) publish + pin.
- **Tests:** standalone host tests (subscribe/receive, correlation round-trip, ISR-publish defers, overflow policies behave).
- **Depends:** P0.S3.T1.
- **Learn:** one inbound queue per system, handlers return promptly — the shape that survives any deployment stage.

### S0.4 HAL core

**P0.S4.T1 — `ws-hal-stm32f7-embedded-c`: rcc + gpio**
- **Deliverable:** HAL skeleton (per-peripheral headers, config → init → interface), `rcc.h` (clock tree as config) and `gpio.h` with `fake/` mirrors and standalone tests; published and pinned.
- **Outputs:** `libs/base/ws-hal-stm32f7-embedded-c/**` (rcc, gpio, fake, tests), `deps.json` pin.
- **Steps:** 1) layout per `embedded_c_tech_spec.md` §11.1; 2) config structs (`k_<periph>_cfg`), init derives clocks/pins; 3) fakes with test seams; 4) tests; 5) publish + pin.
- **Tests:** host tests on fakes; target build clean; on-target smoke (GPIO toggle observed) where a board is attached.
- **Learn:** registers are reached only through the HAL; clock trees and pin muxing are *inputs*, not homework.

**P0.S4.T2 — timebase + UART console**
- **Deliverable:** `timebase.h` (µs ticks, delays) + `uart.h` console (logging seam) + fakes + tests; on-target hello over ST-Link VCP.
- **Outputs:** HAL `timebase/`, `uart/`, fakes, tests; `boards/stm32f746g_disco/board_init.c` + `src/app/app_api.c` hello path.
- **Steps:** 1) 32-bit TIM2-based 1 MHz monotonic timebase (leaving `SysTick_Handler` free for FreeRTOS); 2) UART driver + tiny printf seam (D9); 3) host tests (fake clock steers); 4) flash + observe hello.
- **Depends:** P0.S4.T1.
- **Learn:** the timebase everything else will trust; why logging is a seam, not `printf` scattered around.

---

## Phase 1 — Hardware (breadboard first)

**Gate:** low-voltage breadboard prototype energised and verified per `hardware_tech_spec.md` §6 (`P1.S2.T1` — Stages 1–4 complete on bench as of 2026-12-10); H3 240 VAC oven wiring (`P1.S2.T2` / Stage 5) deferred by lead decision to **`S5.4`** (post-Phase 5 wireless STM32 flashing) with mandatory post-relocation re-checks before mains energising. **Rule:** nothing here is software; records live in `hardware/`.

### S1.1 Design *(COMPLETE — desk review signed 2026-11-25)*

**P1.S1.T1 — KiCad feasibility spike**
- **Deliverable:** recorded answer — can an agent drive KiCad natively (CLI/IPC/its text formats) or via a wrapper? **No Python** (lead decision) — a wrapper, if needed, is C++ (and would bind `cpp23_tech_spec.md` if it graduates to a governed tool — delta confirmation then). Spike artifacts kept out of the governed tree (`tmp/`), decision + evidence in `hardware/notes/`.
- **Outputs:** `reflow_oven/tmp/kicad_spike/**`, `hardware/notes/kicad_spike.md`.
- **Steps:** 1) try native (KiCad CLI/IPC, direct s-expression authoring); 2) if needed, a minimal **C++** wrapper attempt; 3) record verdict, limits, and the path forward.
- **Tests:** a tiny schematic can be created/annotated/exported by the chosen path.

**P1.S1.T2 — power chain design**
- **Deliverable:** power-chain schematic (PMT-12V35W2BA → LM2596 → 5 V rail → board), hazard analysis + fail-safe record (H3/H2 blocks per `project_understanding.md` §5), generated BOM, procurement list (thermal cut-out, mains fuse + holder, SD card); `$WS_ROOT/ws-docs/TO_COLLECT.md` resolved (every catalog document present).
- **Outputs:** `hardware/schematics/power_chain.*`, `hardware/safety/hazard_analysis.md`, `hardware/safety/fail_safe_record.md`, `hardware/bom/` (generated).
- **Steps:** 1) schematic with fuse, cut-out, isolation boundary; 2) hazard analysis incl. single-fault (SSR shorted → heater stuck on); 3) BOM generated from sources; 4) procurement list for the to-procure parts.
- **Tests:** ERC clean; every H3 row of the `hardware_tech_spec.md` §2 escalation table present.
- **Learn:** the hazard-class table decides what paperwork saves your life.

**P1.S1.T3 — control-side design**
- **Deliverable:** control-side schematic + wiring docs: MCU ↔ MAX31855 (SPI), MCU → BC547B → SSR input, thermocouple entry; pin-to-pin wiring document; **`hardware/wiring/pin_map.md` fully verified** (Verify column cleared against UM1907 + MCU datasheet — schematic freeze gate).
- **Outputs:** `hardware/schematics/control_side.*`, `hardware/wiring/breadboard_wiring.md`.
- **Tests:** ERC clean; wiring doc is text-reviewable pin-to-pin.

### S1.2 Build & verify *(Stages 1–4 COMPLETE on bench 2026-12-10; Stage 5 `P1.S2.T2` deferred to `S5.4` post-Phase 5 wireless flashing)*

**P1.S2.T1 — breadboard assembly + staged energising *(BENCH VERIFIED 2026-12-10)***
- **Deliverable:** assembled breadboard (power + control side), unpowered checks passed, rails staged-energised with recorded voltages/currents. *(Stages 1–2 Alt Option C 5.10 V buck + Stage 3 BC547B SSR driver `F1–F5` verified; Stage 4 `N-U4`/`N-U11`/`N-F6` (`3.3 V` / `CS=3.30 V`) and live fault latch `B4`/`B5`/`B6` verified on `NUCLEO-F767ZI` in `hardware/safety/bench_bringup_workbook.md`.)*
- **Outputs:** `hardware/safety/bench_bringup_workbook.md`, `hardware/safety/verification_record_power.md`, wiring updates.
- **Steps:** 1) assemble; 2) continuity/insulation/polarity checks; 3) staged power (current-limited, rails before loads); 4) record measured values.
- **Tests:** verification record complete per `hardware_tech_spec.md` §6 steps 1–3.
- **Learn:** first power is always current-limited and observed.

**P1.S2.T2 — oven modification + H3 sign-off *(DEFERRED → executed in `S5.4` as `P5.S4.T2` after ESP32 wireless STM32 flashing & post-relocation re-check `P5.S4.T1`)***
- **Deliverable:** oven wired: fuse, thermal cut-out, SSR in series with the heater, thermocouple in the chamber; H3 verification + written lead sign-off before first mains connection.
- **Outputs:** `hardware/wiring/oven_wiring.md`, `hardware/safety/hazard_analysis.md` (updated), `hardware/safety/signoff_h3.md`.
- **Tests:** post-relocation low-voltage re-check (`bench_bringup_workbook.md` §5.0 `R1–R6`), unpowered checks on the mains side; staged first connection with the disconnect within reach; cut-out proven (heat gun test).
- **Depends:** `P1.S2.T1`, `P5.S3.T1` (ESP32 wireless bridge + wireless STM32 flashing verified on bench), `P5.S4.T1` (post-relocation re-check), and to-procure H3 parts (`F1`, `K1`) received.
- **Learn:** the disconnect within reach is part of the design.

---

## Phase 2 — Sensing & Safety *(COMPLETE — software approved + `S2.4` `NUCLEO-F767ZI` bench sensing/fault latch verified 2026-12-10)*

**Gate:** trustworthy temperature stream on the bench; every F1–F5 trip proven on host and spot-checked on target (`NUCLEO-F767ZI`).

### S2.1 SPI + sensor path *(Software COMPLETE — `P2.S2.T3` runs on `NUCLEO-F767ZI` in `P2.S4.T3`)*

**P2.S1.T1 — HAL `spi.h`**
- **Deliverable:** SPI in the HAL (config → init → interface), fake + tests, pinned.
- **Outputs:** HAL `spi/`, fakes, tests.
- **Tests:** host tests (transfer, busy, error paths).
- **Depends:** P0.S4.T1.
- **Learn:** synchronous transfers first; DMA is an optimization you earn later.

**P2.S2.T1 — MAX31855 driver**
- **Deliverable:** sensor driver (frame decode, sign/units to °C ×100, fault bits → `SENSOR_OPEN/SHORT/NOISE`) with scripted-frame host tests.
- **Outputs:** `src/drivers/max31855/**`, tests.
- **Steps:** 1) frame format + conversion; 2) fault-bit mapping per `project_understanding.md` §10; 3) tests with injected frames (good, open, short, noisy).
- **Depends:** P2.S1.T1.

**P2.S2.T2 — `temp_sampling` system**
- **Deliverable:** the system: 100 ms task, filter, validity classification, publishes `TemperatureSampled`; host tests vs in-process bus.
- **Outputs:** `src/systems/temp_sampling/**`, tests.
- **Tests:** cadence, conversion, classification, SPI-fault path; queue behavior per §3.3 table.
- **Depends:** P2.S2.T1, P0.S3.T2.

**P2.S2.T3 — on-target sensor bring-up**
- **Deliverable:** real thermocouple readings on the bench (room-temp plausible; warm response visible via console).
- **Outputs:** `hardware/notes/bringup_sensing.md`, on-target test additions.
- **Depends:** P2.S2.T2, P1.S2.T1.

### S2.2 Safety *(COMPLETE — host & target build green)*

**P2.S3.T1 — `safety_monitor` system**
- **Deliverable:** independent watchdog system: thresholds (config), runaway slope, staleness, trip + clear/reset semantics; F1–F5 host matrix green.
- **Outputs:** `src/systems/safety_monitor/**`, tests (fault-injection suite).
- **Tests:** `testing_spec.md` F1–F5 exact; independence from `oven_control` state.
- **Depends:** P2.S2.T2.
- **Learn:** a safety system that shares state with the thing it protects is not a safety system.

**P2.S3.T2 — fault seam**
- **Deliverable:** `FaultRaised`/`FaultCleared` events + clear/reset command seam wired (Web UI banner arrives in P4; on-oven banner in P6); on-target trip spot-check (open the thermocouple → output path held off).
- **Outputs:** `src/systems/safety_monitor/**`, `src/include/` shared types.
- **Depends:** P2.S3.T1.

### S2.4 `NUCLEO-F767ZI` Board Pivot & Bench Resume *(IMMEDIATE NEXT STAGE)*

**Goal:** Unblock live bench bring-up on the lead's on-hand `NUCLEO-F767ZI` (same `STM32F7` HAL family) without redoing completed phases and while keeping `boards/stm32f746g_disco/` intact for Phase 6.

**P2.S4.T1 — `NUCLEO-F767ZI` docs, verified pin map & HAL `v0.3.0` (`USART3` + configurable F7 device)**
- **Deliverable:** NUCLEO-F767ZI reference docs (`UM1974`, `DS11532`, `RM0410`, `ES0334`) present in `$WS_ROOT/ws-docs/`; verified `hardware/wiring/pin_map_nucleo_f767zi.md` (SSR drive on a verified Hi-Z-at-reset GPIO, `SPI1` `PA5`/`PA6` + `CS` `PD14` for MAX31855 since LQFP144 has no Port I and `PB14` is red LED `LD3`, `USART3` `PD8`/`PD9` ST-Link VCP, `B1`/`PC13` physical abort, `LD1–LD3`, `JP3`/`E5V`, plus reserved secondary `USART6` `PG14`/`PG9` for Phase 5 ESP32); `ws-hal-stm32f7-embedded-c` bumped to **`v0.3.0`** adding `WS_RCC_PERIPH_USART3` / `WS_UART_3` (APB1) and CMake `WS_HAL_STM32F7_DEVICE` (`STM32F746xx` default / `STM32F767xx`) — `SPI1`, `USART6`, and `8 MHz` HSE bypass PLL are already supported in `v0.2.0` — tagged and pinned in `deps.json`.
- **Outputs:** `$WS_ROOT/ws-docs/` (Nucleo docs), `hardware/wiring/pin_map_nucleo_f767zi.md`, `ws-hal-stm32f7-embedded-c` `v0.3.0`, `deps.json` pin.
- **Steps:** 1) collect Nucleo/F767 docs into `$WS_ROOT/ws-docs/`; 2) verify every Nucleo pin against `UM1974` + `DS11532` (confirm SSR pin has no reset pull-up/debug conflict); 3) add `WS_UART_3` + `WS_HAL_STM32F7_DEVICE` + fake/tests in `ws-hal-stm32f7-embedded-c` (`v0.3.0`); 4) pin in `deps.json`.
- **Tests:** standalone HAL host tests green (incl. `WS_UART_3` & `8 MHz` HSE → 216 MHz PLL); cross-build clean for both `STM32F746xx` and `STM32F767xx`.
- **Depends:** P2.S1.T1.

**P2.S4.T2 — `boards/nucleo_f767zi/` target + board-configured MAX31855 pins**
- **Deliverable:** `boards/nucleo_f767zi/` (`board_init.c`, `board_pins.h`, `stm32f767xx_flash.ld`) alongside untouched `boards/stm32f746g_disco/`; `src/drivers/max31855/max31855.c` refactored to read SPI instance/pins from board config (removing hardcoded DISCO `PI1`/`PB14`/`PA8`); `ws_board` hooks for physical abort button (`B1`/`PC13`) and status LEDs (`LD1`/`LD2`/`LD3`); multi-board `CMakeLists.txt` / `CMakePresets.json` / `scripts/{build,flash}.sh` / CI + verified ST-Link/V2-1 udev PID `0483:374b`.
- **Outputs:** `boards/nucleo_f767zi/**`, `boards/stm32f746g_disco/board_pins.h`, `src/drivers/max31855/**`, `include/system/ws_board.h`, `CMakeLists.txt`, `CMakePresets.json`, `scripts/{build,flash}.sh`, `.github/workflows/ci.yml`.
- **Tests:** host tests (5/5 Unity suites) green; `target-debug`/`target-release` build clean for **both** `nucleo_f767zi` and `stm32f746g_disco` within ≤ 800 KB flash / ≤ 240 KB RAM; lint/format clean; Nucleo flashes and prints `reflow_oven: hello world` over ST-Link VCP (`USART3`).
- **Depends:** P2.S4.T1.

**P2.S4.T3 — Nucleo Stage 3–4 breadboard wiring, `P1.S2.T1` sign-off & `P2.S2.T3` live sensing**
- **Deliverable:** `hardware/wiring/breadboard_wiring_nucleo_f767zi.md` + Stage 3–4 Nucleo addendum in `hardware/safety/bench_bringup_workbook.md` (reusing already-passed Stage 1–2 Alt Option C 5.10 V buck and BC547B SSR driver); lead completes Stage 3–4 on `NUCLEO-F767ZI`, signs **`P1.S2.T1`**, runs **`P2.S2.T3`** (`B1–B6`: room temp, warm pinch, open-TC trip holds SSR OFF, reconnect latch invariant), and cuts **`phase-2`** tag.
- **Outputs:** `hardware/wiring/breadboard_wiring_nucleo_f767zi.md`, `hardware/safety/bench_bringup_workbook.md`, `hardware/notes/bringup_sensing.md`, `phase-2` tag.
- **Tests:** `P1.S2.T1` verified & signed on Nucleo; `P2.S2.T3` `B1–B5` PASS on target (`ssr=OFF` on open TC).
- **Depends:** P2.S4.T2.

---

## Phase 3 — Control & Framed Serial Protocol (`oven_control` + `host_link`)

**Gate:** dummy load ramps along a test profile on `NUCLEO-F767ZI` within tolerance; physical `B1` abort, serial `AbortRun`, and `F1–F5` interlocks verified; framed `host_link` protocol verified end-to-end over USB VCP.

### S3.1 Output

**P3.S1.T1 — HAL `timer.h` + windowed output**
- **Deliverable:** timer-driven on/off output with 2 s window, min-off-time protection, default-off; fake + tests.
- **Outputs:** HAL `timer/`, `src/drivers/heater_output/**`, tests.
- **Tests:** window boundaries, default-off at init/reset, min-off-time honored.
- **Depends:** P0.S4.T1.
- **Learn:** time-proportional control of a zero-crossing SSR — why fast PWM is wrong here.

**P3.S1.T2 — heater safety interlock *(COMPLETE 2026-12-26; added after the full-repo audit)***
- **Deliverable:** one owner for the SSR pin (`ws_board`); latched safety kill in `heater_output` that only `safety_monitor` releases; command timeout; `F15`/`F16` plausibility checks; IWDG, CPU fault handlers and reset-cause banner; injected bus locking.
- **Outputs:** `boards/common/**`, `src/drivers/heater_output/**`, `src/systems/{safety_monitor,temp_sampling}/**`, `src/app/app_api.c`, tests, `hardware/safety/**`; upstream `ws-hal-stm32f7-embedded-c` `v0.5.0` and `ws-bus-embedded-c` `v0.2.0`.
- **Tests:** `heater_safety_integration_test` judges the physical pin; on target, the `target-drill` bench drill (`docs/test_guide.md`).
- **Contract for `P3.S2`:** call `ws_heater_output_set_duty()` at least once a second; publish `HeaterWindowUpdated` from the `oven_control` task, **never** from the heater tick interrupt; treat `WS_HEATER_OUT_INHIBITED` as an aborted run. Before running `safety_monitor` as its own task, keep the watchdog feed tied to every critical task, not only the main loop.
- **Depends:** P3.S1.T1.
- **Learn:** two drivers that each pass their tests can still defeat each other when wired together.

**P3.S1.T3 — shared MAX31855 driver *(COMPLETE 2026-12-26)***
- **Deliverable:** the thermocouple driver comes from `ws-drivers-embedded-c` through `ws-io-embedded-c` and the SPI adapter in `ws-hal-stm32f7-embedded-c`; the in-project copy is removed; the first reading waits for the sensor's 200 ms power-up time.
- **Outputs:** `boards/common/board_thermocouple.c`, `include/system/board.h`, `src/app/app_api.c`, `src/systems/temp_sampling/**`, `deps.json`, `CMakeLists.txt`, tests; upstream `ws-hal-stm32f7-embedded-c` `v0.6.0`.
- **Tests:** `board_thermocouple_test` on both boards' pins; `app_wiring_test` checks the power-up wait; on target `S3-HW-3` (`docs/test_guide.md`).
- **Depends:** P3.S1.T2.
- **Learn:** keep what the board knows (pins) apart from what the chip knows (its data format), and the chip half can be reused anywhere.

**P3.S1.T4 — audit hardening *(COMPLETE 2026-12-27)***
- **Deliverable:** the smaller findings of the full-repo audit: a sanitizer test build; static analysis of target-only code; `-Werror` on our code only; a fixed CI toolchain; the board's real crystal frequency for `SystemCoreClockUpdate()`; `isystem.h`, `user_api.h` and a generated `user_types.h` matching the current specs; latched faults that survive an app restart.
- **Outputs:** `CMakeLists.txt`, `CMakePresets.json`, `cmake/**`, `scripts/**`, `.github/workflows/ci.yml`, `include/**`, `src/**`, tests; upstream `ws-workspaces/stm32` `v0.2.0`.
- **Tests:** all host suites on four presets (`host-asan` runs them under the address and undefined-behaviour sanitizers); on target, repeat `S3-HW-3` (`docs/test_guide.md`).
- **Not included:** `ws_app_run_scheduler()` from the spec's `user_api.h` arrives with FreeRTOS, because until then it would have nothing to start.
- **Depends:** P3.S1.T3.
- **Learn:** a fault you can clear by restarting is not latched.

### S3.2 Control system

**P3.S2.T1 — profile engine & built-in/RAM profiles *(COMPLETE 2026-12-30)***
- **Deliverable:** segment/phase tracking, end-of-profile, built-in flash starter templates (e.g., SAC305 lead-free + Sn63/Pb37 leaded) + editable active RAM profile slot (persisted SD store joins in P6), `PhaseChanged`/`RunStarted`/`RunCompleted`/`RunAborted` events, `StartRun`/`AbortRun`/`SelectProfile`/`SaveProfile` commands (actor fields present).
- **Outputs:** `src/systems/oven_control/{profile_engine,oven_control}.*`, `src/include/reflow_events.h`, `config/firmware/app_cfg.h`, tests.
- **Before the systems become RTOS tasks:** everything runs in one context today. `ws_oven_control_status()`, `ws_oven_control_get_profile()`, `ws_safety_monitor_is_output_allowed()`, `ws_safety_monitor_limits()` and the `settings_locked` callbacks then need a lock or a bus message, and a `FaultRaised` must not get lost while `oven_control` stalls (for example a trip counter in `safety_monitor`, checked every step).
- **Tests:** segment transitions, end-of-profile, invalid profile rejection (`PROFILE_INVALID`), a default profile outside the limits is refused with a warning (`PROFILE_OUT_OF_RANGE`), RAM profile update round-trip. Full runs of both built-in profiles next to the real `safety_monitor`.
- **Depends:** P0.S3.T2.

**P3.S2.T2 — PID + heater window + override + Tier-2 settings *(COMPLETE 2027-01-01)***
- **Deliverable:** PID at 1 Hz on a simulated oven (convergence, anti-windup), driving the 2 s heater window; `OverrideSetpoint` (current segment only, never persisted); settings commands for the Tier-2 whitelist (PID gains and window length, TC offset, safety limits); physical `B1` (`PC13`) abort wired to `AbortRun`; `oven_control` started by the app.
- **Outputs:** `src/systems/oven_control/{pid,oven_control,profile_engine}.*`, `src/app/app_api.c`, settings commands in `safety_monitor` and `temp_sampling`, `ws_heater_output_set_window()`, `src/include/app_test_hooks.h` (host only), `tests/{pid,control_loop}_test.c`, `tests/sim/{oven_plant.h,app_on_oven.h,run_sim.c}`, browser simulator `tests/sim/ui_sim.c` and `tests/sim/ui/` (added 2026-12-31 at the lead's request). There is no `scheduler.*`: `heater_output` (`P3.S1.T1`) already does the time-proportional window.
- **Tests:** the real application runs both built-in profiles on a simulated oven; override ends with its segment, and repeated overrides cannot outlast the segment's time limit; a stalled loop loses the heater (`F5`); button, broken probe and fallen-out probe each end a run.
- **Settings:** `UpdateSettings` is three commands, one per owner, because a command has exactly one handler: `SetControlSettings` (`oven_control`), `SetSafetyLimits` (`safety_monitor`), `SetTempCalOffset` (`temp_sampling`). Each is answered with a `…Changed` event or `CommandRejected`. Settings live in RAM until storage exists (P6).
- **For `P3.S3.T1`:** `CommandRejected.error` is a code of the system named in the message's source, so the wire format must carry both. Nothing on the board can start a run before this task: `B1` only stops one.
- **For `P3.S4.T1`:** the PID gains are provisional, from a simulated oven. Tune them in a tuning run (`StartRun` with `tuning` set, admin only). Tune F15 as well: an oven that needs 80 % duty or more just to hold its temperature trips `NO_TEMP_RISE` after 60 s of a long hold.
- **For P6 (sign-in):** the admin check for tuning runs trusts the role in the command until sign-in exists. Changing settings while idle is not role-checked yet.
- **Depends:** P3.S2.T1, P3.S1.T1.
- **Learn:** PID tuning on a thermal plant — why the integral term hates windup.

### S3.3 Framed Host Link Protocol (`host_link` + Shared Protocol Lib)

**P3.S3.T1 — shared C17 wire protocol lib + `host_link` system *(software complete 2027-01-01; awaiting lead test and approval)***
- **Deliverable:** tiny pure-C17 shared wire protocol library (universal explicit-serialized structs, fixed-width fields, versioned Stages 3–4 wire-link header with `target`/`expects_response` per `embedded_system_spec.md` §5 + CRC16 framing, zero heap) consumable identically by **STM32 (C17)**, **ESP32 (ESP-IDF C/C++)**, and the **C++23 thin local backend**; plus the STM32 `host_link` system (`16 × 64 B` `DropOldest` queue, priority 1) over non-blocking UART RX/TX. Publishes telemetry frames (1–10 Hz: temp, CJC, target, phase, duty %, run state, fault bitmask, link health) and translates inbound host commands (`StartRun`, `AbortRun`, `OverrideSetpoint`, `SelectProfile`, `SaveProfile`, `ClearFault`, `ResetFault`, `UpdateSettings`, `GetStatus`) strictly into bus commands — **zero direct SSR access and zero safety authority**. Active-run link-loss policy (ratified 2026-12-09): STM32 continues the bounded active profile safely under `safety_monitor` (`F1–F5`) + `K1`, flags `LINK_LOST` on `LD3`, and keeps physical `B1` (`PC13`) abort authoritative. *(If promoted to `ws-base-libs` rather than kept project-internal, run the mandatory live GitHub org + `$WS_ROOT` scan, obtain lead sign-off, develop in a standalone out-of-tree workshop, and consume via `deps.json`.)*
- **Outputs:** project-internal `src/protocol/reflow_proto/` (or out-of-tree `ws-reflow-proto` pinned in `deps.json`), `src/systems/host_link/**`, `docs/protocol_host_link.md`, tests (codec fuzz/CRC/malformed/stall + `reflow_sim` round-trip).
- **Note from `P3.S2.T1`:** a `SaveProfile` payload is 120 B, so frames must carry more than the 64 B queue slot planned here.
- **As built:** one definition per message (`src/protocol/reflow_proto/reflow_messages.h`) for the bus and the wire, with one table of fields in `reflow_proto.c`; format in `docs/protocol_host_link.md`. `Settings` and `Profile` frames carry what telemetry does not. Every command is answered with `Ack` or a reason, and a repeated command runs only once. Commands that arrive late or in a flood are refused, except `AbortRun`. Host tools: `reflow_link` (terminal), `--sim-ui --board --control` (browser), `reflow_board_sim` (a board without a board). The UART receives and sends by interrupt since `ws-hal-stm32f7-embedded-c` `v0.7.0`.
- **For `P3.S4.T1`:** start and abort runs with these tools.
- **For `P4`:** compile `reflow_proto.c` into the server; C++23 works. Only one program may have the serial port, and the server must send `KeepAlive` by itself, not on behalf of an open page.
- **For `P5`:** `host_link` serves one line. A second one (ESP32) needs the single-controller rule of `P5.S1.T2`, and both together may pass no more than `WS_HOST_LINK_COMMANDS_PER_STEP` commands per turn, and the trusted role (see `P6`) must not reach Wi-Fi without sign-in.
- **Tests:** CRC mismatch & malformed frames rejected cleanly (`FRAME_MALFORMED`, `CRC_MISMATCH`); TX stall drops oldest telemetry without stalling PID/safety; every command routes through bus with actor fields intact.
- **Depends:** P3.S2.T2, P2.S3.T2.
- **Learn:** one zero-heap C17 wire protocol compiles into STM32, ESP32, and the C++23 server — zero duplicated framing code.

### S3.4 On-Target Dummy-Load Integration

**P3.S4.T1 — dummy-load integration on `NUCLEO-F767ZI`**
- **Deliverable:** lamp/resistive dummy load ramps along a test profile on `NUCLEO-F767ZI` driven via `host_link` over USB VCP; abort via both physical `B1` button and serial `AbortRun` within one 2 s window; safety interlock holds SSR OFF on any `F1–F5` fault.
- **Outputs:** on-target tests, `hardware/notes/bringup_control.md`.
- **Tests:** measured 2 s windows; physical `B1` + serial abort; open-TC interlock; Gate-4 row #2.
- **Depends:** P3.S3.T1, P2.S4.T3.

---

## Phase 4 — Interactive Web UI + Thin Local C++23 Server (USB First, Bench Dummy Load, No Screen)

**Gate:** lead monitors and controls full **bench dummy-load** reflow runs from any browser via the thin local C++23 server over USB; mid-run USB unplug leaves STM32 autonomous under `safety_monitor` (`F1–F5`) + physical `B1` abort & `LD3` `LINK_LOST` alert intact. *(Live oven runs are intentionally held until after Phase 5 wireless STM32 flashing + `S5.4` bench-to-oven transfer & Stage 5 H3 sign-off.)*

**Ratified Stack (aligned with `lift-lab` & `embedded_system_spec.md` §15.1 — 2026-12-09; updated 2026-12-19 for `web_ui_tech_spec.md` §10.6 `D22` & §12):**
- **Spec delta at Phase 4 entry:** `docs/web_ui_tech_spec.md` is staged; bind `cpp23_tech_spec.md`, `typescript_tech_spec.md`, and `system_architecture_spec.md` (using `ws-workspaces-cpp23-web`, zero Python, `localhost` default) and author `docs/api_projection.md`.
- **Multi-Display & Blueprint Contract (`web_ui_tech_spec.md` §4 rule 8, §10.6, §12.4, §14):** Before building `S4.2` screens, run `/ui-design-blueprint` to lock visual references under `docs/ui-blueprints/<screen-slug>/`. Active D22 display classes (`testing_spec.md` §3.1): **Class 2** (`1280–1599px` landscape) `Primary`; **Class 1** (`>=1600px`, cap `2560px`), **Class 3a** (`900–1279px` landscape), **Class 3b** (`640–899px` any or `900–1440px` portrait), **Class 4** (`360–639px` mobile portrait — bench/oven phone control with `>=44×44px` Start/Abort/Fault controls & `>=16px` inputs), and **Class 5** (`<=500px` short-height landscape) `Supported`. `shell/` owns viewport-class macro layout & cross-class structural transitions (`100dvh`, `env(safe-area-inset-*)`, `overscroll-behavior: contain`, `scrollbar-gutter: stable`, `scroll-padding`, short-height toolbar unsticking); `views/` & `ui-kit/` adapt via `@container` + design tokens; Tier-2 UI preferences clamp safely per display class; Gates 2–4 verify container extremes, min/max edges, and continuous cross-class transitions per screen.
- **Thin local C++23 backend (`server/`):** **C++23 + Boost.Asio (`serial_port` in P4; TCP/WS client in P5) + Boost.Beast (HTTP `/api` + WebSocket `/ws`) + `nlohmann_json` + Catch2 v3** + existing `ws-base-libs` C++23 family libs selected via the mandatory live `gh repo list ws-base-libs` scan at `P4.S1.T1` (reusing existing `ws-error`/`ws-eventbus`/`ws-config` vs `ws-*-cpp23` per `base_tech_spec.md` §8 & §14 — zero duplicate base libs) + our shared C17 protocol lib (`P3.S3.T1`). Zero safety authority; optional local disk CSV run archiving.
- **Web frontend (`ui/`):** matches `lift-lab` verbatim minus offline IndexedDB (`dexie`) & protobuf (`@bufbuild/protobuf`): **React 19 + TypeScript 5.9 + Vite 8 + Tailwind CSS v4 + `uplot` (Canvas 10 Hz live curves) + Zustand 5 + `@tanstack/react-router` + `ws-error-typescript` + `pnpm` (Node 24) + Biome + Vitest + Playwright**.

### S4.1 Thin Local C++23 Server & Frontend Scaffold

**P4.S1.T1 — spec delta, thin C++23 server (`Boost.Asio`/`Boost.Beast`) & `ui/` scaffold**
- **Deliverable:** `server/` thin C++23 local bridge (`Boost.Asio` serial transport + `MockTransport` for CI + `Boost.Beast` `/api` & `/ws` JSON projection over our shared C17 protocol lib); `ui/` React 19 + Vite 8 + Tailwind v4 + `uplot` + Zustand + Biome (`noRestrictedImports` 4-layer boundaries) + Vitest + Playwright scaffold (`ui/src/{shell,views,state,client,types,ui-kit}/` with `shell/` owning D22 orientation-aware macro transitions & `ui-kit/` `@container` primitives + viewport-safe Tier-2 pref clamping); `docs/api_projection.md`; canonical `scripts/server_{build,test}.sh` and `scripts/{build,test,lint,dev}_ui.sh` wrappers + CI gates (`testing_spec.md` §3.1, §9).
- **Outputs:** `server/**`, `ui/**`, `scripts/server_*.sh`, `scripts/*_ui.sh`, `docs/api_projection.md`, `docs/spec_selection.md` (delta), `.github/workflows/ci.yml`.
- **Tests:** C++23 Catch2 protocol/bridge tests (mock serial + `/ws` JSON round-trip); Vitest L1/L2 contract, 3-level error `severity`, container-extreme shell, and Tier-2 clamping tests + Biome/`tsc` lint clean in CI.
- **Depends:** P3.S3.T1.

### S4.2 Interactive Reflow Views

**P4.S2.T1 — Live Run Dashboard (`uplot`) & Safety Controls**
- **Deliverable:** `uplot` canvas live target-vs-measured temperature plot (coalesced 10 Hz, smooth over multi-hour soaks, `@container`-responsive with zero resize layout thrash), current phase banner, live SSR duty %, prominent Start / Abort controls (`>=44×44px` tap targets), session-scoped Setpoint Override (visibly marked, `>=16px` inputs), global Fault Banner (Clear / Reset / jump to Error Log, wrapping cleanly at `360px`/`<=500px` with internally scrollable copyable `correlation_id` per `web_ui_tech_spec.md` §11.3), and connection/link-health indicator. Active D22 classes: `1, 2, 3a, 3b, 4, 5`; visual reference: `docs/ui-blueprints/run-dashboard/` (`/ui-design-blueprint`).
- **Outputs:** `ui/src/views/RunDashboard.*`, `ui/src/ui-kit/FaultBanner.*`, Vitest L2 + Playwright L3 tests.
- **Tests:** simulated full-profile run + injected `F1–F5` faults verifying `uplot` rendering, 4 UX states, banner visibility, override marking, and abort responsiveness; L2 container-extreme checks; L3 Playwright D22 Viewport Min/Max & Transition Matrix (`testing_spec.md` §3.1) confirming zero overflow, reachable Abort & Fault Banner at `360px` & `<=500px`, visual-reference alignment, and preserved active override/fault state across resize & orientation flips.
- **Depends:** P4.S1.T1.

**P4.S2.T2 — Profile Editor, Settings & Run History / CSV Export**
- **Deliverable:** profile selector & segment editor (a profile outside the limits is not selectable, and the default-profile warning is shown; live `uplot` curve preview, segment add/edit/delete/reorder with single-pointer + keyboard alternatives per WCAG 2.5.7, validation, push to STM32 via `SaveProfile`, stacked segment cards + `85dvh` bottom sheet on Class 4), Tier-2 Settings panel (PID gains, TC offset, window length, safety thresholds, viewport-safe Tier-2 UI pref clamping), and run history replay + CSV export backed by the local C++23 server (on-device SD logging joins in Phase 6). Active D22 classes: `1, 2, 3a, 3b, 4, 5`; visual references: `docs/ui-blueprints/{profiles,settings,logs}/` (`/ui-design-blueprint`).
- **Outputs:** `ui/src/views/{Profiles,Settings,Logs}.*`, `server/` CSV archive seam, Vitest L2 + Playwright L3 tests.
- **Tests:** segment validation, push/read-back round-trip against mock bridge, CSV export integrity, 4 UX states & L2 container-extreme checks, plus L3 Playwright D22 Viewport Min/Max & Transition Matrix across `/profiles`, `/settings`, `/logs` confirming zero overflow and preserved unsaved profile/settings edits across resize & orientation flips.
- **Depends:** P4.S2.T1.

### S4.3 Live USB Bench Verification

**P4.S3.T1 — end-to-end USB Web UI verification on `NUCLEO-F767ZI` (bench dummy load)**
- **Deliverable:** full bench dummy-load profile controlled and plotted live in the Web UI through the thin C++23 server over USB; mid-run USB unplug drill proving STM32 continues safely under `safety_monitor` (`F1–F5`) with `LD3` `LINK_LOST` alert & physical `B1` abort authoritative; Gate-4 lead spot-checks of every Phase 4 screen's min & max bounds across approved D22 classes (`1, 2, 3a, 3b, 4, 5`) against `docs/ui-blueprints/` references plus live continuous resize & orientation-flip transitions, and Phase 4 library lifecycle review (`base_tech_spec.md` §8). *(Supervised live oven runs wait for Phase 5 wireless STM32 flashing + `S5.4` transfer & Stage 5 H3 sign-off.)*
- **Outputs:** `hardware/notes/bringup_webui_usb.md`, `docs/test_guide.md` Web UI section.
- **Tests:** live curve tracking, setpoint override, fault banner clear/reset, USB unplug safety drill, Gate-4 row #11 (multi-display min/max visual fidelity & dynamic transition sweep).
- **Depends:** P4.S2.T2, P3.S4.T1.

---

## Phase 5 — ESP32 Wireless Bridge, Wireless STM32 Flashing & Bench-to-Oven Stage 5 Transfer (`ESP-IDF` C/C++)

**Gate:** controller runs untethered on bench dummy load AND supports authenticated, safety-gated wireless STM32 firmware flashing via ESP32-S3 (`ESP-IDF` C/C++); Wi-Fi drop or ESP32 power loss never compromises STM32 thermal safety (`safety_monitor` + `K1`); hardware transfers **once** from bench breadboard into the oven enclosure, passes mandatory post-relocation low-voltage re-checks (`R1–R6`), completes deferred Stage 5 (`P1.S2.T2` H3 sign-off), and passes first supervised wireless oven verification.

### S5.1 Hardware & Secondary UART Binding

**P5.S1.T1 — ESP32-S3 module selection, dedicated 3.3 V power rail & wiring**
- **Deliverable:** exact ESP32-S3 module MPN (`ESP32-S3-DevKitC-1-N16R8` or selected equivalent) + datasheet added to `$WS_ROOT/ws-docs/` & component catalog; dedicated 3.3 V regulator tapped from the 5 V LM2596 buck rail sized for 350–500 mA Wi-Fi TX bursts (never tap Nucleo's on-board 3.3 V LDO); UART wiring to Nucleo (`USART6` `PG14`/`PG9` for IAP Option A, or `USART3` `PB10`/`PB11` + open-drain `NRST`/service-gated `BOOT0` if selecting `AN3155` ROM bootloader Option B — see `P5.S2.T3`); H1 unpowered & powered rail check.
- **Outputs:** `hardware/wiring/esp32_bridge_wiring.md`, `hardware/safety/verification_record_esp32.md`, `hardware/bom/` update.
- **Tests:** 3.3 V rail holds within spec during Wi-Fi TX bursts without drooping Nucleo 5 V or MAX31855 3.3 V rails.
- **Depends:** P2.S4.T3.

**P5.S1.T2 — STM32 `host_link` secondary-UART binding**
- **Deliverable:** `host_link` bound to the ESP32 UART with clean non-blocking RX ring and explicit active-link / single-controller arbitration between USB VCP and ESP32 UART; `LINK_LOST` heartbeat timeout event (`LD3` alert; active reflow stays safe under `safety_monitor` + `K1`).
- **Outputs:** `src/systems/host_link/**`, `boards/nucleo_f767zi/**`, tests.
- **Tests:** host fake-UART tests verify frame forwarding on the ESP32 UART, link-loss detection, and zero impact on control/safety loop timing.
- **Depends:** P3.S3.T1, P5.S1.T1.

### S5.2 Self-Contained ESP32 (`ESP-IDF` C/C++) Firmware, Wireless Flashing & Server Transport

**P5.S2.T1 — ESP32 (`ESP-IDF` C/C++) UART ↔ Wi-Fi bridge firmware (zero safety authority)**
- **Deliverable:** self-contained ESP32-S3 firmware built in C/C++ with containerized **ESP-IDF** (`ws-workspaces/esp32`, zero Python in project scripts; governed by `embedded_system_spec.md` §7 `app_main` & §13.1 radio/SoC bundled-SDK quarantine + per-target D9 heap exception) consuming the exact same **shared C17 protocol lib** (`P3.S3.T1`) to relay verbatim frames between STM32 UART and TCP/WebSocket over Wi-Fi, with explicit LAN authentication (shared token/PIN per `embedded_system_spec.md` §15.1 — never unauthenticated LAN heater control) and link heartbeat.
- **Outputs:** `esp32_bridge/**`, `docs/esp32_bridge.md`, tests.
- **Tests:** frame pass-through integrity using shared golden vectors, unauthenticated client rejection, reconnect recovery after AP drop.
- **Depends:** P5.S1.T1, P3.S3.T1.

**P5.S2.T2 — C++23 server wireless transport & Web UI connection UX**
- **Deliverable:** add `Boost.Asio` TCP/WebSocket client transport to the thin local C++23 `server/` (swapping seamlessly from USB serial to ESP32 Wi-Fi without changing the browser API) + Web UI host/token/RSSI connection bar and graceful auto-reconnect.
- **Outputs:** `server/src/transport/esp32_ws_transport.*`, `ui/src/components/ConnectionBar.*`, tests.
- **Tests:** mock wireless endpoint Catch2 + Vitest tests for auth failure, mid-run drop + reconnect state resync, and parity with USB transport.
- **Depends:** P4.S2.T2, P5.S2.T1.

**P5.S2.T3 — Safety-gated wireless STM32 flashing via ESP32-S3 (defense-in-depth: SW + physical RUN/FLASH switch)**
- **Deliverable:** wireless firmware update path so the STM32 can be re-flashed in-place inside the oven enclosure without removing the board for USB ST-Link. **Mandatory 4-way mutual-exclusion safety interlock (ratified 2026-12-10):**
  1. Oven controller strictly **`IDLE`** (no active reflow run),
  2. **`SSR = OFF`** (forced LOW and held off throughout flashing),
  3. **Authenticated** LAN flash command (shared token/PIN), **AND**
  4. **Physical `RUN / FLASH` intent switch** at the oven — **mutually exclusive**:
     - Switch = **`FLASH` (ON):** flashing allowed (with interlocks 1–3); **`StartRun` / heating is strictly REFUSED** (`FLASH_MODE_ACTIVE`).
     - Switch = **`RUN` (OFF):** reflow runs allowed; **wireless flashing is strictly REFUSED**.
     - **Dev vs Live staging:** implement all 4 checks in code from day one, with a config/build gate (`WS_CFG_FLASH_SWITCH_ENFORCE = 0` allowed only during bench dummy-load dev in `S5.1–S5.3` so the first 3 interlocks govern bench iteration; **must be enabled `= 1` and proven in `P5.S4.T1` `R6` BEFORE energizing H3 mains in `P5.S4.T2`**!).
  Must also resolve the STM32F7 `AN2606` constraint (`USART6` `PG14`/`PG9` is **not** an ST ROM bootloader UART) by ratifying one of two transports before coding:
  - **Option A (Recommended on `NUCLEO-F767ZI`):** small STM32 Flash IAP bootloader (first Flash sector, CRC32-verified image header + rollback/stay-in-boot fallback) speaking over `USART6` (`PG14`/`PG9`), reading the physical `RUN/FLASH` switch GPIO + `IDLE` + `SSR=OFF` + auth before jumping to bootloader — zero solder-bridge mods and zero ESP32 boot-glitch reset risk on `NRST`.
  - **Option B (`AN3155` ST ROM bootloader):** route ESP32 to `USART3` (`PB10`/`PB11`) or `USART1` (`PA9`/`PA10`) + open-drain `NRST` + `BOOT0` **physically disconnected by the enclosure `RUN/FLASH` switch** when in `RUN` position, while still requiring STM32 `IDLE` + `SSR=OFF` + LAN auth in software before the ESP32 asserts the bootloader sequence.
- **Outputs:** `bootloader/**` (if Option A) or `esp32_bridge/src/stm32_flasher.*`, `docs/wireless_flashing.md`, server/CLI flash trigger, host & on-target tests.
- **Tests:** corrupted/truncated image rejected cleanly without bricking; flash refused when **any** of the 4 interlocks is unmet (active run, SSR active, unauthenticated, or switch in `RUN` with enforcement ON); **`StartRun` refused when switch is in `FLASH` position**; full wireless re-flash + boot-verify round-trip passes on bench `NUCLEO-F767ZI` with ST-Link USB disconnected.
- **Depends:** P5.S1.T1, P5.S2.T1.

### S5.3 Live Wireless Bench Verification (Dummy Load + Wireless Re-Flash)

**P5.S3.T1 — untethered wireless bench verification & wireless flash sign-off**
- **Deliverable:** full bench **dummy-load** run controlled wirelessly from the Web UI through the C++23 server + ESP32 with USB completely unplugged; mid-run Wi-Fi AP drop & ESP32 power-pull safety drills (`safety_monitor` + `B1` abort verified); unauthenticated control rejection verified; end-to-end wireless STM32 firmware re-flash verified on bench before moving hardware into the oven.
- **Outputs:** `hardware/notes/bringup_wireless.md`, Gate-4 wireless rows.
- **Tests:** wireless ramp/soak/abort, Wi-Fi loss drill, ESP32 power-pull drill, auth rejection, wireless STM32 re-flash round-trip.
- **Depends:** P5.S1.T2, P5.S2.T2, P5.S2.T3, P4.S3.T1.

### S5.4 Bench-to-Oven Hardware Transfer, Low-Voltage Re-Verification & Stage 5 H3 Bring-Up

**Goal:** Move the proven electronics from the bench breadboard into the oven enclosure **once** (now that wireless STM32 flashing works), re-verify every critical low-voltage & fail-safe check after relocation so nothing miswired during the move goes unnoticed, and then complete deferred **Stage 5 (`P1.S2.T2`, H3 240 VAC mains)** safely.

**P5.S4.T1 — Bench-to-oven physical transfer & mandatory post-relocation re-check (`J1` UNPLUGGED, SSR AC pins `1`/`2` bare)**
- **Deliverable:** electronics (12 V PSU / 5 V Alt-C buck / `NUCLEO-F767ZI` / BC547B SSR driver / MAX31855K / ESP32-S3 + dedicated 3.3 V reg) mounted in cool control zone outside oven cavity (`< 45 °C`, `≥ 10 mm` H3/SELV separation); mandatory **`bench_bringup_workbook.md` §5.0 (`R1–R6`)** low-voltage re-verification executed and signed BEFORE any 240 VAC mains wire is attached:
  - `R1`: unpowered rail short checks (`+12V`, `+5V`, `+3.3V`, MAX31855 `Vin` isolation from `5 V`/`12 V`).
  - `R2`: `Q1` fail-safe pull-down `R2 ≈ 10 kΩ`, `R1 ≈ 2.2 kΩ`, `Q1.E ↔ GND < 1 Ω`.
  - `R3`: loaded low-voltage rails (`+5V`, Nucleo `+3.3V`, MAX31855 `Vin`, ESP32 `+3.3V`, all ICs cool).
  - `R4`: `F1–F5` SSR hold-off (RESET, idle, disconnected `PF12`) + active drive saturation + instant OFF.
  - `R5`: live MAX31855 `B1–B5` over Wi-Fi Web UI (room temp, warm pinch, open-TC trip holds `ssr=OFF` + `LD3` red ON, reconnect latch invariant).
  - `R6`: in-enclosure wireless STM32 re-flash round-trip & physical `B1` abort check.
- **Outputs:** `hardware/safety/bench_bringup_workbook.md` (§5.0 `R1–R6` completed), `hardware/notes/transfer_recheck.md`.
- **Tests:** `R1–R6` ALL PASS before touching H3 mains wiring.
- **Depends:** P5.S3.T1.

**P5.S4.T2 — Stage 5 H3 240 VAC oven modification, written H3 sign-off & first supervised wireless oven run (completes deferred `P1.S2.T2`)**
- **Deliverable:** execute `hardware/safety/bench_bringup_workbook.md` §5.1–§5.5 (`F1` ceramic fuse + IP2X holder, `K1` 250–300 °C thermal cut-out heat-gun proof, `D2410PG` heatsink torque, `PE < 0.1 Ω`, ≥ 10 mm separation, written lead sign-off in `hardware/safety/signoff_h3.md`), then run a first low-temperature supervised wireless oven verification test (e.g., 100 °C soak + abort drill) with mains disconnect within arm's reach.
- **Outputs:** `hardware/wiring/oven_wiring.md`, `hardware/safety/signoff_h3.md` (signed), `hardware/safety/bench_bringup_workbook.md` (§5.1–§5.5 signed), `hardware/notes/bringup_oven_wireless.md`.
- **Tests:** `K1` heat-gun proof, `H3-U1..U10` unpowered mains checks, written H3 lead sign-off, supervised low-temp oven ramp + `B1`/Web UI abort + `F1` open-TC hold-off.
- **Depends:** P5.S4.T1; `F1` & `K1` received.

---

## Phase 6 — Dedicated On-Oven Screen (`STM32F746G-DISCO`), Storage & Roles *(After Concept & Wireless Proven)*

**Gate:** standalone on-oven touchscreen on a replacement **`STM32F746G-DISCO`** (reusing preserved `boards/stm32f746g_disco/`) usable without a PC per `project_understanding.md` §12; SD runs/profiles survive F6–F8, F10, F12–F14; Guest/Operator/Admin roles enforced uniformly across both touchscreen and Web UI (`F9`, `F11`).

### S6.1 On-Device Storage (`storage`, `profile_store`, `run_logger`)

**P6.S1.T1 — SDMMC + FatFS + `storage` system**
- **Deliverable:** HAL `sdmmc.h`, FatFS pin in `deps.json`, `storage` system (mount, card presence, `F6` mid-run removal degradation, `F7` full); on-target microSD bring-up on `STM32F746G-DISCO`.
- **Outputs:** HAL `sdmmc/`, `src/systems/storage/**`, `deps.json`, `hardware/notes/bringup_storage.md`, tests.
- **Depends:** P0.S4.T1.

**P6.S1.T2 — `profile_store` + signed-off pre-run checks**
- **Takes over from `oven_control`:** `SaveProfile` moves to `profile_store` (a command can have only one handler), so `oven_control` needs another way to receive the active profile.
- **Deliverable:** persistent SD profile CRUD + starter templates + corrupt rejection (`F8`); signed-off pre-run gate (`project_understanding.md` §12: mount + write/read-back integrity + expected log size vs free space → `STORAGE_LOW` / `LOG_CHECK_FAILED` refusals, `F12–F14`).
- **Outputs:** `src/systems/profile_store/**`, `src/systems/oven_control/pre_run.*`, tests.
- **Depends:** P6.S1.T1, P3.S2.T1.

**P6.S1.T3 — `run_logger`**
- **Deliverable:** 1 Hz telemetry per-run SD files + index + run summary + interrupted-write recovery (`F10`) + delete command seam.
- **Outputs:** `src/systems/run_logger/**`, tests.
- **Depends:** P6.S1.T1.

### S6.2 Dedicated On-Oven Touchscreen (`gui` — LVGL on `STM32F746G-DISCO`)

**P6.S2.T1 — LVGL PC simulator + sim harness**
- **Deliverable:** LVGL host PC simulator running the shipping UI code + sim harness (log stream, frame capture, input injection, steerable time).
- **Outputs:** `src/systems/gui/**`, `sim/` harness, scripts entry, `deps.json` (LVGL pin).
- **Depends:** P0.S3.T2.

**P6.S2.T2 — LVGL screens & global fault banner (PC simulator verified)**
- **Deliverable:** all §12 screens (Home, Run with 10 Hz coalesced graph, Profiles (one outside the limits is not selectable, and the default-profile warning is shown), Profile Editor, Logs + replay, Error Log, Settings, Sign-in) + global fault banner; every mutation routed through bus commands; sim contract tests green.
- **Outputs:** `src/systems/gui/screens/**`, sim tests.
- **Depends:** P6.S2.T1, P6.S1.T2, P6.S1.T3.

**P6.S2.T3 — HAL display + touch (`STM32F746G-DISCO`) & on-device panel bring-up**
- **Deliverable:** HAL `ltdc.h`/`dma2d.h`/FT5336 touch `i2c` + fakes, framebuffers in 8 MB SDRAM; LVGL flush & touch input verified against the §12 contract checklist on the replacement `STM32F746G-DISCO` (reusing preserved `boards/stm32f746g_disco/`).
- **Outputs:** HAL `ltdc/`, `dma2d/`, `touch/`, `src/systems/gui/**` target paths, `hardware/notes/bringup_display.md`.
- **Depends:** P6.S2.T2.

### S6.3 Roles & Permissions (`access_control` — Unified Across Screen & Web UI)

**P6.S3.T1 — `access_control` system**
- **Deliverable:** accounts (on SD), PIN sign-in, sessions, role resolution (Guest/Operator/Admin), wrong-PIN rate limit (`F11`).
- **Outputs:** `src/systems/access_control/**`, tests (full §3.4 permission matrix + `F11`).
- **Depends:** P6.S1.T1.

**P6.S3.T2 — command-layer enforcement pass & Sign-in UX**
- **Deliverable:** actor/permission enforcement wired in **every** owning system command handler + `host_link` (`F9` unified across both on-oven touchscreen and Web UI/ESP32); `PERMISSION_DENIED` audit logging; PIN pad + account management screens in both LVGL and Web UI (`ui/src/views/Auth.*` following the active D22 Multi-Display Contract `1, 2, 3a, 3b, 4, 5`, `docs/ui-blueprints/auth/` visual reference, `>=44×44px` PIN keys, `>=16px` inputs, and Gate 2–4 min/max + dynamic transition checks; Gate-4 row #12).
- **Outputs:** `src/systems/**` command handlers, `src/systems/gui/screens/{signin,accounts}.*`, `ui/src/views/Auth.*`, tests.
- **Depends:** P6.S3.T1, P6.S2.T2, P5.S2.T2.

---

## Phase 7 — Integration, Thermal Verification & Release

**Gate:** the accumulating gate-4 checklist (`testing_spec.md` §7) signed by the lead (incl. Web UI, wireless, and dedicated screen rows); a real PCB reflowed in the oven.

**P7.S1.T1 — soak:** accelerated host full-system soak + overnight dummy-load soak (queue/backlog/memory flat; full `F1–F14` + link-loss sweep).
- **Outputs:** `docs/test_guide.md` soak section, soak records.

**P7.S2.T1 — gate-4 checklist + user & test guides:** complete `docs/test_guide.md` (how to run / what to expect / how to break it per test), user-facing usage guide (`docs/` per base §1), and run all non-oven Gate-4 rows with the lead.
- **Outputs:** `docs/test_guide.md`, `docs/testing_spec.md` checklist status, user-facing usage doc.

**P7.S3.T1 — oven runs & release:** full reflow profile with a real test board (lead present, H3 gates passed), `hardware/notes/as_built.md`, run logs, `phase-7` tag, worklog closed.
- **Outputs:** `hardware/notes/as_built.md`, run logs, `phase-7` tag.
- **Depends:** all of P0–P6 and `S5.4` (`P5.S4.T1` transfer re-check + `P5.S4.T2` / `P1.S2.T2` H3 sign-off).

---

## Phase 8 — Custom PCB (Oven-Made) & External Display *(formerly Phase 9)*

**Gate:** custom PCB (with on-board display connector for an external display, power chain, SSR driver, MAX31855, and ESP32 wireless header) reflowed in the oven, assembled, swapped in, and Gate-4 re-run cleanly.

- **P8.S1.T1** custom board architecture & schematic capture from the as-built prototype: power chain + TVS/polyfuse (`HZ-06`), SSR driver, MAX31855, ESP32 wireless module/header + dedicated 3.3 V reg, and **on-board external display connector** (ratifying MCU selection — STM32F746/F767 or port to an STM32 chip suited to driving the chosen external display cleanly).
- **P8.S2.T1** PCB layout + DRC + fab order (`hardware_tech_spec.md` gates apply).
- **P8.S3.T1** oven-reflowed PCB assembly + external display bring-up + swap + Gate-4 re-run + as-built update.
- **Learn:** the oven builds its own upgrade.
