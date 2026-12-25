# embedded_system_spec.md — Technical Specification (Embedded Systems Architecture)

This document specifies the architecture of firmware that runs **on an embedded target** — an MCU or SoC image with real hardware on the other side of its peripherals. It is an **architecture spec** of the layered set: it shapes the system, and it binds to the language spec its project is written in (peer firmware language specs: `embedded_c_tech_spec.md` for C17, `embedded_cpp20_tech_spec.md` for Embedded C++20). It is read **alongside** `base_tech_spec.md` and the language spec — never instead of either.

This document is **domain-free but hardware-aware**. It mandates shapes, contracts, and workflow for firmware; it never names a product feature. It does know about the realities firmware cannot abstract away: interrupts, fixed memory, real hardware parts, flash, and a toolchain that flashes a board. Where a rule is already stated in `base_tech_spec.md`, this document **realizes** it in firmware and says which base section it realizes — it never restates the rule. Code blocks are neutral examples or pseudocode; the names and shapes they introduce are normative. Concrete realizations — headers, types, build files, command lines — live in the active `1b` language spec (`embedded_c_tech_spec.md` or `embedded_cpp20_tech_spec.md`).

**Sibling of `system_architecture_spec.md`, not a replacement for it.** The two documents are peers at the architecture layer. A project matches the spec that fits the surface: firmware images match this document; host-side services, desktop tools, and other process-based software match `system_architecture_spec.md`. **Applicability:** when a project contains no embedded firmware, this document is ignored in its entirety. A product with both sides carries both specs — each governs its own side, and the link between the two bus segments is an ordinary transport at the boundary. The vocabulary of systems, events, commands, and policies is shared between the two specs on purpose, **and this document — alongside `base_tech_spec.md` and the language spec — is self-contained for firmware-only projects**: it never depends on `system_architecture_spec.md` being present in the set. Where the layers appear to conflict with `base_tech_spec.md`, the base stands (`base_tech_spec.md` preamble).

## 0. Document Map

All planning artefacts live under `docs/` relative to the project root (paths are project-root-relative; absolute paths are forbidden — `base_tech_spec.md` §3). The set assembles **base → language spec(s) → architecture** before any per-project doc begins (`base_tech_spec.md` §1–§2). For a firmware project the assembled set is:

| # | Document | Path | Scope | Created |
|---|---|---|---|---|
| 1a | `base_tech_spec.md` | `docs/base_tech_spec.md` | Language-agnostic shared ideas — in every set | Once, reused; mandated in every set |
| 1b | language spec(s) | `docs/<language>_tech_spec.md` | One per language the firmware is written in: `embedded_c_tech_spec.md` (Embedded C17 / CMake) and/or `embedded_cpp20_tech_spec.md` (Embedded C++20 / CMake). A project with host-side C++ may also carry `cpp23_tech_spec.md` for that side | Once per language, reused |
| 1c | `embedded_system_spec.md` (this doc) | `docs/embedded_system_spec.md` | Universal embedded architecture — components, systems, communication, RTOS policy, HAL strategy, workspaces | Once, reused across firmware projects |
| 1c | peer architecture specs & companions (e.g. `hardware_tech_spec.md` when custom hardware is present; `system_architecture_spec.md` / `web_ui_tech_spec.md` for host/browser surfaces) | `docs/…` | Matched per project surface (language-unbound hardware safety/design lives under `hardware/` when `hardware_tech_spec.md` is matched) | Once, reused |
| 2 | `project_understanding.md` | `docs/project_understanding.md` | Project idea, systems and contracts, **hardware component catalog**, per-system execution/serialization decisions, accepted stack, middleware decisions, workspace answers, error catalog, mechanism adoption table (§0.1) | Per project |
| 3 | `testing_spec.md` | `docs/testing_spec.md` | When, how, what to verify; host/on-target split; CI gates | Per project |
| 4 | `git_workflow.md` | `docs/git_workflow.md` | Project's git/GitHub conventions | Per project, required when agents are used |
| 5 | `project_plan.md` | `docs/project_plan.md` | Phased plan — Phase → Stage → Task with self-contained briefs (`base_tech_spec.md` §9) | Per project |
| 6 | `agent_workflow.md` | `docs/agent_workflow.md` | Agent operating rules (§17) | Per project when agents are used |
| 7 | `worklog.md` | `docs/worklog.md` | Append-only execution log, one entry per Task ID | Per project |

**Active `1b` language spec mapping.** Where illustrative examples or cross-references below cite `embedded_c_tech_spec.md` or C spellings (`ws_app_start()`, `k_<periph>_cfg`, `.h`), they map 1:1 to the project's active `1b` firmware language spec (e.g. `embedded_cpp20_tech_spec.md` with `ws::app::start()`, `k<Periph>Cfg`, `.hpp` for Embedded C++20 projects).

The spec-set assembly leaves a **selection record** at **`docs/spec_selection.md`** — which specs were matched, why, what was rejected, plus the planning-time reuse / extend / create inventory from `$WS_ROOT` and the live GitHub orgs (§14) — that seeds doc 2 (`base_tech_spec.md` §1 & §8). Component documents (datasheets, reference manuals, errata sheets) live in the shared docs store under **`$WS_ROOT/ws-docs/`** and are tracked by reference from the project catalog — never copied into the project repository (`base_tech_spec.md` §3, §4 below). The project's connection-level pin/port map lives at **`hardware/wiring/pin_map.md`** (§4). Other optional artefacts (component comparison tables, research notes) may join `docs/` outside the numbered set (`base_tech_spec.md` §1).

**What the project understanding answers — the embedded checklist.** Every "recorded in the project understanding" statement in this spec resolves to this list:

- The project idea, scope, and features — and the systems needed, their responsibilities, and their data contracts.
- The **accepted stack** and its recorded objections (`base_tech_spec.md` §2 stack acceptance).
- The **hardware component catalog** (§4): every selected part, its role, interface, criticality, why it was chosen, what was compared against it, and which documents in the shared docs store (`$WS_ROOT/ws-docs/`) cover it.
- The **mechanism adoption table** (§1): which of this spec's scalable mechanisms the project adopts, and the lean alternative it accepts for the rest.
- Per-system execution decisions (§5, §12): dispatch context, queue depth, overflow policy, priority, period/deadline where timed; whether payloads ever cross a link (§5).
- The **performance assessment** (§1.1): how important performance is to this product and in which dimensions, which internal accelerators the design depends on (and therefore requires of the MCU), which external offload parts it justifies (each one a component-catalog row), and which design measures carry the rest of the load.
- The **middleware decisions** (§13): RTOS, graphics, filesystem, and HAL choices — each either the default or an override with its recorded informed reasoning and the lead's decision.
- The workspace answers (§15): which provider workspace builds this project, its canonical command set, and how hardware is attached for flashing, debugging, and monitoring.
- The **simulation scope** (§16.1): which system designs are simulated on a host machine before porting, which are accepted exceptions — graphics is always in scope — and which simulators the project wraps.
- The **debug/observability answers** (§15.1): the device pack (register map, probe/flash setup, awareness adapters) and the access level — localhost, tunnel, or authenticated.
- The toolchain answers — the active language spec's planning-time questions, which become the project's canonical command set (`embedded_c_tech_spec.md` §14 / `embedded_cpp20_tech_spec.md` §14).
- The error-code catalog — every code, its meaning, its typical recovery (§11).
- The library decisions: the ratified planning reuse / extend / create inventory from `docs/spec_selection.md` (§14), third-party catalog, constraints register, base/HAL library catalog, authoritative manifest map, and branch-ref register (`base_tech_spec.md` §8).
- Where a user surface exists: its behavior contracts and the Tier-2 config whitelist (§8).
- Where the product controls hazardous energy through unmodified off-the-shelf hardware (without custom hardware): its hazard mitigations and fail-safe rules (`base_tech_spec.md` §13, §16).
- The phased-plan table rows the plan decomposes (`base_tech_spec.md` §9).

### 0.1 Planning relevance — what each project actually carries

The sections in this document are a **repertoire, not a checklist**. A firmware project adopts the mechanisms it needs and only those; `project_understanding.md` records the decision in its mechanism adoption table. The two failure modes this prevents are equally real: a three-LED toy forced through an RTOS, a policy engine, and a pipeline executor is over-architecture that costs more than the product; a multi-sensor, display-bearing, host-connected product with everything in `main()` is under-architecture that will not survive its second feature. Section 1 defines the calibration; the short version is: **the skeleton is mandatory for every project, the mechanisms are adopted when their trigger fires, and the plan scales its depth to the product — a simple project's plan stays simple, and a complex project's plan does not.**

## 1. Planning Relevance & Complexity Calibration

Two layers of this spec have different statuses, and planning must treat them differently:

**The skeleton — mandatory in every firmware project, of any size.** These are the base's rules realized on the target, and they are what keeps even a small firmware from becoming unmaintainable:

- Layering and the public/internal split (`base_tech_spec.md` §4, §6): user code touches the public contract only; hardware is reached through base libs, never around them.
- Errors are values (`base_tech_spec.md` §4): fallible operations return typed error values with traceable context; no silent failure.
- Configuration ownership (`base_tech_spec.md` §7): the owning system owns its config contract; fail loud, never ignore.
- Library strategy and manifest discipline (`base_tech_spec.md` §8): one authoritative manifest per dependency (`deps.json` + `$WS_ROOT/ws-libs/` for C/C++ firmware; native lockfile-backed manifests + `$WS_ROOT/ws-cache/` for any companion managed-ecosystem surfaces, indexed in root `deps.json` without duplicating pins); live GitHub org + `$WS_ROOT` inventory before creating base libs.
- Testing and the four gates (`base_tech_spec.md` §9, §13): build → unit → integration → user test; every task declares its minimum tests.
- The plan's pinning discipline (`base_tech_spec.md` §9): self-contained briefs, disjoint file surfaces, steps as a floor.

**The scalable mechanisms — adopted only when their trigger fires.** Each mechanism below has a cost (complexity, flash, RAM, planning surface) and a trigger. The project adopts a mechanism only when the trigger is met, and records the adoption or the accepted lean alternative in the understanding's **mechanism adoption table**.

| Mechanism | Adopt when | Lean alternative |
|---|---|---|
| Bus-mediated communication (events + commands) | Two or more systems exchange data | Direct calls inside one system; one shared state struct owned by one module |
| Per-system inbound queues with deferred dispatch | Interrupts or concurrent contexts must feed systems | The superloop calls handlers directly in a fixed order |
| RTOS (§12) | Two or more concurrent deadlines, blocking drivers, or middleware that requires tasks | Superloop + hardware timers |
| Policy framework (§10) | Behavior must vary without code change — field tuning, product variants, A/B profiles | Plain config fields and a `switch` |
| Pipeline graph inside a system (§9.2) | One system's processing has three or more stages with fan-out, reordering, or reconfigurable order | A fixed call sequence |
| Runtime config tier / user overrides (§8 Tier 2) | A user surface exists: display menu, host link, field configuration | No runtime tier; all config is compile-time |
| Bootloader / OTA | Devices are field-updatable | Flash via the workspace |
| Host-link or transport system | The device talks to a host, gateway, or cloud | None |
| Graphics (§13) | A display UI exists | LEDs, serial output |
| File system (§13) | Named, persistent, user-visible files are needed | A raw flash region with a record store |
| Logging system with bounded history | Diagnostics must survive after the event (field units, lab units) | Live console output only |

**How the calibration lands in the plan.** A lean project may collapse phases, merge stages into single tasks, and write short briefs — but never drops the skeleton: the four gates still close, briefs stay self-contained, file surfaces stay disjoint. A complex project may not under-decompose: if a stage's brief cannot fit the depth ladder (`base_tech_spec.md` §2), the stage is split, not thinned. The sizing rules are `base_tech_spec.md` §9's; this spec adds only the trigger table above.

> **Good** — a battery-powered temperature beacon (one sensor, one radio, no display): superloop, one sampling system and one comms system, direct calls where only one consumer exists, compile-time config only. The understanding's adoption table names every mechanism it declined and why.
>
> **Bad** — the same beacon planned with FreeRTOS, LVGL, FatFS, a policy engine, and five pipeline stages "for future growth". The future is not paying for this product; delete the mechanisms and keep the skeleton.
>
> **Good** — a handheld diagnostic instrument (sensors, display, storage, host link): RTOS, LVGL, FatFS, per-system queues, policies for sampling and power, a real phased plan with parallel driver stages.
>
> **Bad** — the instrument planned as one `main()` loop with global variables "because it's just firmware". The plan will under-specify its own second feature.

### 1.1 The Performance Assessment — how important is performance?

Performance is a planning decision in the same sense as the mechanisms above, settled at the same time: a doc-2 activity (`base_tech_spec.md` §2), recorded in `project_understanding.md`, before the systems are designed. It answers one question in two halves — **how important is performance to this product, and if it is important, where does the headroom come from?**

**The importance is named in dimensions.** Planning states how important performance is by naming the dimensions the product actually cares about and how critical each one is: throughput (samples, messages, pixels per second), latency (stimulus to response), sustained load (flat out for hours without drift or backlog), startup time, power per operation (battery products), and deadline margin (§12). "Performance is critical" is not an assessment; "display response ≤ 100 ms, 1 kHz × 4-channel sustained sampling, everything else is 1 Hz" is. A product where performance does not matter states that too, with its reason — "nothing exceeds 1 Hz, the MCU is idle 99% of the time" — so the question is closed instead of left open.

**Where the headroom comes from — three levers, in escalating cost.** If performance matters, the assessment says to what extent and which levers carry the load:

| Lever | What it buys | What it costs |
|---|---|---|
| 1. System / architecture design | Batching, data reduction at the source, deferred and incremental processing, double buffering, keeping work off the hot path, update cadences that match the need | Design thinking — always spent first |
| 2. Internal hardware accelerators | Work the CPU never executes: DMA, FPU, DSP/SIMD, hardware CRC, crypto engines, 2D/chroma accelerators (ChromART-class), hardware JPEG/codecs, CORDIC, timer capture/PWM units, caches, external-memory controllers, a second core | Nothing per unit — the silicon is already on the die — but it constrains MCU selection |
| 3. External hardware offload | A part whose whole job is the load, so the CPU sleeps through it | BOM, board area, power, a driver, a catalog row |

- **Design first.** Most performance problems are solved at the architecture level before any silicon is invoked, and design levers compose with the other two: DMA (lever 2) only pays because the design double-buffers (lever 1). A design that needs lever 3 to meet a budget its architecture wastes is redesigned, not rescued.
- **Internal accelerators are free but committing.** If the design depends on an accelerator, three things follow: the assessment names it; the MCU must carry it (it becomes a requirement in the component audit and comparison, §4); and the work reaches it through the HAL (§14) — DMA and accelerator setup are config and HAL-interface concerns, exactly like clock trees and pin muxing, never register pokes in a system.
- **External hardware last, and with a name.** When design and on-die silicon cannot meet the budget — or when an external part is genuinely the cheaper or lower-power answer — planning names the offload part with its reason: a display controller with its own framebuffer and acceleration (the CPU stops pushing pixels), an external ADC/DAC or audio codec with its own FIFOs, an SDIO/USB/CAN/Ethernet controller, a motor-controller driver, a sensor hub that pre-filters, a hardware crypto element, an FPGA, an external DSP. Every offload part is a component like any other: it enters the hardware component catalog (§4) — role, interface, criticality, datasheet — and is driven by exactly one system through the HAL. Suggestions are cheap at planning time and expensive at a board re-spin; this assessment is where they belong.

The outcome is one block in `project_understanding.md`: the importance and its dimensions, the accelerators the design depends on, the external offload parts with their reasons, and the design measures that carry the rest. It pairs with §12: the assessment is the throughput and latency half of performance, §12's periods, deadlines, and priorities are the determinism half — both land in the understanding and both are checked at plan review.

> **Good** — "Latency: display response ≤ 100 ms. Sustained: 1 kHz × 4 channels, hours. Load carried by: DMA-driven ADC scan into a ring buffer (internal accelerator), decimation at the source (design), SPI display controller with its own framebuffer (external offload — catalog row, display system owns it). CPU duty ≤ 40%, verified at gate 3."
>
> **Bad** — "Performance: should be fast." No dimension, no lever, no budget — nothing in the plan can fail against it, so it will be discovered at bring-up.

## 2. Architectural Overview

The firmware image is organised on the same three axes as every architecture in this family — responsibility, communication, deployment — with one axis added: **hardware access**. A system owns one responsibility and a data contract; components on the board are reached only through base libraries; and each system's execution shape (which context runs its handlers, how urgent its work is) is a planning decision.

Three tiers of code, plus the silicon beneath:

```text
┌─────────────────────────────────────────────────────┐
│ USER FIRMWARE                                       │
│ (user-written entry point — app/main.{c,cpp})       │
│ Consumes ONLY the public contract                   │
│ Calls the app's start; owns the superloop start,    │
│ bare-metal scheduler start, or vendor app_main      │
│ Knows: the public contract                          │
│ Does NOT know: systems, bus, base libs, registers   │
├─────────────────────────────────────────────────────┤
│ APP API (PUBLIC SURFACE)                            │
│ the public contract + generated types re-export     │
├─────────────────────────────────────────────────────┤
│ APP IMPLEMENTATION (hidden)                         │
│ Boot order, static system instances, bus wiring,    │
│ initial commands; after startup, orchestrates       │
│ ONLY via the bus                                    │
├─────────────────────────────────────────────────────┤
│ SYSTEMS                                             │
│ sampling │ storage │ comms │ display │ power │ ...  │
│ Each an independent provider (base §4).             │
│ Knows: bus API, own config, own state, other        │
│ systems' shared types only                          │
│ Does NOT know: other systems' behavior, registers   │
├─────────────────────────────────────────────────────┤
│ BASE LIBRARIES (incl. the HAL — §14)                │
│ ws-hal-<family>-<lang> │ ws-bus-<lang> │ ...        │
│ The ONLY code that touches registers                │
│ Knows: nothing about systems or the app             │
├─────────────────────────────────────────────────────┤
│ SILICON SUPPORT MATERIAL                            │
│ CMSIS device headers, startup, linker scripts       │
│ (pinned in deps.json, linked from $WS_ROOT/ws-libs) │
├─────────────────────────────────────────────────────┤
│ HARDWARE                                            │
│ MCU + components (the catalog — §4)                 │
└─────────────────────────────────────────────────────┘
```

**Layer rules** (`base_tech_spec.md` §4's rules; the firmware rows only):

- The user entry point consumes only the public contract. Everything else is internal.
- Systems consume base-lib surfaces and other systems' **shared-type** surfaces — never another system's behavior, never a register, never a vendor header.
- Base libraries include nothing from systems or the app. The HAL includes only silicon support material (CMSIS device headers and the like).
- **Register access exists only inside `ws-hal-*` base libraries.** A raw memory-mapped register pointer to a peripheral outside the HAL is a defect, not a shortcut. This is the single rule that keeps a driver portable across MCU families and testable on the host (§16).
- A third-party library that talks to hardware is wrapped by exactly one system (`base_tech_spec.md` §4).

> **Good** — the sensor system drives its part through the HAL:
> ```text
> src/systems/sampling/sampling_system.c  →  <ws/hal/stm32f4/i2c.h>  →  I2C1 peripheral
> ```
>
> **Bad** — the sensor system pokes registers itself:
> ```c
> I2C1->CR1 |= I2C_CR1_PE;      // register access outside the HAL — forbidden
> ```

**Execution shapes.** There is no process boundary on a microcontroller; the deployment axis becomes the **execution axis**: where a system's handlers run. The stages a system can be designed for:

| Stage | Description | Bus transport |
|---|---|---|
| 1. Superloop segment | Handlers run in the main loop's dispatch turn | In-memory dispatch, static queues |
| 2. Task segment (RTOS) | Handlers run on the system's own task or a shared worker task | RTOS queue / direct-to-task notification |
| 3. Core segment | Handlers run on a second core (ESP32, RP2040-class parts) | Inter-core queue with serialized payloads |
| 4. Link segment | The system's peers live on another chip or host | UART/SPI/USB/network transport with serialized payloads |

Realizes `base_tech_spec.md` §4 (no forced end stage): a power-management system stays Stage 1 forever, a telemetry system may be Stage 4 from day one. The planning stage for each system declares its target; the code is identical across shapes and only the transport beneath its contract changes. Which of these shapes the project uses at all is a §1 adoption decision.

## 3. Core Principles — the Embedded Realization

Realizes `base_tech_spec.md` §4. The base's principles apply unchanged; this section states only where firmware changes the realization, and adds three principles the silicon forces:

- **Systems are independent providers** — realized as statically allocated instances (§7). A system owns its state, its config contract, and its data; it knows data, never another system's behavior.
- **Communication is bus-mediated** — realized with ISR-aware publishing and bounded static queues (§5). The lifecycle exception is unchanged (`base_tech_spec.md` §4): `initialize/start/stop` are called directly before the loop or scheduler starts and after it drains.
- **Errors are values** — realized without heap and without exceptions (§11; concrete form owned by the active `1b` language spec §6).
- **Deterministic memory.** No dynamic allocation in the message path, the driver path, or after initialization — by default none at all. Every buffer, queue, and system instance has a static size decided at planning time and recorded where the owning system's config lives. A task that wants a heap is an escalation, not an import of `malloc`.
- **Real-time discipline.** Every handler has a bounded execution time; every timed system has a period and a deadline recorded at planning; priorities are declared, never discovered in the field. Work that cannot finish inside its budget is offloaded or split — it is never "usually fine".
- **Hardware access discipline.** Registers are reached only through the HAL (§2); hardware configuration is reached only through config (§8); systems implement behavior, base libs implement access.

> **Good** — bounded, static, declared:
> ```text
> sampling_system: queue 8 messages × 32 B, overflow DropOldest,
>                  period 100 ms, deadline 20 ms, priority 3 (all in project_understanding.md)
> ```
>
> **Bad** — unbounded, dynamic, undeclared:
> ```c
> msg_t *m = malloc(sizeof *m);        // heap in the message path
> while (sampling_backlog) { ... }     // unbounded work in a handler
> ```

## 4. Components, Discovery & Datasheets

Firmware has a second inventory besides software: the **hardware**. A **component** is a physical part on the board — the MCU, a sensor, a display, a radio, a regulator, a connector-attached module. A **system** is software behavior. The link between them is fixed: every component is driven by exactly one system (or by a base lib when the capability is generic), and that system is built on the HAL, never on registers (§2). The component inventory and the system list must agree: a component with no owning system is an unplanned part, and a system with no component is a phantom.

**The component discovery process.** Hardware selection is a doc-2 activity (`base_tech_spec.md` §2's questioning rounds) with a fixed four-step funnel. The lead makes the final selection — extending `base_tech_spec.md` §2's stack-acceptance protocol and rationale carve-out to hardware selection, the requirement is an *accepted* component list, with recommendations and trade-offs recorded in `project_understanding.md` and the lead deciding:

1. **Inventory** — collect what the lead has selected so far, if anything: a draft BOM, parts on hand, a dev board already chosen, hard constraints (cost, size, power, supply, certifications). No selection yet is a valid starting state.
2. **Audit** — check every listed part against the project's needs: interface fit (which bus, which voltage), lifecycle and availability, package and assembly reality, documented errata, driver status (an existing base lib, a base lib to create, or raw register work in a HAL), and whether its datasheet and reference manual exist in usable form.
3. **Search and compare** — for each role, find the candidate parts that fit and **compare them against the current selection**: a comparison table (part, role, interface, key specs, driver status, availability, price, documentation quality) with the winner and the reasoning named. An audited part that survives comparison is confirmed; one that loses is replaced with the reason recorded.
4. **Fill gaps** — every role the product needs without a selected part gets a search pass and a **recommendation with reasoning** — at least one named candidate per role, never "some I2C temperature sensor". The lead decides; a rejected recommendation is recorded with its reason, exactly like a rejected stack choice.

**The hardware component catalog** is the outcome: a section of `project_understanding.md` with one row per component —

| Field | Meaning |
|---|---|
| Part number | Exact orderable part, not a family |
| Role | What the product needs it for |
| Interface | Bus/pins/voltage — the facts the HAL config will need |
| Criticality | Essential (product cannot boot or must fail loud) or Optional (degrade and report, §6) |
| Why chosen | The decision, with the alternatives it beat |
| Driver status | Existing base lib / base lib to create / inside a HAL lib |
| Documents | Filenames in the shared docs store (`$WS_ROOT/ws-docs/`, tracked by reference) |

**Component documents are the hardware ground truth and live in the shared docs store** (`$WS_ROOT/ws-docs/`, `base_tech_spec.md` §3): every component in the catalog carries its **datasheet**, and every MCU carries its **reference manual** (and errata sheet when one exists). Conventions: one document per file, named `<part>_<document>.pdf` (e.g. `BME280_datasheet.pdf`, `STM32F411_reference_manual.pdf`, `STM32F411_errata.pdf`), held in the shared store and **tracked by reference** from the project catalog — never copied into the project repository, which holds only project-specific documents (design notes, hazard analyses, as-built records). Agents and humans treat these documents — not memory, not a blog — as the authority for anything register-level, and only HAL-lib work (§14) is allowed to depend on register-level facts at all.

**Downloading the component documents is an early project task, not a lazy one.** As soon as the component catalog exists, every listed document is fetched into the shared docs store and the catalog rows are completed — later tasks then cite documents that already exist instead of stalling on retrieval.

**The pin/port map is a required artifact alongside the catalog.** One row per connection the design makes: component signal ↔ MCU port/pin ↔ peripheral instance and alternate function ↔ voltage level ↔ direction ↔ owning system ↔ the HAL config table it feeds (`k_<periph>_cfg`), plus a verify-status column. On-board fixed connections (display, debug probe, storage slot, radios) are listed too, so the map is the complete picture of the MCU's pin commitments. It is drafted at planning time, **verified against the board user manual and the MCU datasheet before the schematic is frozen**, and kept in the project's hardware wiring documents (`hardware/wiring/pin_map.md`), referenced from the component catalog. A pin that is not on the map is not allocated; a peripheral whose pins are not verified is not routed.

> **Good** — a filled gap with reasoning:
> ```text
> Role: temperature/humidity sensor (I2C, 3.3 V, ±0.2 °C)
> Recommendation: BME280 — parts on hand, datasheet complete, existing
>   ws-base-libs driver, deep-sleep 0.1 µA. Alternative compared: SHT40
>   (better accuracy, no driver on hand, 2× price). Lead decides.
> ```
>
> **Bad** — a gap left as prose: "add a temperature sensor later".
>
> **Bad** — a catalog row without documents: `Part: STM32F411 — Documents: (none)`. The reference manual is not optional; it is the contract the HAL is written against.

## 5. Communication Model in Firmware

Realizes `base_tech_spec.md` §5 — the vocabulary of events (broadcast, past-tense) and commands (directed, imperative), correlation, bounded history, and the dispatch shape is `base_tech_spec.md` §5's and is not restated. What firmware adds is everything that interrupts and fixed memory force:

- **Static message path.** Queues, message slots, and payloads are statically allocated at their planned sizes. A message is copied by value into a queue slot; no message ever points at memory that can die before handling. Payload types are the shared value types of §6 — fixed-width value records with no owning pointers (language realization: active `1b` spec §9).
- **ISR-aware publishing.** Publishing from an interrupt enqueues and defers — it never runs a handler in interrupt context. The deferred dispatch happens in the target system's context (superloop turn or task). From an ISR, the overflow policy is always `DropOldest` or `DropNewest` — **`Block` is illegal in interrupt context**.
- **Dispatch contexts are declared.** Each system declares where its handlers run (Stage 1–4, §2) and its queue depth, overflow policy, priority, and — for timed systems — period and deadline. These are the bus specifics `base_tech_spec.md` §5 defers to planning; they are recorded in `project_understanding.md`.
- **Handlers stay short and bounded** (`base_tech_spec.md` §5: handlers return promptly; long work is offloaded and completion announced as an event). On firmware "long" has a number: a handler that can exceed its system's deadline budget must offload to a worker context or be split.
- **Serialization by stage** (realizes `base_tech_spec.md` §5): payloads that stay inside the image (Stages 1–2) are plain value records, and the **in-image header** may carry static Flash string literals (`type`, `source`, `target`, `timestamp`, `correlation_id`, `expects_response`). Every payload that crosses a core or link boundary (Stages 3–4) must be serializable — fixed-width value fields only, no pointers, registered with the transport's schema so the far side can decode — and the Stage 3–4 **wire-link envelope** maps `type`, `source`, and `target` to fixed numeric IDs (or length-prefixed UTF-8) wrapped in explicit link framing (e.g., COBS + length + CRC-16/32); Flash string addresses are never transmitted across chips.

Good — ISR publishes and defers:

```text
ISR: on I2C transfer complete
  → read the 6-byte result into a static slot
  → bus_publish_from_isr(SampleReady{ slot_id })
  → return            // microseconds in the ISR; the handler runs later in the sampling system's context
```

Bad — ISR runs the pipeline:

```text
ISR: on I2C transfer complete
  → filter(sample) → threshold(sample) → display_update(sample)   // 30 ms in interrupt context
```

## 6. System Contract on the Target

Realizes `base_tech_spec.md` §6: synchronous lifecycle (`initialize` from its own config plus its user-override section, `start`, `stop`), identity, and health reporting; universal lifecycle error codes; per-system domain error codes in that system's shared-types surface. Firmware adds:

- **Hardware probing happens in `initialize()`.** A component that does not respond is a decision, not a crash: an **essential** component (catalog criticality) fails initialization — `InitFailed` with detail, startup aborts; an **optional** component degrades — the system starts, reports `Degraded` in health, and emits an event naming the missing part. Silence is never an option (`base_tech_spec.md` §7's fail-loud rule applied to hardware).
- **Static instances.** Systems are statically allocated and wired by the hidden app implementation (§7); there is no factory and no heap.
- **Health is observable on the device.** The app's aggregated status (§7) is surfaced somewhere real — a status LED pattern, the console, the host link — never only in a register a user cannot see.

The concrete surface — vtable/interface, lifecycle signatures, error types — is owned by the active `1b` language spec §7 (`embedded_c_tech_spec.md` §7 / `embedded_cpp20_tech_spec.md` §7).

Good — optional part degrades loudly:

```text
initialize(): BME280 does not ack on I2C1
  → catalog criticality: optional
  → start with sampling degraded; publish component.missing{part: BME280};
    health = Degraded("BME280 absent on I2C1")
```

Bad — the same failure is swallowed: `initialize()` returns OK, sampling reads zeros forever, no event, health says Healthy.

## 7. App Layer on the Target

Realizes `base_tech_spec.md` §6's app-layer split — public contract, generated types re-export, hidden implementation, user-written entry point — with the firmware boot sequence behind it. The physical spellings are owned by the active `1b` language spec §8 (`embedded_c_tech_spec.md` §8 / `embedded_cpp20_tech_spec.md` §8). The four artifacts and their roles are the base's; firmware changes only the entry point's shape:

- **Boot sequence** (the hidden implementation's startup): clock and board setup via a dedicated board-init contract (`ws_board_init()` / `ws::board::init()`, implemented in `boards/<board>/` as an isolated build target that owns boot-time HAL calls so the hidden app implementation stays board-agnostic and HAL-free) → base libs ready → create the bus → initialize systems in declared order passing each system's compiled-in Tier-1 `const` config struct pointer from `config/firmware/` plus its bounded Tier-2 NVM override slice (or empty/`NULL`; **any** non-OK/error return from `initialize()` or `start()` aborts boot — including any invalid or non-whitelisted config value per `base_tech_spec.md` §7; optional hardware absences degrade internally inside `initialize()` per §6 and return OK) → start systems → send initial commands → hand control to the superloop or scheduler. After that, the app orchestrates **only** through the bus (`base_tech_spec.md` §4).
- **The user entry point** (`app/main.{c,cpp}`) owns the last word and takes one of three shapes:
  1. **Superloop (`main`):** calls the public contract's start, then runs the superloop turn function.
  2. **Bare-metal RTOS (`main`, e.g. STM32 + native FreeRTOS):** calls the public contract's start, then starts the RTOS scheduler.
  3. **Vendor-managed RTOS (`app_main`, e.g. ESP-IDF):** the scheduler is already running before user code enters; `app_main()` calls the public contract's start and returns (or yields on an RTOS delay) without starting the scheduler.
  Adding a system never changes this file.
- **Shutdown** is the base's lifecycle exception realized: drain the loop, `stop()` each system in reverse initialization order, then reset or sleep. There is no Stop command on the bus (`base_tech_spec.md` §4: shutdown is lifecycle, not messaging).

Good — the user entry point stays a handful of lines (C illustration; exact spelling owned by the active `1b` language spec §8.3):

```c
// app/main.c — the user's file; includes only the public contract
#include <user_api.h>

int main(void) {
    ws_app_error_t err = ws_app_start();
    if (WS_FAILED(err)) { ws_app_panic(err.message ? err.message : "start failed"); }
    for (;;) { ws_app_step(); }          // superloop shape
}
```

Bad — the user entry point is the wiring diagram: it constructs systems, opens the bus, configures clocks, and pokes registers.

## 8. Configuration in Firmware

Realizes `base_tech_spec.md` §7 — three tiers, single-pointed ownership, fail-loud, field-level hot reload — mapped onto a device that may have no user and no file system:

| Tier | On the device | Owner | Can set |
|---|---|---|---|
| 0 — Code defaults | in the driver/system source | System developers | Baseline for every field |
| 1 — Firmware config | `config/firmware/` — a config file or macro definition list (below) | System developers | Every field in the owning system's schema |
| 2 — User overrides | only where a user surface exists: a display menu, a host link, a config file on a file system, a provisioned flash region | The product's user | Only fields the owning system has whitelisted |

- **Tier 1 mechanics follow size.** A peripheral or system with a small setup gets **one config file — or a macro definition list** — kept in `config/firmware/`; a complex or large setup may be **split** (one file per peripheral or per system). Per-board projects keep a board file beside them (`boards/<board>/`), selected at build time. Where macros are used, they populate the compiled-in `const` config structs (`k_<periph>_cfg`, §7) passed into `initialize()` rather than being read directly inside system implementations, so systems stay host-testable without recompiling. Whatever the shape, the rule is `base_tech_spec.md` §7's: the owning system owns the contract — fields, types, defaults, whitelist, restart markers — and is its only enforcer; the file is developer-owned and ships with the firmware.
- **Compile-time vs runtime fields are declared.** Fields baked into the image are `requires_restart` by definition — the restart is a reflash. Runtime-tier fields follow `base_tech_spec.md` §7's hot-reload rule (field-level diff, `config.changed`, `config.requires_restart` escalation) on whichever surface carries them.
- **Clock speeds and pin maps live in config only.** Users of a HAL never compute dividers or mux values (§14) — they state target frequencies and pin assignments in config; the HAL derives the registers.
- **No user surface, no Tier 2.** A product with a single button and no configuration omits Tier 2 entirely (realizing `base_tech_spec.md` §7 for a device with no user surface). What it may not omit is fail-loud: an invalid value anywhere is rejected and named.

Good — one small peripheral, one small config (C illustration; exact spelling owned by the language spec):

```c
// config/firmware/uart_cfg.h — macro definition list populating k_uart2_cfg
#define WS_CFG_UART2_BAUD        115200
#define WS_CFG_UART2_TX_PIN      WS_PIN_A2
#define WS_CFG_UART2_RX_PIN      WS_PIN_A3
```

Bad — configuration scattered through code: `UART2->BRR = 0x1D4C;` buried in a driver's init, unreachable by config, unauditable.

## 9. Graph Execution Model

Two scales, exactly as `base_tech_spec.md` §5's last rule frames them: only a system's internal pipeline is declarative; the cross-system shape **emerges** from subscriptions and is never configured.

### 9.1 System Orchestration Graph (Macro)

A physical stimulus traverses systems via bus messages. The topology is domain-specific; the shape is always: an entry point (an ISR, a timer, a host message) publishes an event, and downstream systems react.

```text
[Timer tick / I2C complete ISR]
        │  SampleReady
        ▼
┌───────────────┐   filtered.sample   ┌───────────────┐
│ Sampling Sys  │ ──────────────────▶ │ Storage Sys   │ ── writes record
└───────┬───────┘                     └───────────────┘
        │ threshold.exceeded          ┌───────────────┐
        └───────────────────────────▶ │ Display Sys   │ ── shows alert
                                      └───────────────┘
```

No system knows about the others; each subscribes to what it cares about.

### 9.2 Pipeline Graph (Micro)

Inside one system, processing may follow a small DAG — its shape lives in that system's config, the graph base library executes it, the system registers its nodes at init. On firmware the node set is static and bounded: nodes are registered at initialization, the topology is loaded once, and a pipeline that would need dynamic node creation is a §1 adoption question first.

```text
[Raw sample]
   → validate → convert → filter ─┬→ threshold → publish(alert)
                                  └→ accumulate → publish(sample)
```

Good — a reconfigurable pipeline behind a declarative micro-graph. Bad — the same pipeline "declaratively" spread across systems by configuring who calls whom: that is a configured macro topology, which `base_tech_spec.md` §5 forbids.

## 10. Policy Framework

Extends `base_tech_spec.md` §4 and §7's separation of behavior from configuration: a **policy is a small value answering a fixed question**, and one engine applies it; swapping a policy replaces the value, never the system's code. Systems own their policies; there is no global policy object. Firmware's policy dimensions cluster around the things devices actually vary:

| System | Policy | Question it answers | Good default |
|---|---|---|---|
| Sampling | Rate & averaging | How often to sample, how much to smooth | 1 Hz, 4-sample moving average |
| Sampling | Threshold | When a reading becomes an alert | ±2 σ from baseline |
| Power | Sleep strategy | When to sleep, what wakes the device | Sleep between samples; RTC + pin wake |
| Power | Duty cycling | When radios/peripherals are powered | Radio off except TX window |
| Comms | Retry & backoff | How to retry a failed send | 3 tries, exponential backoff, jitter |
| Storage | Flush cadence | When records hit non-volatile media | On record, or on 8-record batch |
| Storage | Wear policy | How to rotate flash regions | Ring over 4 sectors |
| Display | Brightness & timeout | How bright, when to blank | Auto-dim after 30 s |
| Watchdog | Feed policy | Who may feed, when | Only on full system liveness sweep |

The pattern is data-shaped at firmware altitude: a policy is a small immutable value held by the owning system and consulted at its decision points; swapping a policy replaces the value while the system's code stays unchanged. The concrete realization (`const`/`constexpr` designated initializers, const-table naming, and `const` function-pointer dispatch tables where a strategy needs behavior) belongs to the active `1b` language spec §2, §4 (`embedded_c_tech_spec.md` / `embedded_cpp20_tech_spec.md`).

> **Good** — `s_sampling.policy = &k_policy_fast;` replaces one const struct; the sampling system is untouched.
>
> **Bad** — the rate is hardcoded in the timer handler; changing it means editing and re-flashing the system's source.

## 11. Error Handling & Fault Policy

Realizes `base_tech_spec.md` §4 (errors are values, typed, with code plus optional message and source) and `base_tech_spec.md` §6 (per-system error-code catalogs). On firmware the realization is heap-free: message and source point at **static storage** (string literals in flash), the catalog lives in `project_understanding.md` alongside each system's code enum, and — as a deliberate firmware extension to `base_tech_spec.md` §4's three-field error value (so callers and fault handlers can route directly without allocating or inspecting secondary events) — every error value carries one of three fixed **severity** classes: **Recoverable** (retry or fallback), **Degraded** (continue with reduced capability, health reflects it), or **Fatal** (the system cannot continue).

What firmware adds is a **fault policy** for the things error values cannot express:

- **Assertions** catch impossible states in development; in production an assertion follows the fault policy, not a silent hang.
- **The fault policy is one route**: record what happened (a small crash record in a reserved flash region — fault site, reset reason, key registers), reach a **safe state** (outputs off, actuators parked, radio quiet), then reset via the watchdog. A device that wedges with a sensor heater on is worse than one that reboots.
- **Reset reasons and crash records are events.** At boot the app publishes `device.reset{reason}` and, when present, `device.fault{...}` — so a flaky field unit is diagnosable from its own logs.
- **The watchdog is a policy consumer** (§10), fed only by a full liveness sweep — never by a timer that would feed a dead system.

Good — the failure is a typed value with a route:

```text
ws_storage_error_t { code = WS_STORAGE_MEDIA_FULL,
                     severity = WS_SEVERITY_RECOVERABLE,
                     message = "record ring exhausted (config/firmware/storage_cfg.h)",
                     source = "storage_system.append" }
→ Recoverable: storage policy rotates a sector; on repeated failure, return a new
  error value with severity = WS_SEVERITY_DEGRADED + emit storage.full event
```

Bad — the failure is a hang: `while (!ready) {}` in an init path with no timeout, no error value, no watchdog.

## 12. Concurrency, the RTOS Decision & Real-Time Discipline

**The RTOS decision is a planning decision** (§1's trigger table), recorded in the understanding like every other mechanism. The decision shape:

- **No RTOS is the lean default.** A superloop with timer-driven turns is simpler, smaller, and easier to reason about; it is the right answer for a large share of firmware.
- **Adopt an RTOS when the trigger fires**: two or more concurrent deadlines that a cooperative loop cannot hold, drivers that block, or middleware (LVGL, a TCP/IP stack, FatFS with concurrent access) that assumes tasks and blocking calls.
- **When an RTOS is needed, FreeRTOS is the default.** A different RTOS is a legitimate choice — but only on the §13.2 override protocol: the requirement FreeRTOS fails to meet is stated, candidates are compared with trade-offs, one is recommended, and **the lead decides**. The chosen RTOS, its version pin, the reasoning, and the fact that it was the lead's call are recorded in `project_understanding.md`. The default is never silently replaced.

**Mapping the model to contexts** (realizes `base_tech_spec.md` §5's dispatch shape at firmware altitude):

| Concept | Superloop shape | RTOS shape |
|---|---|---|
| System's inbound queue | static ring buffer | RTOS queue or static ring buffer |
| System's dispatch context | its turn in the loop | its own task, or a shared worker task |
| Long work offloaded | a state machine across turns | a worker task; completion as an event |
| ISR entry | `publish_from_isr` → deferred turn | `publish_from_isr` → task notification |
| Lifecycle | before the loop starts / after it drains | before the scheduler starts (or inside `app_main` on vendor-managed RTOS) / after it stops |

**Real-time discipline** (`base_tech_spec.md` §13's "time is a test dimension" applied to design): every timed system declares period, deadline, and priority in the understanding; handler budgets are checked against them at plan review; priorities are assigned by deadline, not by taste; and a design that only meets its deadlines on average is redesigned, not tuned. When an RTOS is adopted, the HAL's monotonic timebase must live on a dedicated hardware timer (or explicit platform monotonic timer / tick hook) so it never collides with the RTOS's own tick interrupt. Stack and RAM budgets per context are declared alongside — the active `1b` language spec's build enforces what can be enforced (size reports, stack-usage analysis; §3).

## 13. Default Middleware & the Override Protocol

Firmware repeatedly needs the same three capabilities, and picking them per project is how a codebase fragments. The family therefore carries **defaults**:

| Capability | Default | Why it is the default |
|---|---|---|
| RTOS (when one is needed — §12) | **FreeRTOS** | Ubiquitous, permissive license, runs on every target family in scope, huge prior art |
| Graphics (when a display UI exists) | **LVGL** | Mature, widget-complete, C-native, MIT, well-documented, display-driver seam matches our HAL split |
| File system (when named files are needed) | **FatFS** | Small, battle-tested, C-native, works on raw block media our HAL exposes |
| Silicon support (STM32) | **CMSIS device headers + our `ws-hal-*`** | Register-level truth without vendor HAL lock-in |
| HAL | **`ws-hal-<family>-<language>` from `ws-base-libs`** (e.g. `ws-hal-stm32f7-embedded-c`) | Ours, uniform across families, per-peripheral headers (§14), language-suffixed per `base_tech_spec.md` §8 |
| Flash/debug tooling | whatever the provider workspace pins (§15) | Tooling is environment, not code — it is pinned in the workspace |

Two hard rules on top of the table:

**13.1 No vendor HAL (and radio/SoC SDK quarantine).**
- **Bare-metal register-documented MCUs (e.g. STM32):** The project consumes **CMSIS headers** (core + device headers, startup, and the register definitions they carry) and nothing else from the vendor. ST's HAL, LL, or anyone else's HAL/framework is not consumed — the only HALs this family uses are the ones created in the `ws-base-libs` organisation (§14).
- **Radio/SoC platforms with mandatory bundled SDKs (e.g. ESP-IDF, nRF Connect SDK):** Where wireless stacks (Wi-Fi, BLE, lwIP) or closed binary blobs ship only inside a vendor SDK and standalone register-level control is not viable, the vendor SDK is **quarantined** — peripheral SDK drivers live strictly inside `ws-hal-<family>-<language>` (behind the host-testable `WS_HAL_USE_FAKE` seam), and radio/network stacks live inside a dedicated base lib or the single owning comms system (§2), paired with a recorded per-target heap exception under D9 in `project_understanding.md`. The architectural boundary stays intact: systems never scatter vendor SDK calls across the codebase.

**13.2 The override protocol.** A default is a starting position with force behind it: it is replaced only deliberately, never by drift. Extending `base_tech_spec.md` §2's stack-acceptance rationale exception, every middleware override records its decision and trade-offs in `project_understanding.md`:

1. State the concrete requirement the default fails to meet (not "we prefer X").
2. Name the candidates and their trade-offs, including keeping the default and paying its cost.
3. Recommend one.
4. **The lead decides.** An override chosen against the recommendation is valid; an unrecorded one is not.
5. Record it in `project_understanding.md`: chosen library, pinned version, the requirement, the trade-offs, and who decided.

> **Good** — "LVGL does not meet our requirement: the display is a 128×64 monochrome segment part with 2 KB of RAM for its buffer. Candidates: LVGL with a stripped config (still 30 KB flash, full redraw model), u8g2 (2 KB RAM, monochrome-native), raw driver (least flash, all UI code ours). Recommend u8g2. Lead decides."
>
> **Bad** — "we used a different graphics library because the lead saw it once" — no requirement, no comparison, no record.

## 14. The Embedded Base Library (HAL) & Dependency Strategy

Realizes `base_tech_spec.md` §8 (decision tree, workshop → publish → consume, one authoritative manifest per dependency, language-suffixed naming, the two mandatory live GitHub org inventory checkpoints, and phase-gate lifecycle reviews) for the embedded case. The HAL is a base library like any other — general-purpose, project-free, consumed exactly like a third-party lib — with one addition to the family's lib inventory: **one HAL lib per device family and language**, named `ws-hal-<family>-<language>` (e.g. `ws-hal-stm32f4-embedded-c`, `ws-hal-stm32f7-embedded-c`, `ws-hal-stm32h7-embedded-c`, `ws-hal-esp32-embedded-c`; referred to generically as `ws-hal-*`).

**Two mandatory live GitHub org inventory checkpoints (`base_tech_spec.md` §8):**

1. **Once during project planning** — before `project_understanding.md` or `project_plan.md` schedules any base-lib, HAL, workspace, or sandbox creation, scan **both** `$WS_ROOT/{ws-libs,ws-workspaces,ws-sandboxes}` **and** the live GitHub organisations (`gh repo list ws-base-libs`, `ws-workspaces`, and `ws-sandboxes` when a companion/host surface may adopt a browser sandbox), matching by **capability and language** across both `<language>`-suffixed (`ws-<name>-<language>`, `ws-hal-<family>-<language>`) and legacy un-suffixed repos (so legacy un-suffixed repos in another language are never mistaken for firmware libraries). Record the reuse / extend / create inventory in `docs/spec_selection.md` and ratify it in `docs/project_understanding.md`.
2. **Before creating any base or HAL library mid-project** — re-run the `$WS_ROOT` + GitHub org scan, audit any existing sibling or legacy repo, present the reuse / extend / create recommendation, and obtain **explicit lead sign-off** before creating a standalone workshop copy or requesting a new repository.

**Use existing base libs when they exist, extend them upstream when they are close, and create them only when nothing suitable exists** — never fork around them.

**Lifecycle reviews (`base_tech_spec.md` §8).** Run at **every phase gate** (and before any release): verify pin hygiene across `deps.json` (and any indexed native manifests), audit the unmerged branch-ref register in `project_understanding.md`, confirm continued justification for each base/HAL lib, and confirm no orphaned standalone workshop clones remain.

**Shape of a HAL lib** (the permanent layout is owned by the active `1b` language spec §11):

- **Per-peripheral headers, not one mega-header.** Each peripheral is its own public header — `<ws/hal/stm32f4/gpio.h>`, `i2c.h`, `uart.h`, `adc.h`, `timer.h`, `rcc.h`, `flash.h` — so a project includes only what its board uses. A header **includes its own dependency headers**: `i2c.h` pulls in `rcc.h` (clock enable) and `gpio.h` (pin setup) internally, because that is what using I2C requires. The user never does setup before use; the header's implementation does.
- **The user surface is config → init → interface.** The user configures the peripheral (in the config file or macro list, §8), calls init, and calls the interface — read/write, enable/disable, start/stop, callbacks. The user never touches registers and never computes clock speeds: **clock trees, dividers, and pin muxing are config inputs** (target frequency, pin assignment) that the HAL derives.
- **Well-defined docs are part of the lib, not a follow-up.** Every HAL and base lib carries: a README (purpose, quick start, full config reference with every field and default), per-header API documentation, an examples directory with one small working example per peripheral, and a quirks/errata section naming the hardware surprises the lib absorbs. A lib without docs is not promotable (promotion gate in this spec and the language spec).
- **Host-testable seam.** The HAL's headers define the access shape systems use; the same shape is implementable by a host-side fake, so systems built on the HAL are unit-testable on the host (§16). This is why the interface is behavioral (init/read/write), not register-shaped.

**Silicon support material** (CMSIS device headers, startup code, linker scripts) is **dependency material**: pinned in `deps.json`, materialised into `$WS_ROOT/ws-libs/` by `$WS_ROOT/ws-tools/sync`, and linked by the build like every other dependency (`base_tech_spec.md` §3, §8) — never copied or vendored ad hoc into the project tree. It is consumed only by `ws-hal-*` libs and board startup wiring. Where a multi-language firmware product also carries companion managed-ecosystem surfaces (such as a web UI or host tools), those surfaces keep their own native lockfile-backed manifests with `$WS_ROOT/ws-cache/`, indexed via root `deps.json` without duplicating pins (`base_tech_spec.md` §8).

Good — a peripheral used through the HAL (C illustration; exact spelling owned by the language spec):

```c
// user code — config already declared in config/firmware/i2c_cfg.h
ws_i2c_t i2c;
if (!WS_OK(ws_i2c_init(&i2c, &k_i2c1_cfg))) { return ...; }     // clocks + pins handled inside
ws_i2c_error_t err = ws_i2c_read(&i2c, 0x76, reg, buf, 6);       // interface: read/write
```

Bad — the same task done around the HAL:

```c
RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;         // register + clock outside the HAL
I2C1->TIMINGR = 0x20404C74;                 // magic divider computed by hand
GPIOA->MODER = (GPIOA->MODER & ~0xF0) | 0xA0;   // pin mux by hand
```

## 15. Embedded Workspaces

Building, flashing, and debugging firmware is environment work, and environment drift is how "it builds on my machine" reaches hardware. The family keeps it in one namespace: the **`ws-workspaces` organisation** — one repository per containerized workspace, whether embedded (one per MCU provider: `stm32`, `esp32`, `nrf52`, …) or non-embedded (language/stack workspaces like `cpp23`, `web-ts-vite`, …), cloned 1:1 into `$WS_ROOT/ws-workspaces/<workspace>/`. During planning, check both `$WS_ROOT/ws-workspaces/` and `gh repo list ws-workspaces` before authoring any new workspace container (`base_tech_spec.md` §8). An embedded workspace is the complete, containerized environment for its provider's devices: toolchain, flashing and debug tooling, probe configuration, and monitoring.

**What a workspace is:**

- **One repo per provider, in the `ws-workspaces` organisation.** A project records which workspace it uses (`ws-workspaces/stm32`, `ws-workspaces/esp32`, …) in `project_understanding.md`; two projects on the same provider share one workspace and pin its version independently of every other workspace.
- **Runs inside a Docker container.** The toolchain pin, the flash tools, and the debug server live in the image; the same image serves a developer laptop and CI. The workspace image name and tag are pinned in the workspace repo, and the project's canonical command set (the active `1b` language spec §3) invokes everything through it.
- **Builds, flashes, and debugs.** The workspace carries the build entry points, the flash/verify flow, and the debug configuration (probe setup, GDB server, openocd/pyOCD/probe-rs config as the provider needs — tooling is environment and may be vendor or open tooling; what it may not be is unpinned).
- **Good monitoring features are part of the definition, not a bonus.** At minimum: console streaming (UART/RTT/semihosting) with capture to file, live watch of declared variables, flash-and-verify with a result report, per-build size and RAM reports, reset-reason and hard-fault capture, and a single `monitor` entry point that aggregates what a debugging session needs. If a project's user test requires seeing device behavior, the workspace is where the seeing happens (§16's gate 4).
- **Hardware attachment is declared.** Which probe, which device, which serial endpoints — recorded in the workspace config and echoed in the understanding, so an agent or a human knows what "flash" means before running it.
- **It sees the shared root.** The container mounts or syncs `$WS_ROOT` (`base_tech_spec.md` §3), so the project's pinned libs and shared tools sit exactly where every agent and developer expects them — no per-project downloads.

Workspaces follow the base's repository discipline (`base_tech_spec.md` §3: one home per repo type — apps, `ws-base-libs`, `ws-sandboxes`, and `ws-workspaces`); the adopted workspace repo and tag are recorded in the project's understanding. Workspaces are never a build dependency of firmware code: the firmware's build is defined by the repo's own build files; the workspace only provides the environment they run in.

> **Good** — one command surface, one environment:
> ```text
> scripts/build.sh target-debug  # runs in the stm32 workspace container
> scripts/test.sh host-debug     # host CTest suite against fake HAL
> scripts/flash.sh               # flashes + verifies + reports
> scripts/monitor.sh             # console stream + reset-reason + size summary
> ```
>
> **Bad** — every developer installs `arm-none-eabi-gcc` at whatever version, flashes with whatever tool is installed, and CI is a third environment again.

### 15.1 The Debug & Observability Tool (Web)

The workspace's monitoring surface (above) is completed by one shared tool: a **web-based debug and observability UI** for the device — accessible, interactive, and deep. It starts as a high-level architecture and is pulled and configured per project for its specific MCU and libraries; it extends the probe tooling that already exists (flashing and GDB-class debugging) with the detail those tools do not put in one place. **Its behavioral requirements are stated language-agnostically below, separate from the pinned accepted stack**; when it is built it is its own project with its own set (base + its language spec(s) + its matched architecture specs). The stack itself is pinned below as the accepted stack — a lead decision, replaceable only through the §13.2 override protocol.

- **The accepted stack (pinned).** Backend / translate layer: **C++** — the layer that speaks to the debug transport, register maps, and awareness adapters (GDB-class debug, CMSIS-class register maps, FreeRTOS, LVGL). Web frontend: **TypeScript + Vite + Tailwind**. Chosen for performance and a secure, standard web toolchain. The tool project's set carries `cpp23_tech_spec.md` and `typescript_tech_spec.md` alongside `system_architecture_spec.md` and `web_ui_tech_spec.md`; no project re-litigates this stack, and any replacement follows the §13.2 override protocol — requirement, candidates, recommendation, lead decides.

**One web surface over two providers** — the target and the simulation (§16.1) — so the tool works with or without hardware attached:

| Surface | Content | Source |
|---|---|---|
| Logs | Console/RTT/UART streams, reset reasons, crash records (§11) | device streams; sim harness |
| Registers | Peripheral register trees, decoded fields | device register maps (SVD-class) |
| Memory | Region reads/writes, symbols, watch expressions | debug transport |
| Control | Flash/verify, reset, run/halt, breakpoints | the probe tooling beneath |
| Internals | RTOS task/queue state, graphics object tree, system health and config (§6) | awareness adapters |

- **The translate layer is the tool's spine.** A backend layer speaks to whatever holds the truth — a debug transport (GDB-remote-class), device register maps, and library-awareness adapters (RTOS, graphics stack) — and the web frontend speaks to that layer over one API. The UI and agents consume the same schema: what a human sees in the browser is what an agent reads as data.
- **Feature awareness follows the shared-lib discipline** (`base_tech_spec.md` §8, `$WS_ROOT`): for every capability — debug bridge, register-map engine, RTOS awareness, graphics awareness, log streams — use the shared lib when it exists; extend it when it lacks features (branch, test, offer upstream); create and publish it when nothing exists. Never fork around a shared lib, never keep a private copy.
- **Access levels are declared, and the default is the safe one:**

| Level | Meaning | Rule |
|---|---|---|
| Localhost | Bound to the machine it runs on | The default |
| Tunnel | Reachable through an SSH tunnel or reverse proxy — remote but not exposed | The normal remote mode |
| Authenticated | Bound beyond the machine behind token authentication | Only when the project declares it; never without auth |

A register-and-memory UI is **full device control**: any binding beyond localhost is an authenticated, recorded decision in the understanding — never a convenience.
- **Per-project configuration is a device pack**: the MCU's register map, the probe/flash setup, the awareness adapters the project uses, and its access level — recorded in the understanding and carried with the workspace config (§15).

> **Good** — "Debug tool: access = tunnel (lab host, SSH); register map = STM32F411; awareness = FreeRTOS, LVGL; simulation provider enabled, so the UI runs against the host simulation before hardware exists."
>
> **Bad** — "Debug tool exposed on `0.0.0.0` with no auth because the demo needed it" — a device-control endpoint on the open network.

## 16. Testing & Verification

Realizes `base_tech_spec.md` §13 (standalone-testable systems, standalone base libs, time as a test dimension, CI/on-target split, hazardous-energy safety cases, phase-scoped gate-4 cadence). The firmware specifics are about the seam that makes host testing possible:

- **Host tests are the default CI tier.** Systems are compiled for the host against the HAL's interface with a **fake HAL** behind it (§14) — simulated peripherals, injected interrupts, controllable time. Every system is testable standalone against an in-process bus with peers simulated (`base_tech_spec.md` §13); CI runs this host/fake-HAL tier automatically with zero hardware dependency.
- **On-target tests are the second tier.** A small on-target suite (boot smoke, peripheral bring-up against real hardware, timing budgets) runs wherever a device is attached — the workspace's hardware-in-the-loop setup (§15). On-target tests verify what fakes cannot: real clocks, real errata, real timing.
- **Integration, phase-scoped user tests, and phase gates.** Gate 3 (integration) runs the assembled image against the real board or the HIL rig; gate 4 (user testing) is the user running the stage or phase's checklist **on the device** — the LED does the thing, the display shows the thing, the host receives the thing (`base_tech_spec.md` §9's four gates unchanged). **Testing cadence is phase-scoped (`base_tech_spec.md` §13):** the gate-4 checklist accumulates across the phase so regressions surface where they occur. A phase gate passes when constituent tasks have closed gates 1–2, constituent stages have closed their stage gates, the phase's library lifecycle review has run (§14, `base_tech_spec.md` §8), the phase's outcome has been demonstrated to and signed off by the lead on hardware, and the closing commit is tagged (`base_tech_spec.md` §9).
- **Time is a test dimension** (`base_tech_spec.md` §13): every wait and test has a timeout, every timing budget has recorded headroom, and the fake-HAL clock is steerable so time-dependent behavior is tested deterministically.
- **Size and stack are gate-1 facts** where the project sets budgets: the build reports flash/RAM/stack usage and gate 1 fails on a budget breach (active `1b` language spec §3).
- **Hazardous energy (`base_tech_spec.md` §13).** Projects with custom hardware that stores or delivers hazardous energy also carry a hardware safety case and energising gates (`hardware_tech_spec.md`); projects controlling hazardous energy solely through unmodified off-the-shelf hardware record their hazard mitigations and fail-safe rules in `project_understanding.md`.

### 16.1 Host-First Simulation — Port Last

**The rule.** Every system design except the very simple or small is **simulated on a host machine (PC) and validated there before it is ported to the target architecture**; porting is the last step of the design, not the first, and the board meets a design that already runs. **Graphics is always simulated first** — at any product size, a display UI is built, seen, and revised on the host; it is never first seen on a small panel through a debugger.

**Planning owns the scope.** The understanding records the simulation scope: which system designs are simulated on the host before porting, and which are accepted exceptions with their reason (a two-LED superloop is an exception; the display-bearing instrument around it is not). Which simulators the project wraps is recorded alongside — the method itself is fixed below.

**The method — existing simulators, wrapped; never built.** The approach is a hybrid, and simulator cores are always existing tools wrapped by us, never forks and never homegrown cores:

- **Systems and logic** are simulated against the fake HAL (above) — the default simulation for behavior.
- **Graphics is simulated with the real UI stack's host simulator** — the family default is LVGL's PC simulator (§13) — so the shipping UI code is what runs on the host; a throwaway mock of the UI is not the simulation.
- **Firmware images** (driver bring-up, ISRs, register-level behavior) are simulated on an existing MCU emulator (Renode / QEMU class) where its coverage fits the part; a peripheral gap is filled with a register-model base lib (§14's discipline) only where the gap actually bites.

**Every simulator is wrapped for agents and humans.** The family's own investment is a thin **sim harness** around each simulator: a fixed channel schema — log stream, telemetry/state dumps, on-demand frame capture (images), input injection, and deterministic controls (pause / step / inject / steer time). Agents consume these channels as artifacts — text, JSON, frames on demand — because "an agent can use and see it" means artifacts on request, never pixels watched live. The same channels feed the human web view (§15.1), so simulation runs **headless on the host by default** — server-side for agents and remote viewing — and windowed locally when a human drives it directly.

**The seam is already there.** Host tests (above) and host-first simulation share the same host-side seam — the behavioral interface the HAL exposes (§14). What the simulation cannot carry is equally fixed: real timing, real errata, and power are verified on-target (the second tier above), never inferred from the host.

## 17. Agent Workflow

Realizes `base_tech_spec.md` §11 (the main agent plans and reviews; sub-agents execute self-contained briefs; the main agent never writes project code). When agents build firmware, `docs/agent_workflow.md` is created (`base_tech_spec.md` §1 doc 6) and this section's minimums are its floor:

- **Reading order before any code change** for the main agent: the assembled spec set (`docs/base_tech_spec.md` → active `1b` language spec(s) such as `docs/embedded_c_tech_spec.md` or `docs/embedded_cpp20_tech_spec.md` → `docs/embedded_system_spec.md` + matched peer specs such as `docs/hardware_tech_spec.md`) → `docs/project_understanding.md` → `docs/project_plan.md` (the task) → `docs/testing_spec.md`. Sub-agents read none of these — they receive a self-contained brief (`base_tech_spec.md` §9).
- **Dependencies**: read the authoritative manifest first (`deps.json` for C/C++ firmware; native lockfile-backed manifests for any companion managed-ecosystem surfaces — `base_tech_spec.md` §8). No ad-hoc dependency, no vendored source drop, no editing synced checkouts under `$WS_ROOT/ws-libs/` (modify base libs via the standalone workshop flow, `base_tech_spec.md` §8).
- **Hardware truth**: the shared docs store (§4) is the authority for register-level facts, and register-level work happens only inside `ws-hal-*` libs (§2). A task that needs a register fact names the document in its brief.
- **Environment discipline**: build, flash, and debug only through the project's workspace (§15) — the canonical command set, inside its container. An agent never installs toolchains ad hoc.
- **Hardware escalation**: flashing, on-target debugging, and HIL runs require an attached device. An agent without hardware produces the artifact, runs every host-side gate, and escalates the on-target step to whoever holds the board — it never claims an untested flash.
- **Scope and verification**: a change stays within one layer unless the brief says otherwise; the brief's minimum tests pass before handoff (`base_tech_spec.md` §9's gates); version control is centralised per `base_tech_spec.md` §10.

Everything agent-specific lives in `docs/agent_workflow.md`, everything git-specific in `docs/git_workflow.md` (`base_tech_spec.md` §10).

## 18. Good vs Bad — Embedded Reference

**Architecture & Hardware**

| Good | Bad |
|---|---|
| Registers only inside `ws-hal-*` libs | `volatile` register pokes scattered through systems |
| Each component driven by exactly one system | Three systems bit-banging the same I2C bus |
| Component catalog links part → system → datasheet | A BOM in someone's head and a "sensor driver" with no part number |
| Datasheet + reference manual in `$WS_ROOT/ws-docs/`, tracked by reference | Register values from memory or from a forum post |
| Essential vs optional criticality per component | Every missing part is either a crash or a shrug |
| HAL header includes its own dependencies (rcc, gpio) | User must init clocks and pins before every driver call |
| Clock/pin values from config; HAL derives registers | Hand-computed dividers and mux magic numbers in code |

**Concurrency & Real-Time**

| Good | Bad |
|---|---|
| Superloop until the RTOS trigger fires | FreeRTOS on a blinking-LED project |
| FreeRTOS as the default RTOS; overrides recorded with lead decision | New RTOS per developer preference |
| ISR: capture + `publish_from_isr` + return | ISR runs filters, display updates, storage writes |
| Per-system queue depth, overflow, priority declared at planning | Queues sized by accident; overflow policy by folklore |
| Bounded handlers, budgets checked against deadlines | "Usually fast enough" handlers next to hard deadlines |
| Static allocation; sizes planned and recorded | `malloc` in the message path |

**Performance & Simulation**

| Good | Bad |
|---|---|
| Performance importance named in dimensions at planning | "It should be fast" — no dimension, no budget |
| Load carried by design first, then on-die accelerators, then external offload | External chips bought to rescue an architectural problem |
| Accelerator dependencies constrain the MCU selection (§4) | A DMA-dependent design on a part that cannot feed it |
| Offload parts are catalog rows with datasheets and one owning system | A display controller no system owns and no datasheet covers |
| Non-trivial designs simulated on the host before porting | The board is the first place the design ever ran |
| Graphics always simulated first | The UI is first seen on the device through a debugger |
| Existing simulators wrapped by the sim harness (agent artifacts: logs, frames, state) | Forking or building a simulator core; a sim that runs only as one person's window |
| Debug UI on a declared access level — localhost default, auth before exposure | A device-control UI bound to the network unauthenticated |

**Configuration & Policies**

| Good | Bad |
|---|---|
| Small peripheral → one config file or macro list | One config file for the whole product with 200 fields |
| Large subsystem → split config, one owner each | Config fields duplicated across two systems |
| Fail loud: invalid or non-whitelisted value rejected and named | A setting that is silently ignored |
| Policy is data; swap replaces a value | Behavior variation hardcoded in handlers |

**Tooling & Process**

| Good | Bad |
|---|---|
| One provider workspace, containerized, pinned | Per-developer toolchains; CI is a third environment |
| Monitoring (console, watch, size, reset-reason) as workspace surface | Debugging by guessing; no way to see a field unit's last words |
| Host tests against a fake HAL; on-target for real errata | Every test needs a board on the desk |
| Mechanism adoption table in the understanding | Architecture copied wholesale regardless of project size |
| Override protocol: requirement, candidates, recommendation, lead decides | Silent default swaps |

---

## Amendments

| What broke | Why | Rule | Where |
|---|---|---|---|
| *(None recorded yet — failure-mode-first entries land here per `base_tech_spec.md` §14.)* | — | — | — |

## Change Log

| Change | Where |
|---|---|
| Initial version (pre-author draft for lead review) — embedded architecture layer: planning relevance & complexity calibration (§1), hardware axis with component discovery and `docs/datasheets/` (§4), firmware communication with ISR rules (§5), execution stages (§2), boot/app shape (§7), firmware config tiers (§8), graph models (§9), policy dimensions (§10), fault policy (§11), RTOS decision & real-time discipline (§12), middleware defaults + override protocol and the no-vendor-HAL rule (§13), per-family HAL base libs with per-peripheral headers (§14), embedded workspaces (§15), host/on-target testing (§16), agent workflow minimums (§17) | all |
| Lead review additions: the performance assessment is a planning decision (§1.1) — importance named in dimensions; load carried by system/architecture design first, then internal hardware accelerators (constraining MCU selection), then named external offload parts (component-catalog rows); host-first simulation rule (§16.1) — non-trivial system designs are simulated on a host before porting and graphics is always simulated first | §0 checklist, §1.1, §16.1, §18 |
| Lead decisions recorded: simulation method fixed as a hybrid — existing simulators (fake HAL, real-UI-stack host simulator, MCU emulators) wrapped by a required sim harness for agent/human access (§16.1); web debug & observability tool specified language-agnostically (§15.1) — translate layer + web frontend over two providers, shared-lib feature flow, declared access levels (localhost / tunnel / authenticated), accepted stack pinned (C++ translate layer; TypeScript + Vite + Tailwind web frontend); workspaces see `$WS_ROOT` (base §3) | §0 checklist, §15, §15.1, §16.1, §18 |
| Component documents moved to the shared docs store (`$WS_ROOT/ws-docs/`, base §3) — tracked by reference from the project catalog, never copied into the project repo; only project-specific documents stay in the project | §4 |
| Component-document download becomes an early project task (not lazy retrieval); the pin/port map (`hardware/wiring/pin_map.md`) is a required artifact alongside the catalog — drafted at planning, verified against board manual + MCU datasheet before the schematic is frozen | §4 |
| Spec-audit cleanup: removed dangling `system_architecture_spec.md` fallback authority (B2 — firmware sets are now self-contained); swept stale `docs/datasheets/` leftovers (§0, §18); fixed broken `base §8` → `base §7` references (§8, §10); aligned HAL/base-lib naming (`ws-hal-<family>-<language>`) and `$WS_ROOT/ws-libs/` linking with base §3/§8 (§2, §13, §14); clarified boot-time board-init HAL seam (§7); added RTOS tick vs HAL timebase non-collision rule (§12); added Amendments section per base §14 | preamble, §0, §2, §7, §8, §10, §11, §12, §13, §14, §18, Amendments |
| Lead decision: workspaces move from a single monorepo to the `ws-workspaces` GitHub organisation (one repo per workspace, e.g. `ws-workspaces/stm32`, cloned 1:1 into `$WS_ROOT/ws-workspaces/<workspace>/`) | §15 |
| Reconciled with `base_tech_spec.md` and `embedded_c_tech_spec.md` (all section numbers §0–§18 preserved): added peer `1c` `hardware_tech_spec.md` row and named `docs/spec_selection.md` in §0; aligned §1, §14, and §17 with one-authoritative-manifest-per-dependency (multi-language `native_manifests` + `$WS_ROOT/ws-cache/` coexistence) and spelled out `$WS_ROOT/ws-tools/sync`; added the two mandatory live GitHub org inventory checkpoints (`$WS_ROOT` + `gh repo list`, matching by capability and language across suffixed and legacy repos, with mid-project lead sign-off) in §14 and `ws-workspaces` planning scan in §15; fixed §7 `ws_app_start()` / compiled-in Tier-1 `const` config pointer mismatch against `embedded_c_tech_spec.md` §7/§8.3 and updated §15 preset examples (`target-debug` / `host-debug`); added `target` and `expects_response` (for commands) to §5 wire headers; added hazardous-energy safety-case / off-the-shelf fail-safe rules, explicit CI host/fake-HAL tier, phase-scoped gate-4 cadence, and phase-gate pass criteria to §16; updated §17 reading order to the full assembled spec set; tied §4/§13.2 decision rationale explicitly to `base_tech_spec.md` §2's stack-acceptance carve-out, softened §15.1's wording contradiction while preserving the pinned stack, fixed §10 `embedded_c_tech_spec.md` ref (`§2, §4`) and §8 `(below)` typo | §0, §1, §4, §5, §7, §8, §10, §13.2, §14–§17 |
| Cross-spec alignment pass: clarified §7 boot-abort wording (`InitFailed` including any invalid/non-whitelisted config value vs. optional hardware degradation); clarified §8 that macro lists populate `k_<periph>_cfg` `const` structs; declared §11 `severity` explicitly as a deliberate firmware extension to `base_tech_spec.md` §4; added phase-gate library lifecycle reviews to §14 and §16 and scoped `ws-sandboxes` scan in §14; added `system_architecture_spec.md` to §15.1's Web Debug Tool spec set | §7, §8, §11, §14, §15.1, §16 |
| Reconciled with `embedded_cpp20_tech_spec.md` review: added `embedded_cpp20_tech_spec.md` as peer `1b` firmware language spec and added active-`1b` mapping note in §0; split §5 headers into Stages 1–2 in-image vs. Stages 3–4 wire-link framing; added vendor-managed RTOS (`app_main`) as the third entry-point shape and tightened non-OK boot-abort wording in §7; amended §13.1 to distinguish bare-metal MCUs (CMSIS only) from radio/SoC platforms with mandatory bundled SDKs (ESP-IDF quarantine + per-target D9 heap exception) | Preamble, §0, §2, §5, §6, §7, §10, §12, §13.1, §15, §16, §17 |