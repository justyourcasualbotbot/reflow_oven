# fail_safe_record.md — Reflow Oven Controller (`reflow_oven`)

**Date:** 2026-11-24 · **Task:** `P1.S1.T2` · **Authority:** `docs/hardware_tech_spec.md` §3 (Fail-Safe Rules 1–6) · **Companion:** `hardware/safety/hazard_analysis.md`

> **Amended 2026-12-26 (`P3.S1.T2`), re-reviewed and approved by the Project Lead 2026-12-26 (recorded per explicit chat approval).** Changed: Rule 1 and Rule 3 firmware contracts, the SSR rows and trip time in §2, and the active board pin. Active board: `NUCLEO-F767ZI`, SSR pin **`PF12`** (CN7.20 / D8). `PI2` below is the same signal on the `STM32F746G-DISCO`.

---

## 1. Fail-Safe Rules Traceability (`hardware_tech_spec.md` §3)

| Rule # | Spec Requirement | Hardware Realization (Physical Refs) | Firmware Contract (Software Owner) | Verification Step |
|---|---|---|---|---|
| **Rule 1** | De-energise is the safe state; outputs default OFF during reset, boot, and firmware crash. | `PI2` (Arduino D8, CN7 pin 1) resets to Hi-Z floating input (unlike `PB4`/`NJTRST`, which was rejected due to RM0385 internal reset pull-up). External **`R2 = 10 kΩ`** pulls `Q1` (`BC547B`) Base strictly to `GND` (0.00 V) → `Q1` OFF → `U1` (`D2410PG`) input = 0 V → heater de-energised. | `ws_board` alone owns the pin and drives it LOW at init. `heater_output` starts inhibited and only `safety_monitor` can release it. CPU fault handlers drive the pin LOW, then reset. The hardware watchdog (IWDG, 1 s nominal, 0.68–1.89 s real) resets a hung MCU, which returns the pin to Hi-Z. **`R2` alone does not cover a crash:** it cannot override a pin the MCU is still driving HIGH. **Not covered: a debugger halt.** OpenOCD freezes the IWDG while halted, so never attach a debugger with mains connected. | `P1.S2.T1`: hold RESET / power-cycle controller and verify `D1` LED stays OFF and `U1` pins 3–4 measure < 0.2 V (well below `1.0 V` must-turn-off spec). `P3.S1.T2`: `target-drill` build shows `D1` go OFF after a forced hang and a forced CPU fault. |
| **Rule 2** | Loss of a sensor or control signal drives the safe state, never holds the last state. | Disconnected `PI2` jumper wire → `R2 (10 kΩ)` immediately pulls `Q1` Base to `GND` → SSR OFF. Open/shorted thermocouple → MAX31855 sets `OC`/`SCG`/`SCV` fault flags. | `temp_sampling` classifies `SENSOR_OPEN`/`SENSOR_SHORT`/`SENSOR_NOISE`; `safety_monitor` enforces `F1` (sensor fault), `F2` (stale sample), `F5` (control stall) and forces heater OFF. | `P1.S2.T1` (pull `PI2` jumper while driven → `D1` drops OFF immediately); `P2` F1/F2/F5 host + bench tests. |
| **Rule 3** | H3 single-fault rule: one component failure must not create a hazard. | **SSR shorted (`U1`):** `K1` thermal cut-out (250–300 °C, ≥ 10 A 250 VAC, series with heater) physically opens mains.<br>**Mains short / PSU fault:** `F1` 5×20 ceramic slow-blow 250 VAC fuse opens Live.<br>**Isolation fault:** `PS1` (4.0 kVAC) + `U1` (4.0 kVrms) + PE bond `J3`. | `safety_monitor` independently monitors `OVERTEMP` (`F4`), `RUNAWAY_DETECTED` (`F3`), `NO_TEMP_RISE` (`F15`) and `UNCOMMANDED_HEAT` (`F16`) in the main loop today, moving to its own FreeRTOS task (highest app priority 5) in Phase 3, with no shared mutable state with `oven_control`. | `P1.S2.T2`: heat-gun trip test on `K1`, unpowered short & fuse check, PE continuity < 0.1 Ω. |
| **Rule 4** | H3 physical disconnect without tools; live work only on de-energised, verified hardware. | Mains cordset plug (`J1`, NZ AS/NZS 3112 3-pin plug) stays unobstructed and within arm's reach at all times; switched wall outlet provides secondary disconnect. | No software lockout can inhibit physical unplug (`testing_spec.md` F11). | `P1.S2.T2` physical layout inspection before first mains connection. |
| **Rule 5** | H3 mains mechanical & earthing protection: verified PE bonding, strain relief, creepage/clearance. | `J3` M4 ring lugs + star lock-washers bond PE to oven metal chassis + `PS1` FG/PE; `J1` cable gland provides mechanical strain relief; IP2X fuse holder cover (`F1`) & `PS1` terminal cover installed; ≥ 10 mm physical separation between H3 and H1/H2 harnesses (exceeds AS/NZS 62368-1 6.4 mm reinforced creepage). | n/a (pure hardware/mechanical). | `P1.S2.T2`: DMM PE continuity < 0.1 Ω to all exposed metal parts, tug test on cordset strain relief, visual spacing check. |
| **Rule 6** | Firmware-controlled interlocks always have a named hardware backstop; firmware is never the sole H2/H3 mitigation. | Every firmware thermal/control interlock (`F1`–`F5`) is backed by physical series thermal cut-out **`K1`** (for over-temperature/runaway) and **`F1`** ceramic mains fuse (for overcurrent). | `safety_monitor` + `oven_control` documented as secondary/operational defense; never cited as sole H3 mitigation. | Design review (`P1.S1.T2`) + `K1` trip test (`P1.S2.T2`) + F1–F5 suite (`P2`). |

---

## 2. Single-Fault Failure Mode Matrix

| Component | Plausible Single Fault | System Effect | Physical Backstop / Safe Outcome |
|---|---|---|---|
| `U1` (D2410PG SSR) | Output SCR fails shorted (ON) | Heater remains powered despite `PI2 = 0` | `K1` thermal cut-out opens mains at 250–300 °C; firmware raises `UNCOMMANDED_HEAT` (30 °C rise within 2 minutes, checked from 60 s after switch-off) or `OVERTEMP`. Firmware cannot stop this heat; only `K1` can. |
| `U1` (D2410PG SSR) | Output fails open (OFF) | Heater cannot heat | Safe state (cold); firmware raises `NO_TEMP_RISE` after 60 s at ≥ 80 % duty. |
| `Q1` (BC547B) | Fails C–E shorted | `U1` input energized continuously | Same as SSR shorted: `K1` opens mains; `D1` amber LED stays lit visibly even when MCU commands OFF. |
| `Q1` (BC547B) | Fails open / `R1` open | `U1` cannot turn ON | Safe state (OFF). |
| `R2` (10 kΩ pull-down) | Fails open while MCU running | MCU push-pull output still drives `PI2` LOW/HIGH | Only vulnerable during reset if `R2` is simultaneously open; mitigated by visual `D1` check and solid solder/breadboard seating. |
| `PS1` (PMT-12V35W2BA) | Output lost (0 V) or OCP/OTP trip | Both `+12V` and `+5V` drop to 0 V | `U1` loses DC drive → SSR immediately turns OFF (safe state). |
| `U2` (LM2596) | Output lost (0 V) | MCU powers down; `PI2` Hi-Z | `R2` holds `Q1` Base at 0 V → SSR OFF even if `+12V` stays live! |
| `K1` (Thermal cut-out) | Opens on over-temp | Heater circuit physically broken | Oven cools safely; manual-reset button prevents unintended auto-restart. |
| `U2` (MAX31855) / Probe `J1` | Thermocouple opens or shorts | MAX31855 sets `OC`/`SCG`/`SCV` bit | `temp_sampling` → `safety_monitor` drives the SSR pin LOW within ≤ 200 ms (100 ms sample period + 100 ms monitor period). |

---

## 3. To-Procure Safety & Storage Items (`docs/procurement.md`)

All 13 on-hand component datasheets are verified present in `$WS_ROOT/ws-docs/` (`TO_COLLECT.md` COMPLETE). The three to-procure items below must be selected, ordered, and have their datasheets placed in `$WS_ROOT/ws-docs/` before `P1.S2.T2` (oven modification):

| Ref | Part | Mandatory Safety / Electrical Spec | BOM Placeholder MPN | Status |
|---|---|---|---|---|
| `K1` | Thermal cut-out | 250–300 °C trip, ≥ 10 A / 250 VAC, manual-reset preferred (or one-shot thermal fuse) | `TO_PROCURE_THERMAL_CUTOUT_250_300C_10A` | Awaiting lead selection (`docs/procurement.md` §1) |
| `F1` | Mains fuse + IP2X holder | 5×20 mm **ceramic** slow-blow (T), 250 VAC, rated to oven label (T6.3 A @ 1200 W / T8 A @ 1500 W) + finger-safe panel holder | `TO_PROCURE_5x20_CERAMIC_SLOW_BLOW` | Awaiting lead selection (`docs/procurement.md` §2) |
| — | microSD card | 8–32 GB High-Endurance / Industrial, FAT32 (for Phase 4 profiles/logs; on-board `CN3` slot) | *(not on P1 schematics; plugs into STM32F746G-DISCO `CN3`)* | Awaiting lead selection (`docs/procurement.md` §3) |
