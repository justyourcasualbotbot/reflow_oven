# hardware_tech_spec.md — Technical Specification (Hardware Design)

This document specifies how **hardware** for projects in this family is designed, documented, reviewed, and verified: the electrical/electronic design lifecycle — schematics, layout, wiring, bills of materials — and the safety discipline that governs anything that can store or deliver hazardous energy. It is an **architecture-class specification of the hardware layer**: it shapes the design work and its artifacts the way the software tech specs shape software (for example `embedded_system_spec.md` in a firmware project), and it binds to no language spec. It is read **alongside** `base_tech_spec.md` and whatever software tech specs the project carries — never instead of them. A project with firmware still carries its firmware specs; this document governs the circuit they run against.

This document is **domain-free and component agnostic**. It mandates artifacts, analyses, gates, and disciplines — never a specific part, vendor, circuit topology, or product. It is also tool-agnostic: it names capabilities its artifacts must have (versionable sources, reviewable diffs, a generated BOM), never a specific ECAD suite; where a concrete tool matters to a decision, the section lists candidate options with selection criteria and a **recommended default** — a starting position for the planning conversation, not a mandate.

**Applicability.** It applies only when a project includes custom hardware — electrical or electronic design work performed as part of the project, whether the result is a PCB, a perfboard/wiring assembly, or a modification to an existing appliance. When a project's hardware is entirely pre-built and requires no design artifacts (an off-the-shelf board used as-is), this document is ignored in its entirety.

The safety model is **hazard-class based**: every piece of custom hardware is classified by the energy it can deliver or store (e.g. SELV, stored-energy, mains), and the class escalates the required artifacts — hazard analysis and mitigations, fail-safe design rules, qualified review before energising. Mains-voltage work carries the full burden of the top class. The class scale itself is not waivable per project; only the depth of the escalated artifacts is a per-project choice.

Per-project answers flow in one direction: universal defaults are stated here (artifact set, `hardware/` directory home, hazard classes, review gates), decision points are marked explicitly (ECAD tooling, verification instruments, layout deviations), and their answers are recorded in `docs/project_understanding.md`, where the plan turns them into tasks. Hardware verification gates sit beside design stages the way the base's four gates sit beside tasks: nothing is energised before its hazard class's review gate has passed.

One boundary sentence closes the set: **the software specs govern the code; this spec governs the circuit and its artifacts** — and where the boundary blurs (firmware-controlled safety interlocks), the hazard analysis names the owner on both sides.

## 0. Document Map — How This Doc Joins the Set

This spec joins doc 1 at the **architecture layer (hardware)**: language-unbound, sitting directly on `base_tech_spec.md` alone, and selected whenever the project contains custom hardware. It is **not** a companion of any software architecture spec — it neither replaces nor requires one; a project selects its software specs and this one independently.

| # | Document | Scope | Created |
|---|---|---|---|
| 1c | hardware_tech_spec.md (this doc) | Hardware design lifecycle, artifacts, hazard-class safety model, verification gates | Once, reused |

**Per-project docs this spec does and does not create.** It creates no doc of its own. Its decision points land in `project_understanding.md`; its work items become tasks in `project_plan.md`; its verification records are hardware artifacts under `hardware/safety/`, not entries in the software testing spec. The gate-4 user test still belongs to the base's process — this spec only defines what "verified hardware" means before that gate can be attempted.

**Self-sufficiency.** This document carries every rule it states; it never references a project conversation. Names and paths it introduces are normative; domain names a project fills in beside them come from `project_understanding.md`.

## 1. Core Principles — the Hardware Realization

- **Safety is a design artifact.** Hazard analysis is produced with the design, reviewed like the design, and versioned with it. A safety note written after first power-on is a defect record, not an analysis.
- **Fail-safe by default.** Loss of power, loss of control, or any single plausible fault must leave the hardware in its safe state. Where the safe state is "de-energised", the default drive state is off.
- **Hardware protects itself from software.** Firmware may request energy; it must never be the only thing preventing a hazard. Every hazardous output needs a hardware backstop (interlock, limiter, fuse, isolation) commensurate with its class.
- **Artifacts are source.** Schematic and wiring sources are versioned like code; the BOM is generated from them; the as-built record matches reality.
- **Verify before energy.** Each stage is verified before the next stage of energy is applied. First power is always current-limited and observed.
- **Class escalates, never waives.** The hazard class sets a floor on artifacts and review. Projects may add rigor; they may not subtract it.

> **Good:** a mains-switched output driven through an isolated switching element, with a fuse sized to the load, isolation reviewed at the schematic stage, and the hazard analysis noting "switching element short-circuit fault → heater stuck on → thermal cut-out required" with the cut-out named as a physical component.
> **Bad:** the same output with a note saying "firmware turns it off if temperature is high" as the only mitigation.

## 2. The Hazard-Class Model

Every functional block of custom hardware receives the highest class of energy it can deliver, store, or be exposed to:

| Class | Energy domain | Examples (illustrative, not normative) |
|---|---|---|
| **H1 — SELV** | Extra-low voltage only (≤ 50 VAC / ≤ 120 VDC), isolated from mains, negligible stored energy | Logic boards, sensor wiring, LED indicators |
| **H2 — Stored / hazardous energy** | Low voltage but energy capable of injury or fire: high current, charged capacitors, batteries, inductive loads | Motor drivers, large capacitor banks, high-current heaters on low-voltage supplies |
| **H3 — Mains / hazardous voltage** | Utility mains, or any point > 50 VAC / > 120 VDC, including appliance mains-side circuits being modified | Mains switching, power supplies' primary side, appliance modifications |

**Escalation table — required artifacts by class** (✓ mandatory, ○ recommended, — not required):

| Artifact / gate | H1 | H2 | H3 |
|---|---|---|---|
| Schematic (or wiring) source | ✓ | ✓ | ✓ |
| Generated BOM | ✓ | ✓ | ✓ |
| Hazard analysis | ○ (light) | ✓ | ✓ (incl. single-fault) |
| Fail-safe design record | ○ | ✓ | ✓ |
| Isolation / spacing review | — | ✓ (current & heating) | ✓ (qualified) |
| Unpowered verification (continuity, insulation) | — | ○ | ✓ |
| Staged power-on plan | ○ | ✓ | ✓ |
| Load & thermal verification | — | ○ | ✓ |
| Qualified review sign-off before energising | self | project lead | qualified reviewer, written sign-off (solo project: project lead signing a completed written H3 checklist; never an agent signing its own output) |

The class of a block is a **design-time declaration**, recorded with the schematic. A block whose class is disputed takes the higher class.

> **Good:** "Power chain block: primary side H3 (mains input); secondary rails H1 after isolation; mains switching output block H3." — three blocks, three classes, each analyzed.
> **Bad:** "This project is low voltage because the logic runs at 3.3 V." — the class follows the highest energy present anywhere in the block, not the average.

## 3. Safety Discipline

**Hazard analysis format** (one artifact, `hardware/safety/`): for each hazard — the hazardous state, its causes, the mitigation, the residual risk, and the owner on each side (hardware, firmware, procedure). Hazards are considered in normal use, single-fault, and misuse (reachable, foreseeable) conditions.

**Fail-safe rules:**

1. De-energise is the safe state wherever physically possible; outputs default off, including during reset, boot, and firmware crash.
2. Loss of a sensor or control signal must drive the safe state, not the last state.
3. H3 single-fault rule: one component failure must not create a hazard — fusing, isolation, and an independent disconnect carry this.
4. H3 physical disconnect: the device exposes a way to be made safe without tools (plug, switch, breaker) and live work is performed only on de-energised, verified hardware.
5. H3 mains mechanical & earthing protection: any exposed conductive chassis or appliance housing maintains verified protective-earth (PE) bonding, mains wiring has mechanical strain relief, and primary-to-secondary creepage/clearance margins are verified before energising.
6. Firmware-controlled interlocks are recorded in the hazard analysis with a named hardware backstop; firmware is never the sole mitigation for H2/H3.

**Interaction with software.** Where firmware participates in a mitigation (watchdog, thermal cut-out loop, state machine), the hazard analysis names the firmware contract that implements it, and the software tech specs' testing rules cover it on the code side. The hardware side remains responsible for the backstop.

> **Good:** "Thermal runaway: mitigation = (a) hardware thermal cut-out on the heater block [hardware owner], (b) firmware max-duty clamp + watchdog [firmware contract `<output_control_system>`], (c) user procedure: never run unattended first use [procedure]."
> **Bad:** "Thermal runaway handled in firmware." — single owner, no backstop, no residual-risk statement.

## 4. Design Lifecycle & Artifacts

The hardware work runs the same Phase → Stage → Task loop the base defines; hardware tasks produce artifacts instead of code, and the four gates realize as:

| Base gate | Hardware realization |
|---|---|
| build | artifacts complete, internally consistent, ERC/review clean |
| unit tests | desk checks: rule review, unpowered electrical checks |
| integration | staged energising + functional verification of the block |
| user test | the lead runs the real workload on real energy (base's final gate) |

**Lifecycle stages:** design intent → schematic (or wiring diagram) → design review → prototype build → bring-up verification → as-built release. Each stage ends when its artifact is accepted; nothing advances to a higher-energy stage before the lower one is verified.

**Required artifact set** (all projects): schematic or wiring source, generated BOM, and — per the escalation table — the hazard analysis, fail-safe record, and verification records. An **as-built record** closes the lifecycle: any divergence between the built hardware and the design sources is recorded in `hardware/notes/` at the end of bring-up, and the sources are updated to match or the divergence is permanently annotated.

> **Good:** after smoke-testing, `hardware/notes/2025-02-11_as_built.md` records "R7 changed 10k → 4.7k during bring-up; schematic updated." and the schematic commit references it.
> **Bad:** the bench copy works and differs from the schematic forever; nobody can rebuild it.

## 5. The `hardware/` Directory & Artifact Rules

Universal default layout, relative to the project root (**decision point** for projects that deviate):

```
hardware/
  schematics/    # ECAD sources — versioned, hand-edited
  bom/           # generated from sources — never hand-edited
  wiring/        # point-to-point/perfboard wiring docs, connector pinouts
  safety/        # hazard analyses, sign-offs, verification records
  notes/         # design rationale, as-built deviations
```

- ECAD project sources are versioned in the project repository. Where the ECAD tool offers text-mergeable formats, those are the reviewable source; binary project files are tolerated but every *decision* must also be visible in a reviewable artifact (net labels, schematic text, or a written note).
- The BOM is **generated** from the design sources. A hand-maintained BOM is a defect: it will drift.
- Wiring documents state pin-to-pin connections as text-reviewable content, even when the tool can draw them. In firmware projects, `hardware/wiring/pin_map.md` is the shared seam between hardware and firmware (verified against the board user manual and MCU datasheet before schematic freeze).
- Safety artifacts are dated and signed (name + date + outcome); an unsigned sign-off does not exist.

> **Good:** `hardware/bom/bom.csv` carries a header line `# generated from schematics/power_chain.kicad_sch @ commit 8f3a2c — do not edit`.
> **Bad:** `hardware/bom/final_bom_v2_USE_THIS.xlsx` maintained by hand alongside the schematic.

## 6. Verification & Energising Gates

Verification proceeds in order; each step's record lands in `hardware/safety/`:

1. **Desk review** — schematic/rules review complete, including primary-to-secondary creepage/clearance margins for H3; for H2/H3 a named human reviewer signs off (for solo H3 projects, the project lead signs a completed written H3 checklist; an agent never reviews or signs off its own output).
2. **Unpowered checks** — continuity (including protective-earth bonding to any exposed conductive chassis), shorts, insulation resistance, physical creepage/clearance inspection, polarity, strain relief, fuse presence and rating (mandatory for H3).
3. **Staged energising** — lowest energy first, current-limited supply or series lamp where applicable, voltages checked at each rail before loads are connected.
4. **Functional verification** — each block performs its designed function under nominal conditions.
5. **Load & thermal verification** (H2 ○ / H3 ✓) — worst-case expected load, temperature rise measured against the fail-safe thresholds; soak duration is a **decision point**.
6. **As-built release** — record complete, deviations annotated, sign-off present.

**Energising gate rule:** a stage is never energised before its predecessor's record exists. For H3, the first connection to mains is performed only after steps 1–3 pass on the isolated low-voltage side, and with the physical disconnect within reach.

> **Good:** "Isolation transformer + variac first power at 30% mains; primary current 40 mA idle, 0.9 A at full load; hottest point 61 °C after 2 h, below the 85 °C cut-out."
> **Bad:** "Plugged it in, works fine."

## 7. Tooling — Planning-Time Decisions

**ECAD suite** (decision point; recorded in `project_understanding.md`). Criteria in order: scriptable/automation API (the family uses agents — a tool an agent can drive is worth more than a marginally better UI), text-mergeable source formats, library availability for the project's parts, cost, community. Candidates:

| Candidate | Notes |
|---|---|
| **KiCad (recommended default)** | free, open, Python-scriptable, text formats (s-expressions) diff well; the family's default for agent-assisted design |
| Altium Designer | strongest professional tooling; cost and binary formats cut against reviewability and agent access |
| Eagle / Fusion electronics | adequate; weaker automation surface |
| EasyEDA / web tools | fine for throwaway work; weak source control story |

**BOM generation** follows the ECAD tool's own exporter unless a project decision says otherwise. **Verification instruments** (multimeter, current-limited supply, isolation transformer, thermal measurement) are a per-project inventory decision recorded in `project_understanding.md` (via the §11 question catalog) — verification depth may not exceed what the inventory can actually measure.

## 8. Workflow Integration

- Hardware work obeys the base's planning rules: Phase → Stage → Task, self-contained briefs, explicit disjoint files-touched surfaces (two parallel tasks never edit the same schematic sheet), one commit per task, worklog entries.
- **Agents may design hardware** — natively through a scriptable ECAD tool or through a project-built wrapper. Agent-generated artifacts pass exactly the same gates as human ones; for H2/H3 the qualified review is always a human, and an agent is never the reviewer of its own output.
- Escalations (scope expansion, wrong step, unbuildable design) follow the base's escalation paths; a rule gap in *this* spec is fixed in this spec and re-dispatched, never patched silently in an executor's output.
- The four-gate ordering in §4 is the minimum; a project may add gates (e.g. regulatory pre-scan) but never remove one.

## 9. Worked Depth Example

A mains-switched resistive heater, controlled by firmware through a semiconductor switching element, with a temperature sensor on the heated block — the class walk-through:

- **Blocks & classes:** mains input + switching element = H3; isolated control rail and sensor = H1. The sensor's probe touching the heated block is still H1 electrically but its failure mode is listed in the hazard analysis (loss of reading → fail-safe).
- **H3 artifact set:** full hazard analysis incl. single-fault (switch element shorted → heater stuck on), fail-safe record (thermal cut-out as physical device, default-off drive), isolation/spacing review, unpowered checks, staged energising, load & thermal verification with soak.
- **Firmware contract named in the analysis:** max-duty clamp + watchdog + sensor-fault state machine — covered by the software specs' tests; the hardware backstop remains the physical cut-out.
- **Sign-off:** qualified reviewer (on a solo project, the project lead signing a completed written H3 checklist) signs before first mains connection; records live in `hardware/safety/`.

The example is illustrative; the rules it demonstrates are the escalation table (§2), the fail-safe rules (§3), and the energising gate (§6).

## 10. Good vs Bad — Hardware Reference

| Good | Bad |
|---|---|
| Hazard class declared per block at design time | One class assigned to the whole project |
| BOM generated from schematic sources | Hand-maintained spreadsheet BOM |
| Fail-safe record names physical components ("thermal cut-out K1") | Mitigations named as intentions ("software will handle it") |
| As-built deviations recorded and sources updated | Bench build silently diverges from schematic |
| Current-limited first power, rails before loads | Full mains applied to an unverified assembly |
| Agent-generated schematic reviewed and signed by a human | Agent output merged unreviewed because "the tool validated it" |
| Verification record with measured numbers | "Tested, OK" |
| Fuse/limiter sized and recorded in the BOM and analysis | Protection left to whatever the wall provides |
| Wiring doc is text-reviewable pin-to-pin | Only a photo of the finished board |
| Disputed hazard class takes the higher class | Class chosen for convenience |

## 11. Planning-Time Question Catalog

Every question carries options and a recommendation; a planning round may accept all defaults.

| # | Question | Options | Recommended default |
|---|---|---|---|
| 1 | What form does the custom hardware take? | PCB · perfboard/wired assembly · appliance modification · hybrid | per project; a modification + wired assembly hybrid for appliance conversions |
| 2 | What hazard classes are present, per block? | H1 / H2 / H3 mapping | per project; disputed blocks take the higher class |
| 3 | ECAD suite? | KiCad · Altium · Eagle/Fusion · EasyEDA | KiCad |
| 4 | Are binary ECAD formats acceptable alongside text-reviewable artifacts? | strict text-only · pragmatic (binary + written decisions) | pragmatic |
| 5 | Verification instrument inventory? | basic (DMM) · full (DMM + current-limited supply + isolation transformer + thermal measurement) | full for any H3 project; depth never exceeds the inventory |
| 6 | Does the project deviate from the `hardware/` layout? | default layout · custom (state it) | default layout |
| 7 | Who signs H3 energising sign-offs? | independent qualified reviewer · project lead (solo project, checklist-backed) | independent qualified reviewer when available; project lead with written H3 checklist on solo projects |
| 8 | Load & thermal soak duration? | 15 min · 1 h · until thermal steady state | until thermal steady state |
| 9 | Which standards reference governs spacing/insulation claims (if any)? | none (engineering judgment) · IEC 62368-1 · applicable local standard (e.g. AS/NZS series) | applicable local standard where the project will live near mains |
| 10 | Is agent-driven ECAD design attempted? | yes (native or wrapper) · no | per project |

## Amendments

| What broke | Why | Rule | Where |
|---|---|---|---|
| *(None recorded yet — failure-mode-first entries land here per base §14.)* | — | — | — |

## Change Log

| Change | Where |
|---|---|
| Initial creation — hardware design lifecycle, hazard-class safety model, verification gates (new spec) | all |
| Spec-audit cleanup: layer tag tightened to `architecture layer (hardware)` (not companion); H3 solo-project checklist sign-off clarified; H3 protective-earth bonding, strain relief, and creepage/clearance checks added; `hardware/wiring/pin_map.md` firmware seam noted; Amendments section added per base §14 | §0, §2, §3, §5, §6, §11, Amendments |
