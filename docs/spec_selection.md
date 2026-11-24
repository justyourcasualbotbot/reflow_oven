# Spec Selection Record — Reflow Oven Controller (`embedded_core`)

**Date:** 2026-11-07 (updated 2026-11-24 after spec-audit cleanup) · **Project root:** `reflow_oven/` (the `embedded_core` workspace serves several projects; per base §3 the root directory carries the app name — created 2026-11-07) · **Spec library:** `~/Projects/tech-specs/`

**Project in one paragraph.** A reflow-soldering oven controller built from a desktop oven (NZ, 240 V mains). RTOS firmware on an STM32F7 Discovery board (candidates: STM32F746G-DISCO, STM32F769I-DISCO) reads a K-type thermocouple via a MAX31855 amplifier, drives a Crydom D2410PG SSR (via BC547B) switching the heating elements, and runs closed-loop reflow profiles. Power chain: mains → PMT-12V35W2BA (12 V 35 W) → LM2596TV-ADJG buck → board rails. On-device touchscreen GUI: run profiles, live temperature-vs-time graph, profile create/select, past-run logs. Bus-mediated pub/sub systems, each owning its data. Side experiment: agent-driven KiCad schematic design (native or via a wrapper). Post-v1 feature: remote access from the lead's localhost (initial thought: ESP32 for WiFi; open to alternatives).

## The set (assembly order)

| Layer | Spec | Strength | Evidence | Role |
|---|---|---|---|---|
| base | `base_tech_spec.md` | mandated | included by definition in every set | shared process, principles, contracts, planning, workflow |
| language | `embedded_c_tech_spec.md` | language | spec: "It applies to every project whose firmware is written in C." · prompt/stack: accepted stack is Embedded C firmware | C/CMake realization of the base |
| architecture | `embedded_system_spec.md` | direct | spec: "firmware images match this document" · prompt: "rtos based" MCU firmware driving real hardware | firmware architecture at firmware altitude |
| architecture (hardware) | `hardware_tech_spec.md` | direct | spec: "It applies only when a project includes custom hardware…" · prompt: design the hardware schematic, 240 V oven conversion, SSR/power chain | hardware design lifecycle, hazard-class safety, verification gates — **NEW this session** |

Chains:
- Firmware: `embedded_system_spec.md` → `embedded_c_tech_spec.md` → `base_tech_spec.md`.
- Hardware: `hardware_tech_spec.md` → `base_tech_spec.md` (independent architecture-layer spec; language-unbound, not a companion of any software spec).

Companion closure satisfied.

## Accepted stack (doc 2's first round ratifies this; it does not re-open it)

- **Language:** Embedded C (C11/C17 dialect per `embedded_c_tech_spec.md`).
- **RTOS:** FreeRTOS, pulled from the official **`FreeRTOS-Kernel`** GitHub repo at a pinned tag — **not** the STM32Cube-wrapped middleware (lead's explicit refinement).
- **HAL:** **home-grown wrapper library based on CMSIS** — our own clock/pin/peripheral code over register definitions from ST `cmsis_device_f7` + ARM `CMSIS_6` (startup/system files used as-is). **No STM32CubeHAL, no CubeMX** (lead's explicit refinement).
- **GUI:** LVGL (C), on-device only.
- **Build:** CMake + Ninja + `arm-none-eabi-gcc`; flash/debug via on-board ST-Link.
- **Base libs first (base §8 bootstrap):** error/value types, pub/sub bus primitives, MCU wrapper — general-purpose, developed workshop → published → consumed via pinned manifest.
- **Board steer:** STM32F746G-DISCO (RGB-LTDC panel is hand-bring-up-able; the F769's MIPI-DSI is not, without ST middleware). Advisory only; final choice is a doc-2/5 planning decision.

**Options the stack was chosen from and recorded objections:** Option B (C++23 + FreeRTOS + TouchGFX) — rejected: TouchGFX code-gen fights base §6's app-layer split, `cpp23_tech_spec.md` is host-first, GCC 13+ floor. Option C (mixed C + C++23) — rejected: two language specs on one firmware image with no boundary rules. ThreadX — viable but less community material. Zephyr — rejected: its west/devicetree/Kconfig app model structurally conflicts with the CMake + `deps.json` manifest discipline (base §8). Lead's state at acceptance: "no stack yet" → this proposal → accepted as written.

## Near-miss register

| Spec | Why not | Would apply if |
|---|---|---|
| `system_architecture_spec.md` | v1 is firmware-only; no host-side software | any host component appears (e.g. the future remote-access service) |
| `web_ui_tech_spec.md` | no browser UI in v1 (deferred by lead to feature start) | the remote-access feature confirms a browser UI |
| `typescript_tech_spec.md` | no TypeScript code in v1 | browser/Node code joins (remote UI) |
| `cpp23_tech_spec.md` | accepted stack is Embedded C only | C++23 joins (firmware switch or host app) |
| `python_tech_spec.md` | KiCad wrapper is an ungoverned spike; not project code; no Python spec exists in the library | the wrapper becomes a governed tool → language gap → author `python_tech_spec.md` (Phase 5 loop) + delta confirmation |

## Gaps and their disposition

1. **Hardware design / mains safety** — closed this session by authoring `hardware_tech_spec.md` (new universal spec; summary-first gate approved by the lead with revision: generic "software tech specs", `embedded_system_spec.md` named only as an example). Recursion test: domain-free ✓, recurring ✓, not owned ✓.
2. **Base-lib workshop infrastructure** — resolved by base §3's Phase-0 bootstrap rule (amended 2026-11-07 / 2026-11-24): `$WS_ROOT` (`~/ws/`), `ws-tools/sync`, and the `ws-base-libs` / `ws-sandboxes` / workspaces GitHub orgs are stood up on first use in Phase 0. See `spec_review_notes.md`.
3. **Reflow-domain concerns** (profile persistence, run logs, thermal-runaway protection, SSR zero-cross cadence) — project-specific by design; `project_understanding.md` absorbs them.

## Assumptions accepted (round 1, all defaults)

- v1 GUI is on-device touchscreen only; logs/past runs live on-device in v1.
- KiCad agent experiment runs as an ungoverned spike; wrapper governance (and any Python language spec) deferred to a later delta.
- Future remote access defers its specs (`web_ui_tech_spec.md` + `typescript_tech_spec.md`, possibly `system_architecture_spec.md`) to feature start.
- 240 V mains safety is first-class in planning and gate-4 checklists (now also mandated by `hardware_tech_spec.md`, H3).

## Open decisions carried forward

- MCU final choice: F746G-DISCO (steered) vs F769I-DISCO.
- `$WS_ROOT` / `ws-base-libs` / `sync` bootstrap (see gap 2).
- KiCad wrapper: spike → if promoted, governance home + `python_tech_spec.md` authoring.
- Remote-access transport: ESP32 vs the boards' **on-board Ethernet + RJ45** (verified on both Discovery boards; F769 also has PoE + a WiFi-daughterboard connector) vs USB — decide at that feature's planning.

## Proposed changes to existing specs (audit status)

Full analysis and resolution status in `spec_review_notes.md`. On 2026-11-24 (lead-directed spec cleanup), A1–A8 (`base_tech_spec.md`), B1 (`system_architecture_spec.md` applicability), B2 (`embedded_system_spec.md` / `embedded_c_tech_spec.md` self-sufficiency), cross-spec alignment (`$WS_ROOT/ws-libs/` linking, `ws-<name>-embedded-c` naming, `WS_ERROR_TYPE` severity, `board_init.c` HAL seam, host+target presets), and `hardware_tech_spec.md` tightening were applied to the canonical library and re-staged into `docs/`. Remaining open proposals: B3 (mixed C/C++ firmware pairing) and B4 (library filename `_tech_spec` vs `_spec` convention).

## Staged into `docs/` (Phase 6)

`base_tech_spec.md` · `embedded_c_tech_spec.md` · `embedded_system_spec.md` · `hardware_tech_spec.md` — copies; `~/Projects/tech-specs/` remains the canonical library.

## Handoff

The next step is the doc-creation loop in `base_tech_spec.md` §1–§2 — **the rest** — starting with doc 2, `project_understanding.md`, whose first round **ratifies the accepted stack** above (re-states the decision and its recorded objections) instead of re-opening it. The lead may still revisit the stack, which restarts the acceptance protocol.
