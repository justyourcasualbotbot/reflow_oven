# Spec Review Notes — defects, inconsistencies, and proposed changes

**Date:** 2026-11-07 · **Reviewer:** agent, during the first project's spec-set assembly (reflow oven controller)
**Status:** PROPOSALS ONLY — except items **applied on the lead's explicit instruction (2026-11-07)**: A6 (workshop vs cache / `$WS_ROOT` / `deps.json` links / shared component docs / project-root naming — base §3, §8 amended), B4 partially (lib naming convention `ws-<name>-embedded-c` — base §8). All other items remain proposals; nothing else has been applied.

---

## A. `base_tech_spec.md`

### A1. The doc set has no home for hardware design artifacts or a safety case (§1, §9, §13)
**What's wrong:** The numbered doc set, the four gates, and the testing rules are entirely software-shaped. A project with custom electronics (schematics, BOM, wiring, mains safety) has no slot for hardware artifacts or a hazard analysis — user-facing documentation is defined as "how to use the product", and optional artefacts mention only audit records/research notes.
**Impact:** hit immediately by this project (240 V oven, SSR switching).
**Mitigated this session:** `hardware_tech_spec.md` (new spec) now governs hardware design + safety and defines where artifacts live.
**Proposed change (still open):** add one line to base §1 acknowledging the hardware companion class (e.g. "a project with custom hardware also carries `hardware_tech_spec.md`; its artifacts live under `hardware/`"), and a §13 clause that projects whose software can cause physical harm carry a safety case. Without this, the base remains silent about hardware even though the family now supports it.

### A2. §6 uses language-specific vocabulary in a document that promises none (§6 vs "What this document is not")
**What's wrong:** The preamble promises "no language mechanics — no include trees, no build commands, no type-system vocabulary", but §6 says "user code's build target simply cannot see internal **headers**" and "the generated types **re-export**" — C/C++ include-tree vocabulary.
**Proposed change:** reword to neutral terms — "internal module/interface surface (e.g. headers in C-family languages)"; keep "generated types re-export" as "generated type surface re-export".

### A3. §14's amendment mechanism conflicts with its own Change Log (§14 vs §"Change Log")
**What's wrong:** §14 mandates that lessons go "into the owning spec's **amendments section** … in failure-mode-first form: what broke, why, and the rule that prevents it next time". But (a) the base has no Amendments section — only a "Change Log"; (b) the existing Change Log entries are plain rule statements, not failure-mode-first; (c) §14 also says ordinary changes are "recorded in a change log" — two record-keeping mechanisms, neither fully defined.
**Proposed change:** define two lanes explicitly — **Change Log** (what changed, any change) and **Amendments** (failure-mode-first: what broke → why → rule) — or drop the second lane and say the Change Log carries failure-mode-first entries where applicable. As written, a future author cannot tell which table to use.

### A4. "Round" carries two meanings in §2
**What's wrong:** §2 uses "round" for the questioning rounds of a doc's creation ("questioning rounds … are targeted") and for the doc cycle whose end resets context ("context resets at the end of each round"). Is context reset after every questioning exchange or after each doc? The skill resolves it (per doc), the spec does not.
**Proposed change:** name the two things — "questioning round" and "doc cycle" — and attach the context reset to the doc cycle explicitly.

### A5. §2 self-sufficiency vs §2 stack-acceptance record-keeping (minor tension)
**What's wrong:** Self-sufficiency says docs carry "the what and the which, never the why-we-decided", yet stack acceptance requires recording "the options it was chosen from, and any objections stated" — why-decided material — in `project_understanding.md`.
**Proposed change:** one carve-out sentence: the stack decision record (options + objections) is the sole "why" exception in doc 2, kept because stack acceptance is a mandatory discussion.

### A6. `$WS_ROOT`, `sync`, and `ws-base-libs` are assumed but never bootstrapped (§3, §8)
**What's wrong:** §3 declares `$WS_ROOT` (`~/ws/` "by convention") and "a `sync` entry point materialises the manifest's pinned refs" — but nothing says who creates the root, what `sync` is (script? make target? where does it live?), or how the `ws-base-libs` GitHub org comes into existence. §8's whole flow runs against these assumed entities. On the lead's current machine `~/ws/` does not exist at all (work lives under `~/Projects/`).
**Proposed change:** add a short bootstrap note: how `$WS_ROOT` is first created, one defining sentence for `sync` (e.g. "a `ws-tools` script that checks out every manifest pin into `$WS_ROOT`"), and that `ws-base-libs` is created on first publish. Alternatively mark the section "convention, standing up at first use" so it is not read as an existing invariant.

### A7. Phase-gate criteria undefined (§9)
**What's wrong:** Phases are "closed by phase gates" and §10 tags them, but nothing states what passing a phase gate *requires* (all tasks at gate 4? a phase demo? a written review?). Task gates are defined; phase gates are not.
**Proposed change:** one sentence, e.g. "a phase gate passes when every constituent task has passed its four gates, the phase's user-facing outcome is demonstrated to the lead, and the gate commit is tagged."

### A8. Minor / vague
- §13 "budgets recorded with headroom" — which budgets (time? memory? flash?), what headroom? One example would make it checkable.
- §13 "tests run in CI" — for firmware, how do target-dependent tests run (emulation, hardware rig, host-only)? The base is silent; worth one sentence pointing at the owning spec so the expectation is placed deliberately.
- §8 "Lifecycle reviews. Periodically" — "periodically" is unoperationalised (per phase? per release?).
- "The lead", "user code", "the app" are used before/without definition (cosmetic).

---

## B. Cross-spec / library observations

### B1. `system_architecture_spec.md`'s summary has no applicability statement
Every other spec states "It applies to …"; the system architecture spec's summary only says "This document specifies the architecture of the project", which reads universal — yet `embedded_system_spec.md` discriminates explicitly ("firmware images match this document; host-side services … match `system_architecture_spec.md`"). Matching depends on applicability quotes; this summary cannot be quoted.
**Proposed change:** add one applicability sentence to its summary ("applies to process-based software; firmware images carry the embedded spec instead").

### B2. `embedded_system_spec.md` defers to a spec a firmware-only set does not contain (dangling authority)
Its summary says: "where this document is silent on a shape that `system_architecture_spec.md` states and firmware needs, the same shape applies at firmware altitude." But a firmware-only project (like this one) selects `embedded_system_spec.md` **without** `system_architecture_spec.md` — so the fallback authority is not in the set. Either (a) the embedded spec must always bring its sibling along (companion rule), or (b) it must carry those shapes itself. Currently the rule points outside the project's governing docs.

### B3. Mixed C/C++ firmware has no pairing rule
`embedded_c_tech_spec.md` only contemplates C++ on "that side" (a host-side application). A firmware image mixing C (drivers) and C++ (app/GUI — common with TouchGFX) would need both language specs, but nothing defines how they share one image, and `cpp23_tech_spec.md`'s pairing sentence names only `system_architecture_spec.md`. This project is pure C so it does not bite now; it will bite a future one.

### B4. File-naming convention drift in the library (cosmetic)
`base_tech_spec.md`, `cpp23_tech_spec.md`, `embedded_c_tech_spec.md`, `typescript_tech_spec.md`, `web_ui_tech_spec.md` vs `system_architecture_spec.md`, `embedded_system_spec.md` — `_tech_spec` vs `_spec` with no stated rule (and `web_ui_tech_spec.md`, an architecture companion, breaks the apparent architecture pattern). A one-line convention in the base would fix it.

---

## C. Note

- `hardware_tech_spec.md` was created **this session** (lead-directed, summary-first gate approved) and is the family's first hardware-layer spec. It names no software spec except `base_tech_spec.md`, using generic "software tech specs" and `embedded_system_spec.md` only as an example — per the lead's instruction at the summary gate.
