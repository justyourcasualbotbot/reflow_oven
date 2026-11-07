# testing_spec.md — Reflow Oven Controller (`reflow_oven`)

**Status:** awaiting lead acceptance · **Date:** 2026-11-07 · **Inputs:** `base_tech_spec.md` §9/§13, `embedded_system_spec.md` §16/§16.1, `embedded_c_tech_spec.md` (host build, `tests/*_test.c`), `hardware_tech_spec.md` §6, `project_understanding.md`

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

F1–F5 also require the **hardware backstop** named in `hardware/safety/`'s hazard analysis to be verified separately (that is the thermal cut-out / fuse work, not a software test).

## 5. Time as a Test Dimension

Every wait has a timeout; every timing budget is recorded with headroom (base §13). Fake-HAL clock is steerable so profile runs are tested in seconds. On-target budget checks: sampling task 100 ms period / 20 ms deadline, control 1 s / 100 ms, GUI touch-to-visual ≤ 100 ms, all measured with ≥ 2× headroom at gate 3. A **long-run soak** (accelerated on host; real-time overnight on dummy load at phase 7) verifies hours-long runs: no queue overflow, no log backlog, no memory growth.

## 6. Gate-4 User-Test Discipline (lead's rules)

Gate-4 tests are chosen to be **things CI struggles with or things real users will do** — the test asks "does it work the way a user would want it to?" (feel, timing, wording, recovery), not "does the function return 0". Each gate-4 entry has three parts:

1. **How to run** the test (steps a person follows on the device).
2. **What to expect** (observable behavior — screen, sound of the relay, log entry).
3. **How to break it** — a deliberate abuse attempt verifying the system **doesn't allow it, doesn't crash, and/or is recoverable** (e.g. yank the SD card mid-run; abort during reflow; spam the touchscreen; edit a segment while a run is queued).

These instructions are maintained in **`docs/test_guide.md`** (§8) alongside the checklist. The checklist is **accumulating** (base §13): each phase appends its rows; earlier rows re-run at every later gate so regressions surface where they occur. Gate 4 is signed off by the lead.

## 7. Accumulating Gate-4 Checklist (seed — phases append)

| # | Phase | User test | How to break it |
|---|---|---|---|
| 1 | 2 Sensing | device reads room temp plausibly; touching the probe tip moves the graph live | disconnect the thermocouple → banner + output off |
| 2 | 3 Control | dummy-load lamp ramps per a test profile; abort stops output immediately | abort during heat-on → lamp off ≤ 1 window |
| 3 | 4 Storage | create/edit/save a profile; power-cycle; it is still there with its segments | pull the card mid-save → no corrupt profile on reinsert |
| 4 | 4 Logs | finish a run; find it in Logs; the graph replays target-vs-measured | delete a run as operator → denied; as admin → gone after confirm |
| 5 | 5 GUI | every screen usable by touch; graph readable at 1 m; fault banner appears only on fault and clears/resets/jumps | spam taps during a run; fault during graphing → banner overlays cleanly |
| 6 | 6 Roles | sign in as each role; each sees exactly its allowed actions | operator tries profile edit → denied and logged |
| 7 | 7 Integration | full profile on the dummy load to completion; summary + log saved; phases match the profile | power-cut mid-run → reboot shows output off + incomplete run marked |
| 8 | 7 Release | full reflow profile in the oven with a test board (lead present, hazard gates passed) | runaway drill: simulate sensor failure mid-run → cut-out behavior per hazard analysis |
| 9 | 4 Storage | low-space warning appears at run start when below the settable limit | clear the warning, keep the space low → it re-fires on the next run anyway |
| 10 | 4 Storage | run refused with a clear reason when the card is full or corrupt | fill/corrupt the card then press Run → refuses cleanly, no half-start, recovers after card fix |

## 8. The Test Guide (`docs/test_guide.md`)

A standing companion doc, maintained with the checklist: for every gate-4 test — **how to run / what to expect / how to break it / pass criteria** — plus how to run the host suite and on-target suite (`scripts/test.sh` variants) and how to read the sim harness output. It is written for a person at the bench (the lead), never for CI. Its audience rules are the same as user docs' (it explains how to *verify*, never how to build).

## 9. CI Gates (GitHub Actions + canonical scripts)

CI invokes **only** the canonical command set (`project_understanding.md` §8) — never a parallel set of commands:

| Gate | Runs | Fails on |
|---|---|---|
| 1 build | host build + target cross-build (`scripts/build.sh`) | any warning (`-Werror`), size/stack budget breach (flash ≤ 800 KB, RAM ≤ 240 KB) |
| 2 unit | host tests (`scripts/test.sh`) + `scripts/lint.sh` | any test failure, any lint finding |
| 3 integration | assembled image + on-target suite on attached hardware (local/HIL — not blind CI) | any integration failure or timing-budget breach |
| 4 user test | §6–§7 checklist run by the lead on the device | any unmet expectation or unsafe break-it result |

Push/PR CI runs gates 1–2; gate 3 runs where hardware is attached; gate 4 is the lead's run and is the only gate that says "done" in the lead's terms (base §9). Time is enforced everywhere: hung tests are CI failures, not timeouts-that-pass.
