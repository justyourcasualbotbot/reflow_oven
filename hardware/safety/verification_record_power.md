# verification_record_power.md — Breadboard Power & Control Verification (`P1.S2.T1`)

**Status:** **PENDING BENCH MEASUREMENTS (lead execution required — agents never fabricate measurements)** · **Task:** `P1.S2.T1` · **Authority:** `docs/hardware_tech_spec.md` §6 (Steps 1–3) · **Wiring ref:** `hardware/wiring/breadboard_wiring.md`, `hardware/wiring/pin_map.md`

> **Energising Gate Rule (`hardware_tech_spec.md` §6):** Never apply power to a stage before every predecessor check passes and is recorded with actual measured values. First power is always current-limited and observed. **Do NOT connect H3 mains oven wiring (`P1.S2.T2`) during this task.**

---

## 0. Bench Environment & Instruments Used

| Field | Value (fill in at bench) |
|---|---|
| Date | `____-__-__` |
| Technician / Lead | `__________________________` |
| DMM model | `__________________________` |
| Bench supply (for Stage 1–3 current-limited test) | `__________________________` *(e.g. 12.0 V, 0.5 A current limit)* |
| Ambient temperature | `____ °C` |
| `hardware/safety/hazard_analysis.md` §5 desk review signed? | `[ ] YES` *(mandatory before proceeding)* |

---

## 1. Step 1 — Unpowered Inspection, Continuity, Shorts & Polarity

**All power sources unplugged (`J1` disconnected, USB disconnected, bench supply OFF).**

| # | Check | Probe Points | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| U1 | `+12V` to `GND` resistance | `C1.1 (+)` ↔ `C1.2 (-)` | `> 1 kΩ` (rises as `C1` charges; no dead short) | `________ Ω` | `[ ]` |
| U2 | `+5V` to `GND` resistance | `J4.1 (+5V)` ↔ `J4.2 (GND)` | `> 1 kΩ` (no dead short; `R1+R2 = 4.09 kΩ`) | `________ Ω` | `[ ]` |
| U3 | `+3V3` to `GND` resistance (MAX31855 disconnected) | `CN6.4 (+3V3)` ↔ `CN6.6 (GND)` | `> 500 Ω` (no short) | `________ Ω` | `[ ]` |
| U4 | MAX31855 power isolation from 5 V / 12 V | `U2.1 (VCC)` ↔ `+5V` and `+12V` | Open circuit (`> 100 kΩ`) — **MAX31855 is 3.3 V ONLY** | `________ Ω` | `[ ]` |
| U5 | LM2596 feedback divider resistors | `R1` (`FB`↔`GND`) / `R2` (`+5V`↔`FB`) | `R1 = 1.00 kΩ ± 2%`, `R2 = 3.09 kΩ ± 2%` | `R1=____ / R2=____` | `[ ]` |
| U6 | LM2596 `ON/OFF` strapped ON | `U2.5 (ON/OFF)` ↔ `U2.3 (GND)` | `< 1 Ω` | `________ Ω` | `[ ]` |
| U7 | Schottky diode `D1` (`1N5824`) polarity | DMM diode mode: `GND` (red) → `SW_NODE` (black) | `0.15–0.45 V` forward; reverse `OL` (banded cathode on `U2.2 OUT`) | `Fwd=____ V / Rev=____` | `[ ]` |
| U8 | Bulk capacitor polarity (`C1` 470 µF, `C2` 220 µF) | Visual check of negative stripe | Striped `-` leads strictly on `GND` | `Verified visually` | `[ ]` |
| U9 | `Q1` (`BC547B`) pinout & fail-safe pull-down `R2` | `Q1` flat face: `1=C, 2=B, 3=E`; DMM `Q1.B` ↔ `GND` | `R2 = 10.0 kΩ ± 2%`; `Q1.E` ↔ `GND < 1 Ω` | `R2=____ kΩ` | `[ ]` |
| U10 | `PI2` (`CN7.1 / D8`) to `Q1` Base series resistor | `CN7.1 (D8)` ↔ `Q1.2 (B)` | `R1 = 2.20 kΩ ± 2%` | `R1=____ kΩ` | `[ ]` |
| U11 | MAX31855 `CS` pull-up `R3` | `CN7.3 (D10 / PA8)` ↔ `CN6.4 (+3V3)` | `R3 = 10.0 kΩ ± 2%` | `R3=____ kΩ` | `[ ]` |
| U12 | STM32F746G-DISCO `JP1` jumper position | Visual check on board silkscreen | **`JP1` on `5V ext`** before feeding `JP2` (UM1907 §6.4) | `JP1 = ________` | `[ ]` |

---

## 2. Step 2 — Staged Energising (Current-Limited, Rails Before Loads)

### Stage 2A — 12 V Rail Only (`U2` LM2596 disconnected / isolated)
- Supply source: `[ ] Current-limited bench supply (12.0 V, 0.5 A limit)` or `[ ] PMT-12V35W2BA (after H3 primary check — bench supply preferred first)`

| # | Check | Probe Points | Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| P1 | 12 V rail voltage | `+12V` (`C1.1`) ↔ `GND` (`C1.2`) | `12.00 V ± 0.30 V` (`11.70–12.30 V`) | `________ V` | `[ ]` |
| P2 | Idle current (no loads) | Bench supply readout | `< 20 mA` (if using PMT: green DC OK LED ON) | `________ mA` | `[ ]` |

### Stage 2B — LM2596 5 V Buck Unloaded (`J4` **DISCONNECTED** from STM32F746G-DISCO `JP2`)
- **CRITICAL GATE:** Do **NOT** connect `J4` to `JP2` unless `P3` reads inside `4.88–5.18 V`!

| # | Check | Probe Points | Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| P3 | Unloaded `+5V` output | `J4.1 (+5V)` ↔ `J4.2 (GND)` | **`5.03 V ± 0.15 V`** (`4.88–5.18 V`) | `________ V` | `[ ]` |
| P4 | Unloaded `+5V` AC ripple (DMM AC mV or scope) | `J4.1` ↔ `J4.2` | `< 100 mV` | `________ mV` | `[ ]` |
| P5 | Buck quiescent input current (unloaded) | 12 V supply readout | `< 30 mA` | `________ mA` | `[ ]` |
| P6 | Thermal check (`U2`, `L1`, `D1` after 2 min) | Finger / IR thermometer | Ambient / cool (`< 40 °C`) | `________ °C` | `[ ]` |

### Stage 2C — STM32F746G-DISCO + H1 Control Side (**SSR AC Terminals 1–2 Unconnected!**)
- Power OFF 12 V → confirm `JP1 = 5V ext` → connect `J4` to `JP2` → raise bench supply current limit to `1.0 A` → power ON 12 V **FIRST** (UM1907 §6.5) → verify red `LD2` ON → connect ST-Link USB if monitoring.

| # | Check | Probe Points / Action | Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| P7 | Loaded `+5V` rail (DISCO running Phase 0 firmware) | `J4.1` ↔ `J4.2` | `4.85–5.20 V` (stable, no droop) | `________ V` | `[ ]` |
| P8 | Board `3.3 V` rail (before inserting MAX31855) | `CN6.4 (+3V3)` ↔ `CN6.6 (GND)` | `3.30 V ± 0.10 V` (`3.20–3.40 V`) | `________ V` | `[ ]` |
| P9 | Total 12 V supply current (DISCO idle, LCD off) | 12 V supply readout | `80–250 mA` typical (`< 500 mA`) | `________ mA` | `[ ]` |
| P10 | Phase 0 console still boots cleanly on external 5 V | `scripts/monitor.sh` + RESET button | Prints `reflow_oven: hello world` cleanly | `[ ] Observed` | `[ ]` |

---

## 3. Step 3 — Fail-Safe & SSR Low-Side Driver Functional Checks (AC Load Disconnected!)

*Connect `D2410PG` DC control terminals `3 (+)` and `4 (-)` to `J2` (leave AC terminals `1` and `2` completely unconnected!).*

| # | Test | Action | Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| F1 | **Fail-safe during MCU RESET** | Hold black RESET button on STM32F746G-DISCO | Amber LED `D1` **OFF**, `D2410PG` green LED **OFF**, `V(J2.1 − J2.2) < 0.2 V` (well below `1.0 V` must-turn-off) | `V_ssr = ______ V` | `[ ]` |
| F2 | **Fail-safe during running Phase 0 idle** | Release RESET (firmware running, `PI2` unconfigured/LOW) | `D1` **OFF**, `D2410PG` green LED **OFF**, `V(J2.1 − J2.2) < 0.2 V` | `V_ssr = ______ V` | `[ ]` |
| F3 | **Fail-safe on disconnected control wire** | Unplug `PI2` jumper at `CN7.1` | `Q1` Base measures `0.00 V`; `D1` & SSR stay **OFF** | `V_base = _____ V` | `[ ]` |
| F4 | **Active drive saturation check** | Briefly touch disconnected `R1.1` jumper to `CN6.4 (+3V3)` | `D1` **ON**, `D2410PG` green LED **ON**, `V_CE(Q1) < 0.25 V`, `V(J2.1 − J2.2) ≈ 11.7–12.0 V` | `V_ce=____ V / V_ssr=____ V` | `[ ]` |
| F5 | **Instant return to OFF** | Release `R1.1` from `+3V3` | `D1` & `D2410PG` green LED extinguish immediately; `V(J2.1 − J2.2) < 0.2 V` | `V_ssr = ______ V` | `[ ]` |
| F6 | **MAX31855 power check** | Power OFF, connect MAX31855 eval to `CN6.4 (+3V3)` + SPI2, power ON | `VCC` at MAX31855 = `3.30 V ± 0.10 V`; chip stays cool; `CS` (`PA8`) idles at `~3.3 V` via `R3` | `VCC=____ V / CS=____ V` | `[ ]` |

---

## 4. Deviations / As-Built Notes

Record any resistor/wiring tweaks here (and mirror to `hardware/notes/` + update schematics per `hardware_tech_spec.md` §4):
- `None recorded yet.`

---

## 5. Stage P1.S2.T1 Sign-Off

**Verified by (Project Lead):** `__________________________` · **Date:** `____-__-__` · **Result:** `[ ] PASS — READY FOR P1.S2.T2` / `[ ] HOLD`
