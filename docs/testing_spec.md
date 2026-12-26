# testing_spec.md — Reflow Oven Controller (`reflow_oven`)

**Status:** accepted (2026-11-24) · **Amended:** 2026-12-19 (full spec sync: `base_tech_spec.md` §9/§13 timeout triage, optional Gate 3.5 & Gate 4A/4B handshake, `embedded_c_tech_spec.md` §3.2 CTest timeouts, `embedded_system_spec.md` §16 phase-gate lifecycle reviews, and Phase 4+ Browser Web UI testing & `web_ui_tech_spec.md` §10.6 `D22` / §12 alignment) · **Date:** 2026-11-07 · **Inputs:** `base_tech_spec.md` §8–§9/§13, `embedded_system_spec.md` §14/§16/§16.1, `embedded_c_tech_spec.md` (§3.2 CTest timeouts, host build, `tests/*_test.c`), `hardware_tech_spec.md` §6, `web_ui_tech_spec.md` (§4, §7.3, §10.6, §11.3, §12, §14 — active from Phase 4), `project_understanding.md`

## 1. Purpose & Boundary

This doc fixes **when, how, and what to verify** and the **CI gates** for `reflow_oven`. Boundary: it governs **software** verification. Hardware verification (unpowered checks, staged energising, load/thermal runs) is `hardware_tech_spec.md` §6's and its records live in `hardware/safety/`; firmware tests run against hardware only after that spec's gates have passed for the block in use. Host-test mechanics (native build, fake HAL, `tests/*_test.c` layout) are `embedded_c_tech_spec.md`'s; this doc says which tests exist and when they run.

**Verification stance (lead decision):** tests are gated **per task** — every task declares its minimum tests and they must pass — with **no percentage gate**. Safety-critical systems additionally require the named **fault-injection matrix** (§4) cases to pass. The host test framework is **Unity** (pinned in `deps.json`).

## 2. Test Tiers — when and how

| Tier | What runs | When | How |
|---|---|---|---|
| **1. Host tests** (default) | every system standalone against an in-process bus, peers simulated; fake HAL behind the behavioral interface; steerable clock; Unity | every commit; gate 2 | `scripts/test.sh` (host build, workspace container) |
| **2. On-target tests** | boot smoke, peripheral bring-up against real hardware (MAX31855 SPI, SDMMC mount, LTDC frame, touch I2C), timing budgets (§5) | where a board is attached; end of each hardware-touching task; gate 3 support | `scripts/test.sh --on-target` via ST-Link |
| **3. Integration** | the assembled image performing cross-system journeys on the board with a **dummy heater load** (lamp/resistive) — never the oven at this tier | end of each phase; gate 3 | device attached; sim harness observability |
| **4. User test** | the accumulating gate-4 checklist (§6–§7) — real-user journeys and abuse cases on real hardware | phase close; gate 4 | run and signed off by the lead |

Simulation discipline (`embedded_system_spec` §16.1) sits underneath tier 1: system designs are validated on the host before porting; **GUI is always built and seen in the LVGL PC simulator first**. Host tests are the only tier CI runs blind; tiers 2–3 need hardware and run wherever a board is attached (the workspace's HIL setup).

## 3. What to Verify — per-system minimums

Each task names its slice of these; a system is not done until its rows pass.

| System | Must verify (host unless noted) |
|---|---|
| `temp_sampling` | sample cadence; °C ×100 conversion; validity classification (open/short/noise/stale); filter behavior; SPI fault path |
| `oven_control` | segment/phase state machine incl. end-of-profile; PID convergence on a simulated plant (first-order lag); 2 s window switching incl. min-off-time; temporary override is session-scoped and never persisted; abort path leaves output off |
| `safety_monitor` | the full fault-injection matrix (§4); trip **and** clear/reset semantics; independence from `oven_control` state |
| `profile_store` | CRUD round-trip; segment validation; corrupt-file rejection; capacity limits; template set intact after user edits |
| `run_logger` | per-run file integrity; index recovery after interrupted write; summary correctness; delete permissions |
| `access_control` | the permission matrix (guest/operator/admin) enforced at the command layer; PIN failure handling + rate limit; session lifetime |
| `gui` | contracts per `project_understanding.md` §12 (LVGL PC simulator): role-gated controls hidden AND commands rejected; fault banner appears/clears; graph coalescing |
| `storage` | mount/unmount; card-absent boot (fail loud); card-removed mid-run degradation (§4) |

### 3.1 Browser Web UI Verification (Phase 4+, `web_ui_tech_spec.md` §12)

Starting at Phase 4 (`ui/` React 19 + TypeScript + Vite + Tailwind v4 + `uplot` + Zustand served by the thin local C++23 `server/`), browser UI verification runs across three deterministic levels under explicit finite timeouts (Vitest `<= 10 s` per test with `vi.useFakeTimers()`; Playwright `<= 60 s` per spec / `<= 10 s` action):

- **Level 1 — Contract Tests (`scripts/test_ui.sh`, Vitest):** Mocked `/api` & `/ws` transport verifying golden JSON wire framing against the shared C17 protocol lib, command correlation lifecycle (timeout → terminal state → retry affordance; late response dropped & logged), disconnect → stale indicator → reconnect → re-snapshot, and 3-level error `severity` (`"recoverable" | "degraded" | "fatal"`).
- **Level 2 — View, A11y & Container-Extreme Tests (`scripts/test_ui.sh`, Vitest):** Every screen (`/`, `/profiles`, `/settings`, `/logs`, and Phase 6 `/auth`) renders all four UX states (`loading`, `empty`, `error`, `data`), resolves known `PascalCase` error codes + unknown-code fallback with copyable `correlation_id`, fails loud on invalid Tier-1 `config/ui.json`, clamps Tier-2 UI preferences safely per display class (`§14`), enforces `shell/` vs. `@container` reflow ownership (`§4` rule 8), and holds layout cleanly at tightest and widest `@container` bounds.
- **Level 3 — E2E Smoke & D22 Viewport Min/Max + Transition Matrix (`scripts/test_ui.sh e2e`, Playwright against `server/` with `MockTransport`):** Happy + fault-injection paths (`F1–F5` Fault Banner, Start/Abort, Setpoint Override, Profile CRUD, CSV export, USB/WS link-loss banner) plus the full **D22 Viewport Min/Max & Transition Matrix** across every route in scope:

| Display Class (D22) | Status | Viewport Rule | Min Edge (`W×H`) | Max Edge (`W×H`) | Visual & Reflow Contract |
|---|---|---|---|---|---|
| **1. Ultrawide / Large Desktop** | `Supported` | `width >= 1600px` | `1600×900` | `2560×1080` *(cap)* | `max-width` bounds & `45–75ch` measures; `uplot` scales without stretching controls |
| **2. Standard Desktop Landscape** | `Primary` | `1280–1599px` & landscape (`W >= H`) | `1280×720` | `1599×900` | Full bench console shell (live `uplot` curve + phase banner + Start/Abort + override + status) |
| **3a. Split-Screen / Tablet Landscape** | `Supported` | `900–1279px` & landscape (`W >= H`) | `900×640` | `1279×800` | Horizontal-first: keep live curve wide; convert side panels to overlay drawers |
| **3b. Tight Split / Portrait Tablet / Vertical Monitor** | `Supported` | `640–899px` (any) OR `900–1440px` portrait (`H > W`) | `640×900` | `899×900` & `1080×1920` | Vertical-first stack; zero horizontal scroll |
| **4. Mobile Web Portrait** | `Supported` | `360–639px` | `360×800` | `639×900` | Bench/oven phone view: single-column flow, stacked segment/log cards, `85dvh` bottom sheets, prominent `>=44×44px` Start/Abort/Fault controls, `>=16px` inputs, `100dvh` + `env(safe-area-inset-*)`, reflow to `320px` |
| **5. Short-Height Landscape** | `Supported` | `max-height: 500px` | `800×480` | `1280×500` | Rotated phone at bench: unstick secondary toolbars while keeping Abort & Fault Banner reachable |

- **Browser UI Always-Tested Invariants (`web_ui_tech_spec.md` §12.3):** (1) unknown error fallback + narrow/short-viewport Fault Banner wrapping & scrollable copyable `correlation_id` (`§11.3`), (2) WS/USB link-loss → stale indicator → reconnect → re-snapshot, (3) four states on every view, (4) `config/ui.json` fail-loud & viewport-safe Tier-2 pref clamping (`§14`), (5) command timeout → terminal → retry, (6) Biome layer boundaries + `shell/` vs. `@container` ownership (`§4` rule 8), (7) **min & max edge fidelity per screen and D22 class** (`scrollWidth <= clientWidth`, unclipped primary/safety controls, alignment against `docs/ui-blueprints/<screen-slug>/`), (8) **dynamic cross-class transitions** (`1 ↔ 2 ↔ 3a ↔ 3b ↔ 4` and landscape ↔ portrait preserving active route, live run/override draft, open drawer/sheet, and focus with zero dead-zone flicker), and (9) **narrow-viewport overlay & touch reachability** (`360px` drawers/sheets focus-trapped, `overscroll-behavior: contain`, dismissible, zero hover-only actions, single-pointer + keyboard alternatives for segment reorder/zoom per WCAG 2.5.7).

## 4. Safety-Critical Fault-Injection Matrix (mandatory — no task may skip)

| # | Injected fault | Required behavior |
|---|---|---|
| F1 | thermocouple open / short / noise | `SENSOR_*` fault raised, heater output **off**, fault banner shown; clear only after sensor valid |
| F2 | sensor stale (no new sample) | `SENSOR_STALE` → output off |
| F3 | temperature slope > runaway limit while heating | `RUNAWAY_DETECTED` → output off, requires explicit reset |
| F4 | measured temp > max threshold | `OVERTEMP` → output off |
| F5 | control loop stall (output commanded, no window update) | hardware backstop expectation: output times out off; `OUTPUT_TIMEOUT` raised |
| F6 | SD card removed mid-run | run **continues safely** (control independent of storage), `CARD_REMOVED` banner, buffered log preserved or marked lost — no crash, no unsafe output |
| F7 | storage full mid-run | logging degrades (`STORAGE_FULL`), run continues safely |
| F8 | corrupt profile file | rejected at load (`PROFILE_CORRUPT`), run cannot start, no state change |
| F9 | permission abuse (operator edits profile; guest runs) | `PERMISSION_DENIED`, zero state change, logged |
| F10 | power loss mid-run | on reboot: output off (default-off rule), prior run marked incomplete in the index |
| F11 | repeated wrong PIN | `AUTH_FAILED`, rate-limited; no lockout of physical access to the appliance plug (hardware_tech_spec H3 disconnect stays reachable) |
| F12 | free space below the settable low-space warning limit | warning raised **at every run start** while below the limit — re-fires even after being cleared, until space is resolved |
| F13 | free space insufficient for the run (expected log size from profile duration + reserve) | `STORAGE_LOW` fault, **run refused** — never starts |
| F14 | SD integrity check fails pre-run (corrupt / write-read-back fails) | `LOG_CHECK_FAILED` fault, **run refused** — the device never runs without proven logging |
| F15 | high duty (≥ 80 %) for 60 s with < 3 °C rise (probe fell out, dead heater) | `NO_TEMP_RISE` → output off, requires explicit reset |
| F16 | ≥ 30 °C rise within 2 min while commanded OFF, from 60 s after switch-off (SSR or `Q1` failed ON) | `UNCOMMANDED_HEAT` alarm, requires explicit reset; only `K1` can stop the heat |
| F17 | firmware hang or CPU fault with the SSR ON | reset, SSR off within 1.9 s (hang) or immediately (fault); proven on target with `target-drill` |

F1–F5, F15 and F16 also require the **hardware backstop** named in `hardware/safety/`'s hazard analysis to be verified separately (that is the thermal cut-out / fuse work, not a software test).

## 5. Time as a Test Dimension

Every wait has a timeout; every timing budget is recorded with headroom (`base_tech_spec.md` §13) and every CTest host test registers an explicit finite `TIMEOUT` (`embedded_c_tech_spec.md` §3.2). **Timeout triage & realism:** when any test hits its timeout, diagnose hang/bug vs. legitimately tight timer first, fix hangs/regressions at root cause, and record only justified per-test overrides (never blind global bumps or silent retry masking). Fake-HAL clock is steerable so profile runs are tested in seconds. On-target budget checks: sampling task 100 ms period / 20 ms deadline, control 1 s / 100 ms, GUI touch-to-visual ≤ 100 ms, all measured with ≥ 2× headroom at gate 3. A **long-run soak** (accelerated on host; real-time overnight on dummy load at phase 7) verifies hours-long runs: no queue overflow, no log backlog, no memory growth.

## 6. Gate-4 User-Test Discipline (lead's rules)

Gate-4 tests are chosen to be **things CI struggles with or things real users will do** — the test asks "does it work the way a user would want it to?" (feel, timing, wording, recovery), not "does the function return 0". Each gate-4 entry has three parts:

1. **How to run** the test (steps a person follows on the device).
2. **What to expect** (observable behavior — screen, sound of the relay, log entry).
3. **How to break it** — a deliberate abuse attempt verifying the system **doesn't allow it, doesn't crash, and/or is recoverable** (e.g. yank the SD card mid-run; abort during reflow; spam the touchscreen; edit a segment while a run is queued).

These instructions are maintained in **`docs/test_guide.md`** (§8) alongside the checklist. The checklist is **accumulating** (base §13): each phase appends its rows; earlier rows re-run at every later gate so regressions surface where they occur. Before Gate 4, the Pre-4A Pause offers optional **Gate 3.5 External Review** (`external-code-review` skill: `ai-studio` + dedicated read-only Review-Triage Sub-Agent, `fallback` local read-only reviewer, or `skip` logged in `docs/worklog.md`). For software-only / simulated / browser UI checks, **Gate 4A** (Testing Sub-Agent) may run UX and cold-reader doc-clarity walkthroughs (`README.md`, `docs/test_guide.md`, user guides) without re-running automated Gate 1–3 suites; all physical bench, wiring, hardware, and oven checks stay **`[Human / Gate 4B]`** run and signed off by the lead (plus mandatory **Phase-Gate Library Lifecycle Review** on `deps.json` / `ui/package.json` / `ws-base-libs` at phase close).

## 7. Accumulating Gate-4 Checklist (seed — phases append)

| # | Phase | User test | How to break it |
|---|---|---|---|
| 1 | 2 Sensing | device reads room temp plausibly; touching the probe tip moves the graph live | disconnect the thermocouple → banner + output off |
| 2 | 3 Control | dummy-load lamp ramps per a test profile; abort stops output immediately | abort during heat-on → lamp off ≤ 1 window |
| 3 | 6 Storage | create/edit/save a profile; power-cycle; it is still there with its segments | pull the card mid-save → no corrupt profile on reinsert |
| 4 | 6 Logs | finish a run; find it in Logs; the graph replays target-vs-measured | delete a run as operator → denied; as admin → gone after confirm |
| 5 | 6 GUI | every screen usable by touch; graph readable at 1 m; fault banner appears only on fault and clears/resets/jumps | spam taps during a run; fault during graphing → banner overlays cleanly |
| 6 | 6 Roles | sign in as each role; each sees exactly its allowed actions | operator tries profile edit → denied and logged |
| 7 | 7 Integration | full profile on the dummy load to completion; summary + log saved; phases match the profile | power-cut mid-run → reboot shows output off + incomplete run marked |
| 8 | 7 Release | full reflow profile in the oven with a test board (lead present, hazard gates passed) | runaway drill: simulate sensor failure mid-run → cut-out behavior per hazard analysis |
| 9 | 6 Storage | low-space warning appears at run start when below the settable limit | clear the warning, keep the space low → it re-fires on the next run anyway |
| 10 | 6 Storage | run refused with a clear reason when the card is full or corrupt | fill/corrupt the card then press Run → refuses cleanly, no half-start, recovers after card fix |
| 11 | 4 Web UI | live bench dummy-load curve, Start/Abort, Setpoint Override, Profiles, Settings & Logs work cleanly across all approved D22 display classes (`1, 2, 3a, 3b, 4, 5`) — spot-checking min & max bounds against `docs/ui-blueprints/` and sweeping live continuous resize & orientation flips | unplug USB mid-run → STM32 stays safe under `safety_monitor` + `LD3` `LINK_LOST` & physical `B1` abort works; resize/rotate mid-edit or during active fault banner → zero lost draft/state, Abort & Fault Banner stay reachable |
| 12 | 6 Web UI Auth | Web UI PIN sign-in & account management enforce Guest/Operator/Admin roles identically to the on-oven LVGL screen across approved D22 classes | operator tries profile edit or admin action from narrow mobile browser → denied (`F9`), clear inline error, zero crash |

## 8. The Test Guide (`docs/test_guide.md`)

A standing companion doc, maintained with the checklist: for every gate-4 test — **how to run / what to expect / how to break it / pass criteria** — plus how to run the host suite and on-target suite (`scripts/test.sh` variants) and how to read the sim harness output. It is written for a person at the bench (the lead), never for CI. Its audience rules are the same as user docs' (it explains how to *verify*, never how to build).

## 9. CI Gates (GitHub Actions + canonical scripts)

CI invokes **only** the canonical command set (`project_understanding.md` §8) — never a parallel set of commands:

| Gate | Runs | Fails on |
|---|---|---|
| 1 build | host build + target cross-build (`scripts/build.sh`); from Phase 4 also `scripts/server_build.sh`, `scripts/lint_ui.sh`, `scripts/build_ui.sh` | any warning (`-Werror`), size/stack budget breach (flash ≤ 800 KB, RAM ≤ 240 KB), Biome/`tsc`/UI build error |
| 2 unit | host tests (`scripts/test.sh`) + `scripts/lint.sh`; from Phase 4 also `scripts/server_test.sh` + `scripts/test_ui.sh` (Vitest L1–L2 incl. container-extreme layout & Tier-2 clamping) | any test failure, any lint/boundary finding |
| 3 integration | assembled image + on-target suite on attached hardware (local/HIL — not blind CI); from Phase 4 also `scripts/test_ui.sh e2e` (Playwright L3 smoke + D22 Viewport Min/Max & Transition Matrix against mock bridge in CI, and live USB/ESP32 bridge at bench) | any integration failure, timing-budget breach, D22 min/max overflow/clipping, or cross-class transition state loss |
| 4 user test | §6–§7 checklist run by the lead on the device (and from Phase 4 across all approved D22 browser display classes: min/max visual-reference spot-checks against `docs/ui-blueprints/` + live continuous resize & orientation-flip sweeps; phase-gate library lifecycle review on phase close) | any unmet expectation, unsafe break-it result, or unapproved visual/reflow drift |

Push/PR CI runs gates 1–2; gate 3 runs where hardware is attached; gate 4 is the lead's run and is the only gate that says "done" in the lead's terms (base §9). Time is enforced everywhere: hung tests are CI failures, not timeouts-that-pass.
