# worklog.md — Reflow Oven Controller (`reflow_oven`)

Append-only execution log — one entry per Task ID (base §1). Never edited after append; mistakes get a correcting later entry. Written by the git sub-agent from the executor's handoff; reviewed by the main agent.

## Entry format

```text
## P<phase>.S<stage>.T<task> — <task title>
- date:
- outcome: done | done-with-notes | escalated | blocked
- tests: <what ran, what passed> (gate status: build / unit / integration / user)
- handoff: tmp/handoff/<task-id>.md
- commit: <sha> (<branch>)
- notes: <anything the next executor or the lead must know — one or two lines>
```

## Log

(No entries yet — execution starts at P0 with `project_plan.md`.)

## P0.S1.T1 — $WS_ROOT tree + sync entry point
- date: 2026-11-08
- outcome: done-with-notes (main agent executed as environment fix — executors inert, see handoff)
- tests: sync.sh idempotence (CLONED→SKIPPED), corrupt/missing/invalid-ref error paths — all pass (exit codes 0 0 1 1)
- handoff: tmp/handoff/P0.S1.T1.md
- commit: n/a (environment, outside the project repo)
- notes: real pins discovered: cmsis_device_f7 v1.2.10, CMSIS_6 v6.4.0; executor-layer probe queued

## P0.S2.T1 — repository scaffold
- date: 2026-11-08
- outcome: done-with-notes (target build deferred: arm-none-eabi-gcc host-absent; workspace image carries it)
- tests: host builds debug+release (-Wall -Wextra -Werror), ctest 1/1 both presets, schema accepts deps.json + rejects 8 broken copies by field name, configure idempotent
- handoff: tmp/handoff/P0.S2.T1.md
- commit: d33407b6c80c24762bff28be91a1f0f5421b7235 (P0.S2.T1 scaffold commit)
- notes: CMSIS pins verified v6.4.0 / v1.2.10; startup is per-device (gcc/startup_stm32f746xx.s); memory map values PROVISIONAL pending datasheet verification

## P0.S1.T2 — workspaces repo + stm32/ workspace
- date: 2026-11-08
- outcome: done (environment work, main-agent executed — deviation recorded in handoff)
- tests: image build ×2 green (baked cross-compile smoke), container smoke: gcc 13.2.1 cross-compile, OpenOCD 0.12.0, mounts + marker verified
- handoff: tmp/handoff/P0.S1.T2.md
- commit: n/a (environment, outside the project repo)
- notes: run.sh hardened twice (TTY, bash -c dispatch); GitHub push target awaits lead

## P0.S3.T1 — base library ws-error-embedded-c (workshop)
- date: 2026-11-08
- outcome: done
- tests: standalone host build clean (-Wall -Wextra -Werror); ctest 1/1; "error_test: 53 checks, 0 failures" (verified independently by main agent too); external consumer include compiles
- handoff: tmp/handoff/P0.S3.T1.md
- commit: 083bf171ae184840b2c95aa3f8e35ab394d52050
- notes: promotion to ws-base-libs BLOCKED on org creation (lead action); /tmp does not persist across executor tool calls — verify in single combined commands

## P0.S4.T1 — ws-hal-stm32f7-embedded-c: rcc + gpio (workshop)
- date: 2026-11-08
- outcome: done
- tests: standalone ctest 2/2 — gpio_test 53 checks, rcc_test 59 checks, 0 failures (main agent independently verified 2/2 out-of-tree); external include check OK; CMSIS-stub syntax pass caught+fixed missing stddef.h
- handoff: tmp/handoff/P0.S4.T1.md
- commit: 4443ae8f59e104c38276405acd978f55075ff025
- notes: registers only in src/; test seams behind WS_HAL_STM32F7_HOST_FAKE in public headers (documented deviation — fixed 10-file surface); VERIFY note: memory map/clock tree provisional until pin-map verification

## P0.S3.T2 — base library ws-bus-embedded-c (workshop)
- date: 2026-11-08
- outcome: done
- tests: standalone ctest 1/1 — "bus_test: 158 checks, 0 failures" (main agent independently verified green out-of-tree); external include check OK
- handoff: tmp/handoff/P0.S3.T2.md
- commit: 23b67ecee22086c9478f1b8683b66f3e0d62d10f
- notes: static-only allocation; publish_from_isr never runs handlers; time source injected (steerable fake in tests); promotion to ws-base-libs blocked on org creation

## P0.S2.T2 — canonical scripts + CI workflow
- date: 2026-11-08
- outcome: done-with-notes
- tests: dual-path verification green (host + container re-entry): build.sh debug/release, test.sh host tier; lint 0 findings; bash -n all; CI YAML parsed; cache-guard fix verified (stale CMakeCache wiped + reconfigured per environment)
- handoff: tmp/handoff/P0.S2.T2.md
- commit: da1c7d4df35e35dc17ff808a4eecfe922cff5107
- notes: container root-ownership bug found+fixed in run.sh (--user mapping) — environment fix by main agent; LEAD DECISIONS pending: format policy (.clang-format vs reformat), ci.yml OWNER placeholder

## P0.S4.T2 — ws-hal-stm32f7-embedded-c: timebase + uart console
- date: 2026-11-08
- outcome: done-with-notes
- tests: standalone ctest 4/4 green (gpio 53, rcc 59, timebase 26→27 after fix, uart) — main agent independently verified; register discipline holds (prose-only mentions outside src/); app_main hello path wired; README extended. Two defects found in review and fixed: missing <stddef.h> in fake/timebase_fake.c; timebase_test accumulation assertion vs fake semantics.
- handoff: tmp/handoff/P0.S4.T2.md (executor report pending — acceptance based on main-agent verification battery)
- commit: e1b31a81a93f3e62d5e8449b8f7745446c1ce64a
- notes: on-target flash + console hello ESCALATED to the bench (lead) — gate-4 item; VERIFY notes carry provisional clock/memory values

## P0.S4.T2 (remediation & gate close) — Phase 0 spec reconciliation, blocker fixes, sim harness, GitHub publish & bench verification
- date: 2026-11-24
- outcome: done
- tests: build.sh all (host-debug/host-release/target-debug/target-release, target-release flash 9688 B / RAM 4504 B), test.sh (Unity + standalone base libs + clean-CI FetchContent offline check), lint.sh (0 findings), format.sh --check (clean), reflow_sim --demo & interactive REPL, on-target flash + reset + disconnect/reconnect VCP "reflow_oven: hello world" on STM32F746G-DISCO (gates 1–4 green)
- handoff: docs/gates/phase_0_gate.md
- commit: main (pushed to origin)
- notes: reconciled specs (incl. ws-workspaces org model); hardened ws-error/ws-bus/ws-hal-stm32f7 (216 MHz PLL w/ bit-29 RMW, TIM2 64-bit timebase, USARTv2 ICR ORE clear, fpv5-sp-d16, heap link ban) and published v0.1.0 to ws-base-libs; published ws-workspaces/stm32 v0.1.0 and ws-tools; removed libs/base/ workshop copies; installed /etc/udev/rules.d/49-stlink.rules for ST-Link/V2-1 PID 3752.
