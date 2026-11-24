# project_plan.md — Reflow Oven Controller (`reflow_oven`)

**Status:** awaiting lead acceptance · **Date:** 2026-11-07 · **Inputs:** `base_tech_spec.md` §9, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, `hardware_tech_spec.md`, `project_understanding.md`, `testing_spec.md`, `git_workflow.md`

**Conventions.** Task IDs are `P<phase>.S<stage>.T<task>` (git commit prefixes use them). Each task is a few hours' work with one deliverable. Briefs are **self-contained** (an executor reads only its stage context + task brief — never the specs). Steps are a **floor, not a script**; the implementer fills the rest to industry standards. **Outputs** are the task's exclusive files-touched surface — touching anything else is an escalation. Every task closes through the four gates (build → unit → integration → user test; `testing_spec.md`). Cross-cutting every task: role-aware contract seams (actor fields present now, enforcement only in P6) · hardware gates wherever energy is involved · host-first simulation (GUI seen in the LVGL PC simulator before any panel) · one commit per task via the git sub-agent.

**Pinned cross-task decisions** (compulsory names — never invented by an executor): message/command names `project_understanding.md` §3.2 · per-system error enums §10 · config tables `k_<periph>_cfg` (`embedded_c_tech_spec.md` §4) · budgets §4 (flash ≤ 800 KB, RAM ≤ 240 KB, sampling 100 ms/20 ms, control 1 s/100 ms, touch ≤ 100 ms) · canonical commands `scripts/{build,test,flash,monitor,lint,format}.sh` · lib names `ws-error-embedded-c`, `ws-bus-embedded-c`, `ws-hal-stm32f7-embedded-c`.

---

## Phase 0 — Foundations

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

**Gate:** breadboard prototype energised and verified per `hardware_tech_spec.md` §6; oven wiring H3-signed by the lead. **Rule:** nothing here is software; records live in `hardware/`.

### S1.1 Design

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

### S1.2 Build & verify

**P1.S2.T1 — breadboard assembly + staged energising**
- **Deliverable:** assembled breadboard (power + control side), unpowered checks passed, rails staged-energised with recorded voltages/currents.
- **Outputs:** `hardware/safety/verification_record_power.md`, wiring updates.
- **Steps:** 1) assemble; 2) continuity/insulation/polarity checks; 3) staged power (current-limited, rails before loads); 4) record measured values.
- **Tests:** verification record complete per `hardware_tech_spec.md` §6 steps 1–3.
- **Learn:** first power is always current-limited and observed.

**P1.S2.T2 — oven modification + H3 sign-off**
- **Deliverable:** oven wired: fuse, thermal cut-out, SSR in series with the heater, thermocouple in the chamber; H3 verification + written lead sign-off before first mains connection.
- **Outputs:** `hardware/wiring/oven_wiring.md`, `hardware/safety/hazard_analysis.md` (updated), `hardware/safety/signoff_h3.md`.
- **Tests:** unpowered checks on the mains side; staged first connection with the disconnect within reach; cut-out proven (heat gun test).
- **Depends:** P1.S2.T1; to-procure parts received.
- **Learn:** the disconnect within reach is part of the design.

---

## Phase 2 — Sensing & Safety

**Gate:** trustworthy temperature stream on the bench; every F1–F5 trip proven on host and spot-checked on target.

### S2.1 SPI + sensor path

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

### S2.2 Safety

**P2.S3.T1 — `safety_monitor` system**
- **Deliverable:** independent watchdog system: thresholds (config), runaway slope, staleness, trip + clear/reset semantics; F1–F5 host matrix green.
- **Outputs:** `src/systems/safety_monitor/**`, tests (fault-injection suite).
- **Tests:** `testing_spec.md` F1–F5 exact; independence from `oven_control` state.
- **Depends:** P2.S2.T2.
- **Learn:** a safety system that shares state with the thing it protects is not a safety system.

**P2.S3.T2 — fault seam**
- **Deliverable:** `FaultRaised`/`FaultCleared` events + clear/reset command seam wired (banner arrives in P5); on-target trip spot-check (open the thermocouple → output path held off).
- **Outputs:** `src/systems/safety_monitor/**`, `src/include/` shared types.
- **Depends:** P2.S3.T1.

---

## Phase 3 — Control

**Gate:** dummy load ramps along a test profile within tolerance; abort and interlocks verified.

### S3.1 Output

**P3.S1.T1 — HAL `timer.h` + windowed output**
- **Deliverable:** timer-driven on/off output with 2 s window, min-off-time protection, default-off; fake + tests.
- **Outputs:** HAL `timer/`, `src/drivers/heater_output/**`, tests.
- **Tests:** window boundaries, default-off at init/reset, min-off-time honored.
- **Depends:** P0.S4.T1.
- **Learn:** time-proportional control of a zero-crossing SSR — why fast PWM is wrong here.

### S3.2 Control system

**P3.S2.T1 — profile engine**
- **Deliverable:** segment/phase tracking, end-of-profile, `PhaseChanged`/`RunStarted`/`RunCompleted`/`RunAborted` events, `StartRun`/`AbortRun` commands (actor fields present).
- **Outputs:** `src/systems/oven_control/profile_engine.*`, tests.
- **Tests:** segment transitions, end-of-profile, invalid profile rejection (with `PROFILE_INVALID`).
- **Depends:** P0.S3.T2.

**P3.S2.T2 — PID + window scheduler + override**
- **Deliverable:** PID at 1 Hz on a simulated first-order plant (convergence), window scheduler, `OverrideSetpoint` (session-scoped, never persisted).
- **Outputs:** `src/systems/oven_control/pid.*`, `scheduler.*`, tests.
- **Tests:** simulated plant tracks ramp/soak within tolerance; override expires with session; F5 (stall → output off).
- **Depends:** P3.S2.T1, P3.S1.T1.
- **Learn:** PID tuning on a thermal plant — why the integral term hates windup.

### S3.3 Integration

**P3.S3.T1 — dummy-load integration**
- **Deliverable:** lamp/resistive load ramps along a test profile on target; abort within one window; safety interlock holds output off on any fault.
- **Outputs:** on-target tests, `hardware/notes/bringup_control.md`.
- **Tests:** measured windows (scope/logic analyzer); abort; fault interlock.
- **Depends:** P3.S2.T2, P2.S3.T2.

---

## Phase 4 — Storage, Profiles, Logs

**Gate:** runs persist and survive the abuse matrix (F6–F8, F10, F12–F14).

### S4.1 Storage

**P4.S1.T1 — SDMMC + FatFS + `storage` system**
- **Deliverable:** HAL `sdmmc.h`, FatFS glue, `storage` system (mount, presence, degradation); F6/F7 host behavior.
- **Outputs:** HAL `sdmmc/`, `src/systems/storage/**`, FatFS pin in `deps.json`, tests.
- **Tests:** mount/unmount, card-absent fail-loud, removal-mid-run degradation (F6), full (F7).
- **Depends:** P0.S4.T1.

**P4.S1.T2 — on-target SD bring-up**
- **Deliverable:** real card mounts on target; file write/read verified.
- **Outputs:** on-target tests, `hardware/notes/bringup_storage.md`.
- **Depends:** P4.S1.T1.

### S4.2 Profiles + pre-run checks

**P4.S2.T1 — `profile_store`**
- **Deliverable:** CRUD + segment validation + starter templates + corrupt rejection (F8); actor fields enforced at the command seam (enforcement values in P6).
- **Outputs:** `src/systems/profile_store/**`, tests.
- **Tests:** round-trip, validation, F8, template preservation.
- **Depends:** P4.S1.T1.

**P4.S2.T2 — pre-run checks**
- **Deliverable:** the signed-off pre-run gate (`project_understanding.md` §12): integrity write/read-back, expected-log-size computation from profile duration, `STORAGE_LOW`/`LOG_CHECK_FAILED` refusals; low-space warning re-fires per run (F12–F14).
- **Outputs:** `src/systems/storage/**`, `src/systems/oven_control/pre_run.*`, tests.
- **Tests:** F12–F14 exact; refusal never half-starts a run.
- **Depends:** P4.S2.T1, P3.S2.T1.

### S4.3 Run logs

**P4.S3.T1 — `run_logger`**
- **Deliverable:** 1 Hz telemetry per-run files + index + summary on completion + interrupted-write recovery (F10) + delete command seam.
- **Outputs:** `src/systems/run_logger/**`, tests.
- **Tests:** file integrity, index recovery, F10 incomplete-marking, summary correctness.
- **Depends:** P4.S1.T1.

---

## Phase 5 — GUI

**Gate:** every screen usable on the device per `project_understanding.md` §12, built and seen in the PC simulator first.

### S5.1 Simulator

**P5.S1.T1 — LVGL PC simulator + sim harness**
- **Deliverable:** host simulator project running the shipping UI code; harness channels (log stream, frame capture, input injection, steerable time).
- **Outputs:** `src/systems/gui/**` (sim-capable), `sim/` harness, scripts entry.
- **Tests:** headless run emits frames + accepts injected taps.
- **Depends:** P0.S3.T2.

### S5.2 Screens

**P5.S2.T1 — screens skeleton + navigation**
- **Deliverable:** all screens (Home, Run, Profiles, Editor, Logs, Error Log, Settings, Sign-in) navigable; role-gating seams stubbed; command plumbing (every mutation a bus command).
- **Outputs:** `src/systems/gui/screens/**`, tests (sim).
- **P5.S2.T2 — Run screen:** live target-vs-measured graph (10 Hz coalescing), phase banner, duty %, override control, abort.
- **P5.S2.T3 — Profiles + Editor:** list/select; segment add/edit/delete/reorder → `SaveProfile`/`DeleteProfile` commands.
- **P5.S2.T4 — Logs + Error Log + fault banner:** run list, graph replay, summary; global banner (clear/reset/jump) per §12.
- **P5.S2.T5 — Settings:** Tier-2 whitelist editors (PID, calibration, thresholds, low-space limit, display).
- **Tests (each):** sim-based contract tests per screen incl. banner behavior (F-seam visibility).
- **Depends:** P5.S1.T1; screens also need the P4 commands and P2/P3 events (seams exist from their phases).

### S5.3 On-device port

**P5.S3.T1 — HAL display + touch:** `ltdc.h`, `dma2d.h`, touch `i2c` path + fakes; framebuffers in SDRAM.
- **Outputs:** HAL `ltdc/`, `dma2d/`, `touch/`, tests.
- **P5.S3.T2 — port + on-device pass:** LVGL flush on target, touch input, the §12 contract checklist on the panel.
- **Outputs:** `src/systems/gui/**` (target paths), on-target tests, `hardware/notes/bringup_display.md`.
- **Learn:** DMA2D/LTDC — why the CPU never pushes individual pixels.
- **Depends:** P5.S2.* , P0.S4.T1.

---

## Phase 6 — Roles & Permissions (the wiring phase)

**Gate:** the full permission matrix enforced at the command layer; guest/operator/admin verified on device (F9).

**P6.S1.T1 — `access_control` system:** accounts (on SD), PIN sign-in, sessions, role resolution, wrong-PIN rate limit (F11).
- **Outputs:** `src/systems/access_control/**`, tests.
- **Tests:** matrix table (`project_understanding.md` §3.4) as unit cases; F11.
- **Depends:** P4.S1.T1.

**P6.S2.T1 — enforcement pass:** actor/permission checks in **every** command handler; GUI gating mirrors (hidden = and rejected); `PERMISSION_DENIED` audit logging.
- **Outputs:** all `src/systems/**` command handlers, tests.
- **Tests:** F9 across every command; no command reachable without an actor.
- **Depends:** P6.S1.T1.

**P6.S2.T2 — sign-in UX + account management:** PIN pad, role indicators, admin account management screen.
- **Outputs:** `src/systems/gui/screens/signin.*`, `accounts.*`, tests.
- **Depends:** P6.S2.T1.

---

## Phase 7 — Integration & Release

**Gate:** the accumulating gate-4 checklist (`testing_spec.md` §7) signed by the lead; a real board reflowed.

**P7.S1.T1 — soak:** accelerated host full-system soak + overnight dummy-load run (queue/backlog/memory flat; F-sweep rerun).
- **Outputs:** `docs/test_guide.md` soak section, soak records.
**P7.S2.T1 — gate-4 rows 1–7 + test guide:** complete `docs/test_guide.md` (how to run / what to expect / how to break it per test) and run rows 1–7 with the lead.
- **Outputs:** `docs/test_guide.md`, `docs/testing_spec.md` checklist status, user-facing usage doc (`docs/` user doc per base §1 — how to use the oven).
**P7.S3.T1 — oven runs:** full reflow profile with a test board (lead present, H3 gates passed) — gate-4 row 8; as-built record; `phase-7` tag; worklog closed.
- **Outputs:** `hardware/notes/as_built.md`, run logs, tag.
- **Depends:** all of P0–P6.

---

## Phase 8 — Remote Access (post-v1; planned here, detailed at its start)

**Gate:** the lead can view and control runs from localhost on the LAN.

**Planning delta at its start (a fresh round):** the spec set gains `web_ui_tech_spec.md` + `typescript_tech_spec.md` (+ `system_architecture_spec.md` if a host service joins); transport decision (ESP32 module vs the board's **on-board Ethernet + RJ45** vs USB bridge) with the §13.2-style override record; security/access level declared (`embedded_system_spec.md` §15.1 — localhost default, tunnel normal, authenticated only on record). Briefs are deliberately coarse until that round runs:

- **P8.S1.T1** transport/bridge (device-side `host_link` system; wire-ready payloads per `embedded_system_spec.md` §5 serialization-by-shape).- **P8.S2.T1** host side (bridge/service per the accepted host stack).
- **P8.S3.T1** remote UI (live view + control, role-aware).
- **P8.S4.T1** security pass + gate-4 remote rows.

---

## Phase 9 — PCB (oven-made)

**Gate:** PCB assembled and swapped in; the gate-4 checklist re-run on it.

- **P9.S1.T1** schematic from the as-built breadboard (including any transport hardware P8 revealed — the reason this phase follows P8).
- **P9.S2.T1** layout + DRC + fab order (`hardware_tech_spec.md` gates apply).
- **P9.S3.T1** assembly + swap + gate-4 re-run + as-built update.
- **Learn:** the oven builds its own upgrade.
