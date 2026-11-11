# Phase 0 Gate Guide — what you do at this gate

**Phase:** 0 — Foundations · **Status:** all build work complete and verified; this gate needs **you** for four items (two are quick decisions, one is a bench test). Read top to bottom once; each item has steps, the exact result to expect, and options where a decision is needed.

---

## What Phase 0 built (in plain terms)

Phase 0 is the foundation everything else compiles on top of — no oven behavior yet:

| Piece | What it is / does |
|---|---|
| **Workspace container** (`~/ws/ws-workspaces/stm32/`) | The locked toolchain environment (ARM compiler 13.2.1, CMake, OpenOCD). Every build/flash/test runs inside it, so "works on my machine" can't happen. |
| **`sync.sh`** (`~/ws/ws-tools/`) | Keeps shared libraries in sync with the project's dependency list (`deps.json`) — a library is *linked at a pinned version*, never copied around. |
| **Repo scaffold** (`reflow_oven/`) | The project skeleton: build system, dependency manifest + schema, a hello-world firmware, board memory files, README. |
| **`ws-error-embedded-c`** | The project-wide way of representing failures as data (typed error values) — no crashes, no exceptions. |
| **`ws-bus-embedded-c`** | The message bus all firmware "systems" talk through (publish/subscribe, interrupt-safe, correlation IDs). The reflow controller's systems will be built on it. |
| **`ws-hal-stm32f7-embedded-c`** | The hardware access layer: clock setup, GPIO, microsecond timebase, and the UART console. The **only** place chip registers are touched — everything else stays portable and testable. |
| **Six canonical scripts** (`scripts/`) | `build / test / flash / monitor / lint / format` — the single command surface for humans, agents, and CI. |
| **CI workflow** (`.github/workflows/ci.yml`) | On every push/PR: build both configurations, run tests, run the linter — inside the same container. |

## How it was verified (summary)

Every task was executed by an executor agent and then **independently re-verified**: 330+ individual test checks across the three libraries (53 error + 158 bus + 119 HAL), both build configurations compile warning-free (`-Wall -Wextra -Werror`), the dependency schema accepts valid manifests and rejects broken ones by name, and the scripts were exercised on **both** paths (direct host and via container). Six real defects were found by that verification and fixed — the evidence trail is in `tmp/handoff/P0_GATE_EVIDENCE.md` and `docs/worklog.md`.

---

## Your action list (in order)

### 1. Create three GitHub items (~5 minutes)

**What it's for:** the code needs somewhere to push, the shared libraries need their publishing home, and CI needs the workspace repo to build against.

**Steps:** the exact copy-paste blocks are in `tmp/handoff/P0.S1.T3_request_blocks.md`. Create on github.com:
1. Repository **`reflow_oven`** — private, your account.
2. Organisation **`ws-base-libs`** — the future home of the three shared libraries.
3. Repository **`ws-workspaces`** — hosts the container definition CI uses.

Then give me the URLs. I verify them and wire up `git push` + CI.

**Decision needed — workspaces repo home:** *(a) a `ws-workspaces` org* (consistent with the family's one-namespace-per-type rule) **(recommended)** or *(b) under your personal account* (fewer clicks). Either works; the spec leans (a).

**Expected result:** `git push` from the project succeeds; the first CI run appears on GitHub.

---

### 2. Decide the code-format policy (2 minutes)

**What it is:** `scripts/format.sh --check` enforces a code style. The project has no style config file yet, so the tool's *default* style (LLVM) disagrees with the code as written (4-space indentation vs LLVM's 2). The tool works correctly — we just haven't told it *our* style.

**Options:**
- **(a) Add a `.clang-format` matching the current style — zero churn (recommended).** Existing code stays untouched; `format.sh --check` passes immediately; style is frozen going forward.
- **(b) Adopt the LLVM default and reformat everything once.** Clean slate, but every existing file changes in one big diff.
- **(c) Defer** — leave format out of CI until you decide.

**Expected result after (a):** `scripts/format.sh --check` exits 0. Tell me "option a" (or your pick) and I'll implement it.

---

### 3. Fill in the CI placeholder (1 minute)

**What it is:** `.github/workflows/ci.yml` has `OWNER/ws-workspaces` marked `TODO(lead)` — I can't know your GitHub username/org.

**Steps:** once you've created the repos (item 1), tell me the owner name and I'll patch it (plus the token secret line if the workspaces repo is private).

**Expected result:** pushing the repo triggers CI; the run shows green for build/test/lint.

---

### 4. Root target-build wiring (small task — blocks the bench test)

**What it is:** the libraries build and test standalone (verified), but the project root's *target* build (the actual firmware ELF for the board) isn't linked against the new hardware library yet — the root build config predates it. The **host** build is unaffected (green).

**Options:**
- **(a) I do it now as a P0 follow-up (~30 min, executor + commit) (recommended)** — then the bench test below can run immediately.
- **(b) Fold into Phase 1** — the bench test moves to Phase 1's start.

**Expected result after (a):** `scripts/build.sh debug` produces a target ELF with a flash/RAM size report.

---

### 5. Bench test — "flash and say hello" (the gate's user test, 10 minutes)

**Depends on item 4.** This is the one gate criterion only a human at the bench can sign off.

**Steps:**
1. Connect the STM32F746G-DISCO to this machine via USB (its on-board ST-Link).
2. Run `scripts/flash.sh` — it programs the firmware and resets the board.
3. Run `scripts/monitor.sh` — it streams the board's serial console.

**Expected result:** flash reports program + verify + reset OK. The monitor prints exactly:

```
reflow_oven: hello world
```

(with a 1-second-delay sanity check noted — the timebase working).

**If it doesn't:** quick triage —
| Symptom | Likely cause | Fix |
|---|---|---|
| `flash.sh` exits "no device" | USB not attached / permissions | replug; your user may need the `dialout` group |
| flash OK, monitor silent | wrong serial device or baud | confirm `/dev/ttyACM0`; 115200 baud |
| "not an ARM ELF" | host build shadowing target | item 4 not done, or wrong preset |

**Your verdict:** either "gate 4 passed" (it did what I want) or a list of what felt wrong — that's the phase sign-off per the plan's four gates.

---

### 6. Not at this gate — base-library promotion (due before Phase 2)

The three shared libraries are still in their **workshop** copies (by design — the spec forbids consuming un-published libs). Before Phase 2's systems consume them: you create the `ws-base-libs` repos (I'll hand you blocks), I push + tag `v0.1.0`, add `deps.json` pins, and remove the workshop copies. I'll bring this back when it's needed.

---

## After the gate

Once items 1–5 are done and you sign off: the git agent tags **`phase-0`**, and **Phase 1 — Hardware** begins (KiCad agent-feasibility spike → power-chain + control-side schematics → hazard analysis and fail-safe record → breadboard build with staged power-up). Don't forget the shopping list from `docs/procurement.md`: **thermal cut-out, mains fuse + holder, microSD card** — needed by Phase 1's build tasks.

*Everything in this guide reflects verified state as of 2026-11-08. Evidence: `tmp/handoff/P0_GATE_EVIDENCE.md`, `docs/worklog.md`, `git log` (13 commits).*
