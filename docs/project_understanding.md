# project_understanding.md — Reflow Oven Controller

**Status:** accepted (2026-11-24) · **Amended:** 2026-12-09 (`NUCLEO-F767ZI` pivot + Web UI → ESP32 → Screen) & **2026-12-10** (defer Stage 5 H3 mains until post-Phase 5 ESP32 wireless STM32 flashing + `S5.4` Bench-to-Oven Transfer & Re-Verification Gate) · **Date:** 2026-11-07 · **Spec set:** `base_tech_spec.md`, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, `hardware_tech_spec.md` (see `spec_selection.md`; `web_ui_tech_spec.md` + `typescript_tech_spec.md` join at Phase 4 entry)

## 1. Project Idea & Scope

A reflow-soldering oven controller built from a desktop oven (NZ, 240 V mains). Firmware on an **STM32F7** board (**`NUCLEO-F767ZI`** active headless development target from 2026-12-09 after the initial `STM32F746G-DISCO` unit developed a 3.3 V rail short at `U9`; **`boards/stm32f746g_disco/` preserved intact** for the dedicated-screen phase) reads a K-type thermocouple through a **MAX31855** amplifier, drives a **Crydom D2410PG SSR** (via **BC547B**) switching the oven's heating elements, and executes closed-loop reflow profiles (PID + time-proportional output). Power chain: mains → **PMT-12V35W2BA** (12 V 35 W) → **LM2596TV-ADJG** buck (5 V) → board rails. This is the lead's first embedded project and a learning experience; deliberate extra complexity is acceptable when the lead asks for it.

**Staged UI, wireless & oven-transfer delivery (2026-12-09 / 2026-12-10 amendments):**
1. **Interactive Web UI over USB on bench dummy load first (Phase 4):** prove the reflow controller & UI early with zero screen hardware — live target-vs-measured curve plotting, profile editing, Start/Abort, setpoint override, fault banner, and browser CSV export over framed serial (`host_link`).
2. **ESP32-S3 wireless bridge + wireless STM32 flashing second (Phase 5 `S5.1–S5.3`, on bench):** replace the tethered USB cable with an authenticated Wi-Fi UART bridge carrying identical `host_link` frames PLUS safety-gated wireless STM32 firmware flashing (`P5.S2.T3`), so the board never has to be pulled back out of the oven for USB flashing.
3. **Single Bench-to-Oven Transfer, Re-Verification (`R1–R6`) & Stage 5 H3 Mains third (Phase 5 `S5.4`):** move the proven electronics from bench breadboard into the oven enclosure **once**, re-verify low-voltage rails, `Q1` fail-safe pull-down, SSR hold-off (`F1–F5`), live MAX31855 (`B1–B5`), and wireless flashing (`R1–R6`) BEFORE connecting 240 VAC, then complete deferred Stage 5 (`P1.S2.T2` H3 sign-off) and first supervised wireless oven run.
4. **Dedicated on-oven screen + SD storage + roles fourth (Phase 6):** once the oven, Web UI, and wireless path are proven, add the standalone local LVGL touchscreen (replacement `STM32F746G-DISCO`), on-device SD profile/run storage, and unified Guest/Operator/Admin enforcement.

**v1 features (on-device touch GUI, LVGL):**

- **Run:** select a profile, run it, see live phase + temperature-vs-time graph (target vs measured), live output duty, abort.
- **Profiles:** segment-based profiles (ramp rate °C/s + target °C + hold time segments, with named phase labels: preheat / soak / reflow / cool); create / edit / delete / reorder segments; starter templates included.
- **Logs:** every run recorded (1 Hz telemetry + summary) and browsable after the fact; per-run graph replay; deletion per role.
- **Settings:** PID gains, thermocouple calibration offset, safety thresholds, display options, account management.
- **Roles & permissions (cross-cutting, wired late):** sign-in accounts (PIN). **Guest** = view only. **Operator** = Guest + run/abort a profile + temporary setpoint override (never persisted to the profile). **Admin** = full control incl. profile segment CRUD, log deletion, settings, account management. Role awareness is built into every phase's contracts and data shapes but **not wired into enforcement until the final stages** (lead's explicit instruction).

**Out of scope:** regulatory certification, multi-oven fleet management, cloud dependencies (all control/UI stays local USB or authenticated LAN).

**Build path:** the hardware starts as a **breadboard/wired prototype** and moves to a **PCB once the controller is operational** — the PCB is produced by the reflow oven itself (the oven builds its own upgrade).

## 2. Accepted Stack (ratified — base §2)

Decided during doc-1 assembly and ratified at doc-2 round 1. Recorded objections/alternatives are kept per base §2.

| Piece | Choice | Source / pin |
|---|---|---|
| Language | Embedded C, C17 (C23 features only when pinned toolchain fully supports them) | `embedded_c_tech_spec.md` |
| RTOS | FreeRTOS (family default) | `FreeRTOS-Kernel` GitHub repo, pinned tag in `deps.json` — **not** STM32Cube middleware |
| HAL | `ws-hal-stm32f7-embedded-c` base lib — our own per-peripheral wrapper over CMSIS registers (**no vendor HAL, no CubeMX**; matches embedded_system_spec §13.1 exactly) | ST `cmsis_device_f7` + ARM `CMSIS_6` (registers/startup only), pinned |
| Graphics | LVGL (family default) | pinned tag |
| File system | FatFS (family default) | pinned |
| Build | CMake + Ninja + `arm-none-eabi-gcc`, flash/debug via on-board ST-Link | toolchain answers §8 |
| Board | **`NUCLEO-F767ZI`** (active headless dev board from 2026-12-09, `boards/nucleo_f767zi/`) + **`STM32F746G-DISCO`** (preserved `boards/stm32f746g_disco/` for Phase 6 dedicated screen; Phase 8 custom PCB adds an on-board external display connector) | component catalog §5 |
| Local Server + Web UI | Thin local **C++23** backend (`Boost.Asio` + `Boost.Beast` + `nlohmann_json` + `ws-error/bus/config-cpp23` + Catch2 v3) + **React 19 + TypeScript 5.9 + Vite 8 + Tailwind v4 + `uplot` + Zustand + `@tanstack/react-router` + `ws-error-typescript` + `pnpm`/Node 24 + Biome + Vitest + Playwright** (aligned with `lift-lab` / `ws-workspaces-cpp23-web`; spec delta at P4 entry) | `project_plan.md` P4 |
| Wireless Bridge + Protocol + Flashing | Self-contained **ESP32-S3 (`ESP-IDF` C/C++)** + shared zero-heap **C17 wire protocol lib** compiled identically on STM32, ESP32, and the C++23 server + safety-gated wireless STM32 flashing (`P5.S2.T3`) | `project_plan.md` P3/P5 |

**Recorded objections (kept verbatim from `spec_selection.md`):** Option B (C++23/TouchGFX) rejected — TouchGFX code-gen fights base §6's app-layer split, `cpp23_tech_spec.md` is host-first. Option C (mixed C/C++23) rejected — two language specs on one firmware image, no boundary rules. ThreadX rejected — less community material. Zephyr rejected — west/devicetree/Kconfig app model conflicts with the CMake + `deps.json` manifest discipline. Lead's refinements: FreeRTOS pulled from GitHub; home-grown CMSIS-based wrapper ("create our own library wrapper based on CMSIS").

## 3. Systems & Contracts

Bus-mediated pub/sub (base §4–§5): systems know data, never each other's behavior; commands are single-handled; correlation ids on request/response. Names below are **compulsory** for the plan's tasks.

### 3.1 System list

| System | Responsibility | Owns (its data) |
|---|---|---|
| `temp_sampling` | MAX31855 SPI reads at 10 Hz, filtering, validity/fault classification (open/short/noise) | temperature sample stream + sample health |
| `oven_control` | profile execution engine: segment/phase tracking, PID at 1 Hz, time-proportional SSR window (2 s), temporary setpoint overrides | run state, current segment/phase, output duty |
| `safety_monitor` | independent watchdog: sensor-fault, runaway slope, max-temp, output-timeout; commands heater off; raises/clears faults | fault state |
| `profile_store` | profile CRUD + persistence to SD (FatFS), template set | profile records |
| `run_logger` | 1 Hz run telemetry to per-run file + index; run summary on completion | run history |
| `access_control` | accounts, PIN sign-in, role resolution, permission checks (wired in late; contracts carry actor from day one) | accounts, sessions, roles |
| `gui` | LVGL screens, graph rendering (coalesced to 10 Hz), touch input → commands | display/UI state |
| `storage` | FatFS volume lifecycle: mount, card presence, errors, graceful degradation (Phase 6) | volume state |
| `host_link` | framed serial telemetry & command codec (USB VCP in P3–P4, ESP32 UART in P5); zero safety authority; non-blocking RX/TX | link health, frame codec state |

### 3.2 Event / command catalog (draft — names normative)

**Events (past tense, broadcast):** `TemperatureSampled` (°C ×100, validity, timestamp) · `PhaseChanged` (segment index, phase label) · `RunStarted` (profile id, actor) · `RunCompleted` (profile id, peak temperature, duration) · `RunAborted` (actor, reason, fault code) · `SetpointOverridden` (target, actor; ends with the segment) · `FaultRaised` / `FaultCleared` (code, severity) · `ProfileSelected` / `ProfileSaved` / `ProfileDeleted` / `ProfileListChanged` · `LogFinalized` (run file ref) · `UserSignedIn` / `UserSignedOut` (role) · `CardMounted` / `CardRemoved` · `LinkStatusChanged` (state, length of the silence) · `HealthChanged` (system, status) · `CommandRejected` (command, error code of the system in the header's source, actor; answers a refused command with its correlation id) · `HeaterWindowUpdated` (on/off, duty) · `ControlSettingsChanged` / `SafetyLimitsChanged` / `TempCalChanged` (new values, actor).

**Commands (imperative, single handler, correlation id where answered):** `StartRun` (profile id, tuning flag, actor) → `RunStarted`/error · `AbortRun` (actor) · `SelectProfile` (id, actor) · `OverrideSetpoint` (°C ×100 or clear, actor) · `SaveProfile` (record, actor) · `DeleteProfile` (id, actor) · `ClearFault` / `ResetFault` (code, actor) · `GetStatus` (actor) · `SignIn` / `SignOut` (account, PIN) · `CreateAccount` / `DeleteAccount` (actor, target) · `UpdateSettings` = `SetControlSettings` / `SetSafetyLimits` / `SetTempCalOffset` (one per owning system) · `DeleteRunLog` (id, actor). Request/response is a pattern over the bus with correlation ids (base §5) — no second channel.

### 3.3 Per-system execution decisions (embedded_system_spec §5, §12)

| System | Dispatch | Queue × payload | Overflow | Task priority | Period | Deadline |
|---|---|---|---|---|---|---|
| `temp_sampling` | own task | 8 × 16 B | DropOldest | 4 | 100 ms | 20 ms |
| `oven_control` | own task | commands 8 × 128 B *(was 32 B until 2026-12-27: `SaveProfile` carries one whole profile)*; events 8 × 32 B | commands: Reject (the sender gets a busy error); events: DropOldest. Two queues, because a refused event fails its publisher and would starve the watchdog | 3 | 1000 ms (PID/window); queues are drained every 100 ms | 100 ms |
| `safety_monitor` | own task | 8 × 32 B | DropOldest | 5 (highest app) | 100 ms *(was 500 ms until 2026-12-26; needed for the ≤ 200 ms sensor-fault trip in `fail_safe_record.md`)* | 50 ms |
| `host_link` | own task | 16 × 64 B | DropOldest | 1 | 100 ms (10 Hz telemetry) + RX poll | 100 ms |
| `run_logger` | own task | 16 × 32 B | DropOldest | 1 | event + 1 Hz flush | 500 ms |
| `profile_store` | worker task | 8 × 256 B | DropNewest + busy error | 1 | event-driven | 2 s (SD write) |
| `access_control` | worker task | 8 × 64 B | DropNewest + busy error | 2 | event-driven | 200 ms |
| `gui` | own task | 16 × 32 B | DropOldest | 2 | 33 ms render tick | 100 ms (touch→visual) |
| `storage` | worker task | 8 × 32 B | DropOldest | 1 | event-driven | 1 s |

In-image bus payloads stay plain structs (`embedded_c_tech_spec.md` §9); `host_link` serializes explicitly into versioned, CRC16-protected fixed wire frames (`embedded_system_spec.md` §5 serialization-by-shape) shared across USB (P4) and ESP32 UART (P5).

### 3.4 Roles & permissions (cross-cutting)

| Capability | Guest | Operator | Admin |
|---|---|---|---|
| View status/graph/screens | ✓ | ✓ | ✓ |
| Run / abort a profile | — | ✓ | ✓ |
| Temporary setpoint override (never saved to profile) | — | ✓ | ✓ |
| Profile segment CRUD / reorder | — | — | ✓ |
| Delete run logs | — | — | ✓ |
| Settings (PID, calibration, safety thresholds, display) | — | — | ✓ |
| Account management | — | — | ✓ |

Enforcement lives in the owning systems (commands carry an actor; the handler checks the permission) — GUI hiding is cosmetic only. **Wiring rule (lead's instruction):** every phase designs its contracts and data with roles in mind (actor fields present, permission seams named), but enforcement wiring + sign-in UX is one of the last stages.

## 4. Performance Assessment (embedded_system_spec §1.1)

- **Dimensions:** touch-to-visual response ≤ 100 ms; temp sampling sustained 10 Hz for hours (a full reflow run, hours of soak runs); graph updates coalesced to 10 Hz redraw; control loop 1 Hz with a 2 s output window; boot-to-ready ≤ 5 s; log write latency invisible to the run.
- **Levers:** design first — telemetry coalescing to render cadence, deferred SD writes (run_logger buffers, flushes 1 Hz), double-buffered framebuffers; internal accelerators — FPU (PID), LTDC + DMA2D (framebuffer/blend; LVGL flush over DMA where the driver allows), SPI + DMA for MAX31855 reads; external offload — the **MAX31855 itself** (ADC, cold-junction compensation, linearisation, digital interface — catalog row §5).
- **Budgets:** flash ≤ 800 KB, RAM ≤ 240 KB held conservatively across **both** `NUCLEO-F767ZI` (2 MB flash / 512 KB SRAM) and `STM32F746G-DISCO` (1 MB flash / 320 KB SRAM; framebuffers in external 8 MB SDRAM in Phase 6); 1–10 Hz non-blocking `host_link` UART telemetry; stack per task budgeted at plan time; gate-1 facts (embedded_c §14 D6).

## 5. Hardware Component Catalog (embedded_system_spec §4)

Component documents (datasheets, reference manuals, errata) are tracked **by reference** into the shared docs store (`$WS_ROOT/ws-docs/`, base §3) — the project repo holds only project-specific hardware docs (hazard analyses, as-built records, design notes). The **pin/port map** (`hardware/wiring/pin_map.md`) is the connection-level companion required by `embedded_system_spec.md` §4: component signal ↔ MCU pin ↔ peripheral/AF ↔ owning system ↔ HAL config table, verified before schematic freeze.

| Part | Role | Interface | Criticality | Why chosen | Driver status | Documents |
|---|---|---|---|---|---|---|
| NUCLEO-F767ZI | Active headless MCU dev board (`STM32F767ZIT6`, ST-Link/V2-1, `B1` abort, `LD1–LD3`) | SPI1 (MAX31855), GPIO (SSR), USART3 (VCP), USART6 (ESP32), 5 V `E5V` | Essential (active dev, P1–P5) | on hand; same STM32F7 HAL family after DISCO #1 `U9` 3.3 V short | `ws-hal-stm32f7-embedded-c` (`v0.3.0`) | `UM1974`, `DS11532`, `RM0410`, `ES0334` (collected in `P2.S4.T1`) |
| STM32F746G-DISCO | MCU + display + touch + ST-Link carrier *(preserved for Phase 6 dedicated screen)* | LTDC RGB 480×272; FT5336/FT6x06 I2C touch; SDMMC; SPI2; 5 V in | Phase 6 (screen) | lead's original display carrier; unit #1 shorted at `U9` during P1.S2.T1 | `ws-hal-stm32f7-embedded-c` | `STM32F746NG_datasheet.pdf`, `STM32F746_reference_manual.pdf`, `STM32F746_errata.pdf`, `UM1907_board_user_manual.pdf` |
| ESP32 Wi-Fi module (Phase 5) | Wireless UART ↔ Wi-Fi WebSocket bridge to Web UI/server (zero safety authority) | Secondary STM32 UART (`USART6` 3.3 V), dedicated 3.3 V reg from 5 V buck (350–500 mA TX bursts) | Phase 5 (wireless) | decouples oven from USB tether before adding on-oven screen | standalone bridge firmware | exact MPN + datasheet collected in `P5.S1.T1` |
| PMT-12V35W2BA | mains → 12 V 35 W AC/DC supply | mains in, 12 V out | Essential | on hand | n/a (power) | `PMT-12V35W2BA_datasheet.pdf` |
| LM2596TV-ADJG | buck 12 V → 5 V board rail | analog power | Essential | on hand | n/a (power) | `LM2596_datasheet.pdf` |
| D2410PG | SSR, switches oven heater (240 VAC ≤ 10 A) | DC control input, driven low-side | Essential | on hand | driven via `ws-hal-stm32f7-embedded-c` timer/GPIO | `D2410PG_datasheet.pdf` |
| BC547B | NPN driver for SSR control input | GPIO → base (resistor) | Essential | on hand | n/a | `BC547B_datasheet.pdf` |
| MAX31855 eval board | K-type amp + CJC + digital output | SPI (3.3 V) | Essential | on hand; eval board avoids custom cold-junction design | `ws-hal-stm32f7-embedded-c` SPI (+ system driver in `temp_sampling`) | `MAX31855_datasheet.pdf` |
| K-type thermocouple | temperature probe in oven chamber | analog to MAX31855 | Essential | on hand | n/a | `K_type_thermocouple_notes.pdf` (or none) |
| RK043FN48H LCD panel (on-board) | 4.3" 480×272 display | LTDC RGB888 (fixed pins — `hardware/wiring/pin_map.md` §A) | Essential | part of the chosen MCU board | `ws-hal-stm32f7-embedded-c` LTDC | `rk043fn48h_lcd_datasheet.pdf` |
| IS42S32400F SDRAM (on-board) | framebuffers (8 MB usable) | FMC (fixed pins) | Essential | part of the chosen MCU board | `ws-hal-stm32f7-embedded-c` FMC | `is42s32400f_sdram_datasheet.pdf` |
| W25Q128JV QSPI flash (on-board) | 16 MB NOR — reserve, unused in v1 | QUADSPI (fixed pins) | Optional | part of the chosen MCU board (board revs may carry Micron N25Q128A) | none in v1 | `w25q128jv_qspi_datasheet.pdf` |
| Schottky diodes, resistors, capacitors | passives: buck support, SSR drive, decoupling, input protection | — | Essential/Optional per use | on hand | n/a | per part as used |
| microSD card (≥ 1 GB) | profiles + run logs | SDMMC, FatFS | Essential (fail loud if absent at boot) | slot on board | FatFS + `ws-hal-stm32f7-embedded-c` SDMMC | — |
| Desktop oven | the plant (appliance modification) | 240 VAC | Essential | on hand | n/a | oven manual |
| **Thermal cut-out (TO PROCURE)** | hardware backstop for runaway (hardware_tech_spec H3 fail-safe rule 6) | mechanical, series with heater | Essential | **not on hand — required by the hazard model** | n/a | datasheet when chosen |
| **Mains fuse + holder (TO PROCURE)** | H3 single-fault rule | series with mains feed | Essential | **not on hand — required** | n/a | datasheet when chosen |

**Hazard classes (hardware_tech_spec §2):** mains input + SSR + oven wiring = **H3**; 12 V / buck power block = **H2**; MCU/logic/sensor rails = **H1**. Full hazard analysis, fail-safe record, and verification records live in `hardware/safety/` (hardware tasks, plan phases).

## 6. Mechanism Adoption Table (embedded_system_spec §0.1)

| Mechanism | Decision | Reason / lean alternative |
|---|---|---|
| Bus-mediated communication | **Adopt** | 8 systems exchange data (trigger met) |
| Per-system inbound queues + deferred dispatch | **Adopt** | ISR feeds sampling; concurrent contexts (trigger met) |
| RTOS | **Adopt** (FreeRTOS, §2) | concurrent deadlines: control + GUI + logging; lead accepted |
| Policy framework (§10) | **Lean** | PID gains / safety thresholds are plain config fields (Tier-2 whitelist §10) + `switch` on run state; adopt policies later if product variants appear |
| Pipeline graph inside a system | **Lean** | fixed call sequence inside `temp_sampling` (filter chain), no fan-out/reorder |
| Runtime config tier / user overrides (Tier 2) | **Adopt** | GUI Settings screen exists |
| Bootloader / OTA | **Adopt (Phase 5 `P5.S2.T3`)** | ST-Link via workspace primary in P0–P4; Phase 5 adds defense-in-depth wireless STM32 flashing via ESP32-S3 requiring **all four interlocks** (`IDLE` + `SSR=OFF` + LAN auth + **physical Flash-Enable switch/button**) over Flash IAP `USART6` (Option A) or `AN3155` `USART3`/`USART1` (Option B, per `AN2606`) |
| Host-link / transport system | **Adopt (Phase 3–5)** | framed serial telemetry/commands for USB Web UI (P4) and ESP32 wireless bridge (P5); zero safety authority |
| Graphics (§13) | **Adopt** (LVGL) | display UI exists |
| File system (§13) | **Adopt** (FatFS) | named persistent files: profiles + run logs |
| Logging with bounded history | **Adopt** | run history must survive the event (SD per-run files) |

## 7. Middleware Decisions (embedded_system_spec §13) — all family defaults, no overrides

RTOS = FreeRTOS · Graphics = LVGL · File system = FatFS · Silicon support = CMSIS device headers only · HAL = `ws-hal-stm32f7-embedded-c` from `ws-base-libs` · Flash/debug tooling = whatever the `stm32/` workspace pins. §13.1 "No vendor HAL" needs no override here — the lead's own CMSIS wrapper requirement matches it.

## 8. Workspace & Toolchain Answers

**Workspace (embedded_system_spec §15):** provider workspace `ws-workspaces/stm32` (cloned into `$WS_ROOT/ws-workspaces/stm32/`); runs in the pinned Docker image; sees `$WS_ROOT`. Hardware attachment: **on-board ST-Link/V2-1 via USB** (flash/verify, GDB, virtual COM console). Canonical command set — invoked verbatim by humans, agents, CI, briefs:

```text
scripts/build.sh <host-debug|host-release|target-debug|target-release|all>
scripts/test.sh        scripts/flash.sh       scripts/monitor.sh
scripts/lint.sh        scripts/format.sh
```

**Toolchain answers (embedded_c_tech_spec §14).** Unanswered items default to the spec's recommendation and are flagged `assumed default`:

| # | Answer | Choice |
|---|---|---|
| D1 | C dialect | C17 everywhere (`assumed default`) |
| D2 | Compiler pin | `arm-none-eabi-gcc`, minimum **13.2** (`assumed default`) |
| D3 | Presets | `CMakePresets.json`: `host-debug`, `host-release`, `target-debug`, `target-release` (`assumed default`) |
| D4 | Build dirs | `build/<preset>` (`assumed default`) |
| D5 | Task scripts | the six wrappers above, run through the `stm32/` workspace container |
| D6 | Size/stack budgets | flash ≤ 800 KB, RAM ≤ 240 KB, stack per task at plan; gate-1 enforced |
| D7 | Host test build | fake-HAL host build as default tier; on-target second tier |
| D8 | Static analysis | clang-tidy, pinned, via `scripts/lint.sh` (`assumed default`) |
| D9 | libc policy | freestanding + minimal libc (newlib-nano; tiny printf for logging); `malloc` off |
| D10 | Warnings | `-Wall -Wextra -Werror`, host and target (`assumed default`) |
| D11 | `user_types.h` | generated header (`assumed default`) |
| D12 | Code discipline | house rules only (`assumed default`) |
| D13 | README | full canonical command set (`assumed default`) |

**Family layout bootstrap (lead decision: "Full family layout"):** create `$WS_ROOT` (`~/ws/`: `ws-libs/`, `ws-sandboxes/`, `ws-workspaces/`, `ws-tools/`, `ws-docs/`), the `ws-base-libs` GitHub organisation (**the workshop** — where `ws-` libs are created and modified), and the `ws-workspaces` GitHub organisation (one repo per workspace, e.g. `ws-workspaces/stm32`). Once created or modified, libs are **synced into `$WS_ROOT`** for consumption; `deps.json` is the link — nothing is ever copied into a project's tree, and the same flow covers third-party libs. Pinned refs + major tags (breaking changes) keep older projects building unchanged. Component docs land in `$WS_ROOT/ws-docs/`, tracked by reference (base §3).

## 9. Simulation Scope & Debug/Observability (embedded_system_spec §16.1, §15.1)

- **Simulation scope:** all eight systems simulated on host against the fake HAL before porting. **Graphics always** (LVGL PC simulator — shipping UI code runs on the host, seen and revised there first). Firmware-image level (register bring-up, SDMMC/SPI quirks): Renode-class emulator where its coverage fits; accepted exceptions: trivial `ws-hal-stm32f7-embedded-c` register bring-up and the ST-Link path (verified on-target only). Sim harness channels (log stream, state dumps, frame capture, input injection, deterministic time) wrap the simulators.
- **Debug/observability:** device pack = STM32F7 register map, probe = on-board ST-Link, awareness adapters = FreeRTOS + LVGL; **access level = localhost** (default; any wider binding is a recorded, authenticated decision).

## 10. Error Catalog (seed — extended as systems are designed)

Lifecycle (every system): `INIT_FAILED`, `CONFIG_INVALID`, `BUS_OVERFLOW`, `TIMEOUT`. Severity classes: Recoverable / Degraded / Fatal (embedded_system_spec §11). Domain codes:

| System | Codes (initial) |
|---|---|
| `temp_sampling` | `SENSOR_OPEN`, `SENSOR_SHORT`, `SENSOR_NOISE`, `SPI_COMM`, `CAL_OUT_OF_RANGE`, `SETTINGS_LOCKED`, `BAD_COMMAND` |
| `oven_control` | `PROFILE_INVALID`, `PROFILE_OUT_OF_RANGE`, `RUN_STATE_CONFLICT`, `SENSOR_NOT_READY`, `HEAT_NOT_ALLOWED`, `BAD_COMMAND`, `VALUE_OUT_OF_RANGE`, `NOT_PERMITTED`; as the reason of `RunAborted`: `OUTPUT_FAULT`, `OUTPUT_INHIBITED` |
| `safety_monitor` | `RUNAWAY_DETECTED`, `OVERTEMP`, `SENSOR_STALE`, `OUTPUT_TIMEOUT`, `NO_TEMP_RISE`, `UNCOMMANDED_HEAT`, `LIMIT_OUT_OF_RANGE`, `SETTINGS_LOCKED`, `BAD_COMMAND` |
| `profile_store` | `PROFILE_CORRUPT`, `STORAGE_FULL`, `WRITE_FAILED` |
| `run_logger` | `LOG_WRITE_FAILED`, `LOG_CHECK_FAILED`, `INDEX_CORRUPT` |
| `access_control` | `AUTH_FAILED`, `PERMISSION_DENIED`, `ACCOUNT_EXISTS`, `ACCOUNT_MISSING` |
| `host_link` | `FRAME_MALFORMED`, `CRC_MISMATCH` (only counted), `TX_TIMEOUT`, `LINK_LOST`, `UNKNOWN_COMMAND`, `BUSY`, `BAD_ACTOR`, `STALE_COMMAND` |
| `storage` / `gui` | `CARD_MISSING`, `CARD_REMOVED`, `FS_MOUNT_FAILED`, `STORAGE_LOW` / `RENDER_OVERRUN` |

## 11. Library Decisions (base §8)

| Capability | Decision | Pin |
|---|---|---|
| RTOS kernel | third-party: `FreeRTOS-Kernel` | pinned tag in `deps.json` |
| GUI | third-party: `LVGL` | pinned tag |
| File system | third-party: `FatFS` | pinned |
| CMSIS core + STM32F7 device headers | third-party: `CMSIS_6` + `cmsis_device_f7` (registers/startup only) | pinned |
| Typed error values | base lib to create (`ws-error-embedded-c`) — first per §8 bootstrap | pinned ref after publish |
| Pub/sub bus primitives | base lib to create (`ws-bus-embedded-c`) | pinned ref after publish |
| MCU HAL (STM32F7) | base lib to create (`ws-hal-stm32f7-embedded-c`) | pinned ref after publish |

Lib names carry the language per base §8 (`ws-<name>-<language>` — full example: `ws-error-embedded-c`, its C++23 sibling `ws-error-cpp23`) so an embedded-C lib is never confused with a C++/Python/TS lib of the same capability.

**Constraints register:** no vendor HAL/LL/framework (embedded_system_spec §13.1) · no heap after init, `malloc` off · only CMSIS register material from ST · **no Python** (lead decision — tooling automation is C++ over OpenOCD/KiCad native interfaces) · every dependency in `deps.json` or it does not exist (base §8).

## 12. GUI Behavior Contracts & Tier-2 Config Whitelist

**Screens:** **Home** (idle status, quick run entry, card/role indicators) · **Run** (live graph target-vs-measured, phase banner, duty %, setpoint override control, abort — gated by role) · **Profiles** (list, select, role-gated edit/delete) · **Profile Editor** (segment table: add/edit/delete/reorder; phase labels; admin only) · **Logs** (run list, per-run graph replay, summary, role-gated delete) · **Error Log** (fault history: code, severity, timestamp; clear/reset actions) · **Settings** (role-gated sections below) · **Sign-in** (PIN pad; guest entry point).

**Global fault banner:** appears at the top of **every** screen only while a fault is active (never visible otherwise); shows the fault code/summary; actions: **clear** (acknowledge), **reset** (fault recovery sequence), **jump to the Error Log page**.

**Behavior contracts:** every mutation is a command through the bus (never direct writes to another system's data); role gating appears at the command layer (GUI mirrors it); live views coalesce to render cadence; **a run only starts after a signed-off pre-run check**: storage mounted, SD integrity check passed (write/read-back), free space ≥ expected run log size (computed from the profile's duration + reserve), sensor valid, no active fault — any failure refuses the run with a named fault (`STORAGE_LOW`, `LOG_CHECK_FAILED`, `SENSOR_*`), it never half-starts; the **low-space warning** (settable limit, Tier-2) is raised at **every** run start while free space is below the limit — it re-fires even after being cleared, until the space is resolved; override is session-scoped and visibly marked on the Run screen.

**Tier-2 config whitelist (user-settable via Settings):** PID `Kp/Ki/Kd`; thermocouple calibration offset (°C ×100, within ±10 °C); control window length (1–5 s); safety thresholds (max temp, runaway slope °C/min, sensor-stale timeout), only stricter than the build; **storage low-space warning limit**; display brightness/timeout. Everything else is developer-tier config.

## 13. Phased-Plan Table Rows (doc 5 decomposes these)

| # | Phase | Outcome |
|---|---|---|
| 0 | Foundations | family layout bootstrap (`$WS_ROOT`, orgs, workspaces repo, `stm32/` image), repo scaffold, `deps.json`, `ws-error` + `ws-bus` + `ws-hal-stm32f7` core (clock/gpio/spi/i2c/uart/timer) with host fakes |
| 1 | Hardware (low-voltage bench) | Breadboard prototype first: KiCad spike → schematic + wiring docs, hazard analysis + fail-safe record (H3), BOM, Stages 1–4 bench verification (`P1.S2.T1` verified 2026-12-10). Stage 5 H3 oven wiring (`P1.S2.T2`) deferred to `S5.4` post-wireless flashing |
| 2 | Sensing & safety + `NUCLEO-F767ZI` pivot (`S2.4`) | MAX31855 path, `temp_sampling`, `safety_monitor`, `NUCLEO-F767ZI` board target + HAL `v0.3.0` (`USART3`), live sensing & fault latch verified on bench (2026-12-10) |
| 3 | Control + `host_link` | `oven_control` (profile engine, built-in/RAM profiles, PID, 2 s window, physical `B1` abort) + shared C17 protocol + framed `host_link` serial protocol; bench dummy-load tests |
| 4 | Interactive Web UI (USB, bench dummy load) | spec delta (`cpp23` + `web_ui` + `typescript`), thin C++23 server + React/Vite/`uplot` UI over USB (no screen; bench dummy load only) |
| 5 | ESP32-S3 wireless bridge + wireless flashing (`S5.1–S5.3`) | dedicated 3.3 V reg + ESP32-S3 UART bridge, authenticated Wi-Fi WebSocket link, safety-gated wireless STM32 flashing (`P5.S2.T3`) verified on bench dummy load |
| 5.4 | Bench-to-oven transfer, re-check & Stage 5 H3 (`S5.4`) | single move from bench into oven enclosure, mandatory low-voltage post-relocation re-check (`bench_bringup_workbook.md` §5.0 `R1–R6`), deferred Stage 5 H3 mains (`P1.S2.T2` + `signoff_h3.md`), first supervised wireless oven run |
| 6 | Dedicated screen, storage & roles | on-device SD (`storage`, `profile_store`, `run_logger`), dedicated LVGL touchscreen on replacement `STM32F746G-DISCO` (PC sim → panel), unified `access_control` (`F9`, `F11`) across screen & Web UI |
| 7 | Integration & release | full-profile soak & real PCB oven reflow (after `S5.4` H3 sign-off), thermal verification, as-built record, user docs, gate-4 sign-off |
| 8 | PCB (oven-made) | schematic from the as-built breadboard (incl. ESP32 wireless header & controller/display headers), layout, fab, oven-reflowed assembly, swap, gate-4 re-run |

Cross-cutting every phase: role-aware contracts (actor fields + permission seams, not wired until phase 6) · hardware_tech_spec gates wherever energy is involved · fake-HAL host tests before any port.

## 14. Open Decisions & Assumed Defaults

- **Project name:** `reflow_oven` (lead decision) — the app/repo name; the project root directory carries it (base §3, "The working area is not the project root").

- **Assumed defaults** (flagged per embedded_c §14): D1–D4, D8, D10–D13 as tabled in §8 — override any at acceptance.
- **To procure:** thermal cut-out, mains fuse + holder, microSD card — candidates, sizing math, and DigiKey/Mouser search links in `docs/procurement.md` (lead selects exact MPNs; they become BOM rows in P1.S1.T2).
- **Component docs:** **complete** — all 13 documents present and PDF-verified in `$WS_ROOT/ws-docs/` (2026-11-07); manifest `TO_COLLECT.md`, fetch script `ws-tools/collect_component_docs.sh`. The `embedded_system_spec.md` §4 early-download requirement is satisfied. Pin map drafted at `hardware/wiring/pin_map.md`; its Verify column clears during P1.S1.T3.
- **2026-12-09 Pivot Decisions (RATIFIED by Lead):**
  1. **Phase 4 USB Web UI + Backend:** Thin local **C++23** server (`Boost.Asio` + `Boost.Beast` + `nlohmann_json` + `ws-error/bus/config-cpp23`, `ws-workspaces-cpp23-web`) + **`lift-lab` frontend stack** (**React 19 + TypeScript 5.9 + Vite 8 + Tailwind v4 + `uplot` + Zustand + `@tanstack/react-router` + `ws-error-typescript` + `pnpm`/Node 24 + Biome + Vitest + Playwright**; dropping `dexie` and `@bufbuild/protobuf` as unnecessary here).
  2. **Link-loss policy during active reflow:** STM32 continues the bounded active profile safely under **`safety_monitor` (`F1–F5`) + `K1`** with `LD3` `LINK_LOST` alert & physical `B1` (`PC13`) abort live.
  3. **Phase 5 ESP32 toolchain & protocol:** Self-contained **ESP32** in **C/C++ via containerized `ESP-IDF`** (`ws-workspaces/esp32`, zero Python in project scripts), communicating with STM32 and the C++23 server via a **shared pure-C17 wire protocol library** (universal fixed-width structs + CRC16).
  4. **Phase 6 & Phase 8 display path:** Replacement **`STM32F746G-DISCO`** for Phase 6 (reusing preserved `boards/stm32f746g_disco/`), then an **external display** (with an on-board display connector and optional STM32 chip port) when building the **Phase 8 custom PCB**.
- **2026-12-10 Bench-to-Oven & Wireless Flashing Decisions (RATIFIED by Lead):**
  1. **Bench hardware sufficiency:** Stages 1–4 low-voltage hardware & live MAX31855 fault-latch/reset checks (`N-U4`, `N-U11`, `N-F6`, `B4`/`B5` `0x0022` latch, `B6` reset clear) are sufficient to move into Phase 3–5 software & bench dummy-load development.
  2. **Defer Stage 5 (`P1.S2.T2`, H3 240 VAC) until post-Phase 5 wireless STM32 flashing:** hardware stays on the bench until ESP32-S3 wireless bridge + wireless STM32 flashing (`P5.S2.T3`) work, so the controller transfers into the oven enclosure **once** without removal for ST-Link flashing.
  3. **Mandatory Post-Relocation Re-Check (`S5.4` / `bench_bringup_workbook.md` §5.0 `R1–R6`):** after moving from bench to oven and BEFORE attaching H3 240 VAC mains, re-verify unpowered shorts, `R2` fail-safe pull-down, loaded low-voltage rails, `F1–F5` SSR hold-off, live `B1–B5` MAX31855 + open-TC trip, and in-enclosure wireless flash + `B1` abort.
  4. **Defense-in-depth wireless STM32 flashing with mutual-exclusion `RUN / FLASH` switch (`P5.S2.T3`):** all four interlocks (`IDLE` + `SSR=OFF` + LAN auth + physical `RUN / FLASH` switch) are implemented from day one; **switch = `FLASH`** permits flashing and **refuses `StartRun`**, **switch = `RUN`** permits heating runs and **refuses flashing**. During bench dev (`S5.1–S5.3`), the physical switch enforcement flag (`WS_CFG_FLASH_SWITCH_ENFORCE`) may remain disabled (`0`, leaving the first 3 interlocks active); it **must be enabled (`1`) and verified in `S5.4` (`R6`) before live H3 oven operation**.
- **2026-12-27 Profile Decisions (RATIFIED by Lead, `P3.S2.T1`):**
  1. **Starter profiles:** SAC305 = 1.5 °C/s to 150 °C, 0.33 °C/s to 180 °C, 1.2 °C/s to **240 °C**, hold 10 s. Sn63/Pb37 = 1.5 °C/s to 140 °C, 0.25 °C/s to 160 °C, 1.2 °C/s to **210 °C**, hold 10 s. General values for the alloy, still to be proven in the real oven.
  2. **Limits for edited profiles:** target ≤ 250 °C, ramp ≤ 3 °C/s, hold ≤ 10 min per segment, ≤ 8 segments; anything else is `PROFILE_INVALID`.
  3. **Slow oven:** a hold starts once the oven is within 5 °C of the target; 120 s late at any target aborts the run with the heater off.
  4. **End of run:** the heater is off for the whole cool phase and the run completes at 50 °C; after 60 min of cooling it is reported as aborted.
  5. **Default profile outside the limits (2026-12-30):** it cannot be selected or started (`PROFILE_OUT_OF_RANGE`), and the user gets a warning that a default profile is set outside the allowed range (`oven_control` health is `DEGRADED`). A selection the limits no longer allow is cleared. The other profiles keep working.
- **2026-12-30 Control Decisions (RATIFIED by Lead, `P3.S2.T2`):**
  1. **Override:** changes the target of the current heating segment only. The next segment uses its own target again, and all time limits still apply: however often it is used, a segment lasts no longer than one ramp to the highest allowed target plus the 120 s of lateness and its hold. An override to a temperature the oven already has ends a segment without a hold at once.
  2. **Safety limits:** a user may only make them stricter than the build (280 °C, 240 °C/min, 1 s). Profile limits follow at today's distance (30 °C, 1 °C/s), so a profile that no longer fits is blocked with the warning. Strictest accepted values, chosen by the agent to keep the oven usable: 150 °C, 120 °C/min, 0.5 s.
  3. **Calibration offset:** within ±10 °C.
  4. **Settings during a run:** refused. Exception: in a tuning run, which only an admin can start, an admin may change the PID gains.
- **2027-01-01 Host Link Decisions (RATIFIED by Lead, `P3.S3.T1`):**
  1. **`LINK_LOST`:** raised after 3 s of silence during a run (three missed messages). The run continues, as decided on 2026-12-09.
  2. **Test tool:** the simulator's browser page can also control the real board, through `reflow_link`. View only stays the default; control needs `--board --control`, asks before every start, and only listens on this computer. For the SELV bench only.
  3. **UART:** the interrupt-driven mode went into the public `ws-hal-stm32f7-embedded-c` (`v0.7.0`), not into this project.
  4. **Chosen by the agent:** the protocol library stays in this project; outside a run a silent computer is no alert; `LD3` blinks for `LINK_LOST` and is steady for a fault; the 1 Hz console text pauses while a computer is connected; a command that took more than 1 s to arrive is refused, except `AbortRun`; at most four commands per 100 ms pass, so that `B1` and `safety_monitor` always find room in their queues.
- **KiCad wrapper:** ungoverned spike, **no Python anywhere** (lead decision) — native agent access or a C++ wrapper; flash/debug automation likewise runs through OpenOCD driven from C++. If the wrapper becomes a governed tool it binds `cpp23_tech_spec.md` (delta confirmation).
- **Phase names:** a profile holds `preheat`, `soak` and `reflow` segments. `cool` is added to every run by the engine and cannot be stored, so no profile can leave it out.
