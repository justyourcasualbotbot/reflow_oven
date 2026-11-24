# git_workflow.md — Reflow Oven Controller (`reflow_oven`)

**Status:** awaiting lead acceptance · **Date:** 2026-11-07 · **Authority:** base_tech_spec.md §10 binds; this doc records the project's specific decisions; everything this doc is silent on falls to the family's default git/GitHub conventions (git-workflow skill) — never a third convention set invented in conversation.

## 1. Repository

- **Name / home:** `reflow_oven` — a private repository on the lead's GitHub account (base §3: apps live there; repo name = app name = project root name).
- **Creation:** the **lead** creates it (agents never run `gh repo create`). At plan Phase 0 the agent hands the lead the request block (§8) and verifies the result before dependent work.
- **Remote:** `origin` → `git@github.com:<owner>/reflow_oven.git` (SSH); credentials never embedded in URLs.
- **`.gitignore` lands before the first commit** (`build/`, `tmp/` — dependencies link from `$WS_ROOT/ws-libs/` via `deps.json`, never copied into the project source tree).

## 2. Branch model — task branches + direct merge (lead decision)

- Short-lived branch per task, named by its Task ID (`P2.S3.T1-max31855-spi-read`), cut from `main`.
- A branch merges to `main` **only after the task's four gates pass** (base §9). `main` always builds and passes its checks.
- No PR ceremony for solo work — the merge is direct (fast-forward where possible). The lead may still request a PR for any task.
- Long-lived branches (rare) stay buildable; work in progress lives on its branch, never on `main`.
- Rebase of own unpublished branches is fine; **published history is never rewritten** — mistakes are fixed with forward commits (`git revert`), never force-pushes.

## 3. Commits

- **Format (lead decision):** `P<phase>.S<stage>.T<task>: <imperative subject ≤ 72 chars>` + wrapped body for reasoning when it matters. Example: `P2.S3.T1: implement max31855 spi read path`.
- **One commit per task minimum** (base §10); one logical change per commit — unrelated changes are never bundled.
- **Dependency pins change only via manifest commits** — a commit whose sole purpose is a `deps.json` pin change, named accordingly (base §8/§10).
- Staging is deliberate: stage files explicitly, review `git diff --cached` before committing; the index carries only the intended change.

## 4. Tags & releases

- **Annotated tags `phase-0` … `phase-7` at every phase gate** (base §10), on the commit the gate closes on.
- Releases/GitHub release artefacts: not used in v1. Firmware images are build outputs, never committed.

## 5. Agents & the single git writer (base §10–§11)

- **One dedicated git sub-agent is the only writer to history.** Task executors hand off their work state on disk; the git agent stages, commits (Task-ID format), merges, and tags. No other agent or process runs git write commands.
- The main agent edits the plan and the worklog — never project code, and never history directly.
- Executors never touch remotes, branches, or the index.

## 6. Secrets & hygiene

- **No secrets ever** — no credentials, tokens, or keys in any commit, including tests, samples, and docs. If one lands: rotate first, purge second.
- No build outputs, dependency directories, or fetched artifacts in history (`deps.json` is the source of truth for dependencies).
- `gh` CLI (fine-grained PAT, minimum scope, finite expiry) is the GitHub interface; the PAT is verified current before any GitHub operation, and a missing/expired PAT stops GitHub work — the lead gets the creation steps, no workarounds. The PAT is never echoed, stored, or committed.

## 7. Issues

Issues are optional in this solo project and used only where something must outlive the conversation: a spec gap found during execution, a deferred decision, or a hardware defect found at bring-up. Task tracking lives in `project_plan.md` + `worklog.md`, not in GitHub issues.

## 8. Repo creation request block (handed to the lead at Phase 0)

```text
Please create the GitHub repository (I cannot):
  Name:        reflow_oven
  Visibility:  private
  Account:     your GitHub account (apps live there — base §3)
  Description: Reflow oven controller — STM32F7 firmware + touch GUI (project root = repo root)
  Initialize:  with a README is fine; the first real commit brings the scaffold
Then tell me the URL and I will verify it and wire origin (SSH).
```
