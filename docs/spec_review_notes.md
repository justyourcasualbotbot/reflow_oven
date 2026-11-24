# Spec Review Notes — defects, inconsistencies, and proposed changes

**Date:** 2026-11-07 (updated 2026-11-24) · **Reviewer:** agent, during spec-set assembly and Phase 0 audit (reflow oven controller)
**Status:**
- **Applied on lead instruction (2026-11-07):** A6 (initial `$WS_ROOT` / `deps.json` links / `$WS_ROOT/ws-docs/` / project-root naming — base §3, §8), B4 partially (`ws-<name>-<language>` lib naming — base §8), `embedded_system_spec.md` §4 (`$WS_ROOT/ws-docs/` + `hardware/wiring/pin_map.md`).
- **Applied on lead instruction (2026-11-24 spec-cleanup pass):** A1–A8 (`base_tech_spec.md`), B1 (`system_architecture_spec.md` summary applicability), B2 (`embedded_system_spec.md` and `embedded_c_tech_spec.md` self-sufficiency — `deps.json` schema inlined in `embedded_c_tech_spec.md` §10.1), cross-spec alignment across `embedded_system_spec.md` & `embedded_c_tech_spec.md` (swept stale `docs/datasheets/` & `third_party/` copy wording, aligned `ws-<name>-embedded-c` naming, fixed `base §8` → `base §7` refs, resolved `app_api.c` HAL-include contradiction via `boards/<board>/board_init.c`, added `ws_severity_t` to `WS_ERROR_TYPE` and forbade bare-enum errors, added host+target presets & `text + data` flash calculation, `uint64_t` `ws_time_t` callback, multi-instance HAL handles, bounded polling timeouts, RTOS tick vs HAL timebase non-collision), and `hardware_tech_spec.md` tightening (architecture-layer tag, solo H3 checklist sign-off, PE bonding/strain-relief checks, `pin_map.md` seam, Amendments lane). All four project specs re-staged from `~/Projects/tech-specs/` into `docs/`.
- **Still open proposals:** B3 (mixed C/C++ firmware pairing rule) and B4 (library filename `_tech_spec` vs `_spec` convention).

---

## A. `base_tech_spec.md`

### A1. [Resolved 2026-11-24] The doc set has no home for hardware design artifacts or a safety case (§1, §9, §13)
**What's wrong:** The numbered doc set, the four gates, and the testing rules are entirely software-shaped. A project with custom electronics (schematics, BOM, wiring, mains safety) has no slot for hardware artifacts or a hazard analysis — user-facing documentation is defined as "how to use the product", and optional artefacts mention only audit records/research notes.
**Impact:** hit immediately by this project (240 V oven, SSR switching).
**Resolution:** `hardware_tech_spec.md` governs custom hardware design + safety; base §1 now acknowledges `hardware_tech_spec.md` (language-unbound, artifacts under `hardware/`), and base §13 specifies that custom hazardous hardware carries `hardware_tech_spec.md` while unmodified off-the-shelf hazardous hardware records mitigations in `project_understanding.md`.

### A2. [Resolved 2026-11-24] §6 uses language-specific vocabulary in a document that promises none (§6 vs "What this document is not")
**What's wrong:** The preamble promises "no language mechanics — no include trees, no build commands, no type-system vocabulary", but §6 says "user code's build target simply cannot see internal **headers**" and "the generated types **re-export**" — C/C++ include-tree vocabulary.
**Resolution:** reworded in base §6 to language-neutral terms ("internal module or interface surfaces" and "generated type surface re-export").

### A3. [Resolved 2026-11-24] §14's amendment mechanism conflicts with its own Change Log (§14 vs §"Change Log")
**What's wrong:** §14 mandates that lessons go "into the owning spec's **amendments section** … in failure-mode-first form: what broke, why, and the rule that prevents it next time". But (a) the base has no Amendments section — only a "Change Log"; (b) the existing Change Log entries are plain rule statements, not failure-mode-first; (c) §14 also says ordinary changes are "recorded in a change log" — two record-keeping mechanisms, neither fully defined.
**Resolution:** defined both lanes explicitly in base §14 (**Amendments** = failure-mode-first lessons; **Change Log** = ordinary edits) and added `## Amendments` sections to `base_tech_spec.md`, `embedded_c_tech_spec.md`, `embedded_system_spec.md`, and `hardware_tech_spec.md`.

### A4. [Resolved 2026-11-24] "Round" carries two meanings in §2
**What's wrong:** §2 uses "round" for the questioning rounds of a doc's creation ("questioning rounds … are targeted") and for the doc cycle whose end resets context ("context resets at the end of each round"). Is context reset after every questioning exchange or after each doc? The skill resolves it (per doc), the spec does not.
**Resolution:** disambiguated **questioning round** vs **doc cycle** in base §2, attaching the context reset explicitly to the doc cycle.

### A5. [Resolved 2026-11-24] §2 self-sufficiency vs §2 stack-acceptance record-keeping (minor tension)
**What's wrong:** Self-sufficiency says docs carry "the what and the which, never the why-we-decided", yet stack acceptance requires recording "the options it was chosen from, and any objections stated" — why-decided material — in `project_understanding.md`.
**Resolution:** added explicit carve-out sentence in base §2 Self-sufficiency for the stack-acceptance record.

### A6. [Resolved 2026-11-07 / 2026-11-24] `$WS_ROOT`, `sync`, and `ws-base-libs` are assumed but never bootstrapped (§3, §8)
**What's wrong:** §3 declares `$WS_ROOT` (`~/ws/` "by convention") and "a `sync` entry point materialises the manifest's pinned refs" — but nothing says who creates the root, what `sync` is (script? make target? where does it live?), or how the `ws-base-libs` GitHub org comes into existence. §8's whole flow runs against these assumed entities. On the lead's current machine `~/ws/` does not exist at all (work lives under `~/Projects/`).
**Resolution:** base §3 now defines `sync` (`$WS_ROOT/ws-tools/`), lists `ws-docs/`, clarifies `$WS_ROOT/ws-libs/` linking vs build-dir CI fallback, and states Phase 0 bootstraps `$WS_ROOT`, `sync`, and the GitHub orgs on first use.

### A7. [Resolved 2026-11-24] Phase-gate criteria undefined (§9)
**What's wrong:** Phases are "closed by phase gates" and §10 tags them, but nothing states what passing a phase gate *requires* (all tasks at gate 4? a phase demo? a written review?). Task gates are defined; phase gates are not.
**Resolution:** defined phase-gate pass criteria explicitly in base §9.

### A8. [Resolved 2026-11-24] Minor / vague
- §13 "budgets recorded with headroom" — concrete examples added (latency, flash, RAM, stack).
- §13 "tests run in CI" — clarified firmware host/fake-HAL CI tier vs on-target/HIL where hardware is attached.
- §8 "Lifecycle reviews. Periodically" — pinned to every phase gate and before any release.
- "The lead", "user code", "the app" — kept as standard house terms.

---

## B. Cross-spec / library observations

### B1. [Resolved 2026-11-24] `system_architecture_spec.md`'s summary has no applicability statement
Every other spec states "It applies to …"; the system architecture spec's summary only says "This document specifies the architecture of the project", which reads universal — yet `embedded_system_spec.md` discriminates explicitly ("firmware images match this document; host-side services … match `system_architecture_spec.md`"). Matching depends on applicability quotes; this summary cannot be quoted.
**Resolution:** added explicit **Applicability** paragraph to `system_architecture_spec.md`'s opening summary (process-based software; ignored for firmware-only projects) and matched it with an explicit "ignored in its entirety" clause in `embedded_system_spec.md`.

### B2. [Resolved 2026-11-24] `embedded_system_spec.md` defers to a spec a firmware-only set does not contain (dangling authority)
Its summary says: "where this document is silent on a shape that `system_architecture_spec.md` states and firmware needs, the same shape applies at firmware altitude." But a firmware-only project (like this one) selects `embedded_system_spec.md` **without** `system_architecture_spec.md` — so the fallback authority is not in the set.
**Resolution:** removed the dangling fallback in `embedded_system_spec.md` (firmware sets are now self-contained) and inlined the full `deps.json` schema in `embedded_c_tech_spec.md` §10.1 so nothing in a firmware-only set depends on `system_architecture_spec.md`.

### B3. [Open proposal] Mixed C/C++ firmware has no pairing rule
`embedded_c_tech_spec.md` only contemplates C++ on "that side" (a host-side application). A firmware image mixing C (drivers) and C++ (app/GUI — common with TouchGFX) would need both language specs, but nothing defines how they share one image, and `cpp23_tech_spec.md`'s pairing sentence names only `system_architecture_spec.md`. This project is pure C so it does not bite now; it will bite a future one.

### B4. [Open proposal] File-naming convention drift in the library (cosmetic)
`base_tech_spec.md`, `cpp23_tech_spec.md`, `embedded_c_tech_spec.md`, `typescript_tech_spec.md`, `web_ui_tech_spec.md` vs `system_architecture_spec.md`, `embedded_system_spec.md` — `_tech_spec` vs `_spec` with no stated rule (and `web_ui_tech_spec.md`, an architecture companion, breaks the apparent architecture pattern). A one-line convention in the base would fix it.

---

## C. Note

- `hardware_tech_spec.md` was created **this session** (lead-directed, summary-first gate approved) and is the family's first hardware-layer spec. It names no software spec except `base_tech_spec.md`, using generic "software tech specs" and `embedded_system_spec.md` only as an example — per the lead's instruction at the summary gate.
