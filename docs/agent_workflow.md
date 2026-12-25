# agent_workflow.md — Reflow Oven Controller (`reflow_oven`)

**Status:** accepted (2026-11-24) · **Date:** 2026-11-07 · **Floor:** base_tech_spec.md §11 + embedded_system_spec.md §17 (its minimums are carried here); git specifics live in `git_workflow.md` (base §10).

## 1. Roles

- **The main agent plans and reviews.** It edits `project_plan.md` and `worklog.md` and runs doc-creation/review loops — larger implementation tasks are delegated to sub-agents, while small inline edits and review fixes are allowed directly when a handoff costs more than the task *(lead amendment, 2026-12-25)*.
- **Sub-agents execute self-contained briefs.** An executor's entire prompt is its stage brief + task brief (`project_plan.md`); executors **read none of the specs** (base §9). Each executor self-verifies before handoff.
- **One dedicated git sub-agent is the sole writer to history** (`git_workflow.md` §5). No other agent runs git write commands.

## 2. Reading order (main agent, before any code change)

The spec set → `project_understanding.md` → `project_plan.md` (the task) → `testing_spec.md`. A statement contradicting an accepted doc is context pollution and is wrong (base §2).

## 3. Executor rules

- **Dependencies:** read `deps.json` first. No ad-hoc dependency, no vendored source drop, never edit synced checkouts under `$WS_ROOT/ws-libs/` (modify base libs via the workshop flow, base §8).
- **Hardware truth:** the shared docs store (`$WS_ROOT/ws-docs/`, `embedded_system_spec.md` §4) is the authority for register-level facts; a brief that needs one names the document. Register-level work happens only inside `ws-hal-stm32f7-embedded-c` (or later `ws-hal-*`) libs.
- **Environment:** build, flash, debug only through the `stm32/` workspace container and the canonical commands — an agent never installs toolchains ad hoc.
- **Hardware escalation:** flashing, on-target debugging, and HIL runs need an attached device. An agent without hardware produces the artifact, runs every host-side gate, and **escalates the on-target step to whoever holds the board** — it never claims an untested flash.
- **Scope:** a change stays within one layer unless the brief says otherwise; the brief's outputs are the task's exclusive files-touched surface.
- **No Python anywhere** (lead decision): tooling automation is C++ over OpenOCD / KiCad native interfaces.

## 4. Escalation paths (defined before execution starts — base §11)

| Trigger | Action |
|---|---|
| Work needs a file outside the brief's outputs | **stop** → main agent (scope expansion; plan update or re-brief) |
| Brief step is wrong or contradicts an accepted doc | **stop** → main agent (wrong step; plan corrected, task re-dispatched) |
| Dirty or unexpected tree state at start | **stop** → main agent (dirty tree; never work over unknown changes) |
| A rule gap in any spec is hit | **stop** → main agent → **spec fixed in the spec, then re-dispatched** — never patched silently in an executor's output |
| On-target step needed, no hardware attached | **hand off** the artifact + host-gate results → who holds the board |
| Tool/environment failure (workspace image, OpenOCD, probe) | **stop** → main agent (environment; workspace fixed, not worked around) |

## 5. Handoff & self-verification

Before an executor reports done: the brief's minimum tests pass inside its gates (build → unit → integration as applicable), the work state is written to `tmp/handoff/<task-id>.md`, and only the **filename** is passed back (base §9 — handoff files, not pushed context). The git sub-agent then stages the task's surface, commits `P<x>.S<y>.T<z>: …`, and appends the worklog entry draft; the main agent reviews.

## 6. Parallelism

Two parallel tasks never touch the same file (`project_plan.md` outputs are disjoint by construction). Anything shared is serialised or made additive. Hardware-attached steps run one at a time on the single bench rig.

## 7. First-project adaptation (lead's project)

Briefs carry **learning notes** (plan convention); executors should surface "why this matters in embedded terms" in handoffs where it helps the lead review. Extra questions from executors are welcome — this is a learning project — but they route through the escalation table, never into silent scope growth.
