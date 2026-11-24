# breadboard_wiring.md — Pin-to-Pin Wiring Guide (`reflow_oven`)

**Date:** 2026-11-24 · **Task:** `P1.S1.T3` · **Schematics:** `hardware/schematics/power_chain.kicad_sch`, `hardware/schematics/control_side.kicad_sch` · **Pin authority:** `hardware/wiring/pin_map.md` (VERIFIED)

> **Scope:** Text-reviewable pin-to-pin wiring reference for Stage S1.2 breadboard build & staged energising.
> **H3 Safety Rule:** Build and verify **Part B (Low-Voltage Buck)** and **Part C (Control Side)** first on a bench supply / isolated 12 V rail before wiring **Part A (H3 Mains)** in `P1.S2.T2`.

---

## 1. Component Pinout Quick Reference (Verified Against `$WS_ROOT/ws-docs/`)

### `U2` — LM2596TV-ADJG (`TO-220-5`, looking at front marked face, leads down)
| Pin | Name | Connection |
|---|---|---|
| 1 | `VIN` | `+12V` (with `C1 = 470 µF / 25 V` electrolytic directly to Pin 3 `GND`) |
| 2 | `OUT` | `SW_NODE` → Cathode of `D1` (`1N5824`) + `L1` (`47 µH / 3 A`) pin 1 |
| 3 | `GND` | `GND` (star ground point for `C1-`, `D1` anode, `C2-`, `R1` bottom) |
| 4 | `FB` | Junction of `R2 (3.09 kΩ 1%)` from `+5V`, `C4 (10 nF)` from `+5V`, and `R1 (1.00 kΩ 1%)` to `GND` |
| 5 | `ON/OFF` | `GND` (always enabled per `lm2596_datasheet.pdf` p. 8) |

### `Q1` — BC547B (`TO-92`, looking at **flat face**, leads down, left → right — `bc547_datasheet.pdf` p. 1)
| Pin | Name | Connection |
|---|---|---|
| 1 (left) | **Collector (`C`)** | `SSR_CTRL_N` → `J2` pin 2 (`D2410PG` terminal `4 (-)`) + cathode of status LED `D1` |
| 2 (middle) | **Base (`B`)** | Junction of `R1 (2.2 kΩ)` from `PI2 (D8)` and `R2 (10 kΩ)` pull-down to `GND` |
| 3 (right) | **Emitter (`E`)** | `GND` |

### `U1` (Power Sheet) — Crydom/Sensata `D2410PG` SSR (`d2410pg_datasheet.pdf`)
| Terminal | Side | Class | Connection |
|---|---|---|---|
| `1` (`AC1`) | Output | **H3** | `L_FUSED` (from fuse `F1` pin 2) |
| `2` (`AC2`) | Output | **H3** | `L_SWITCHED` → Thermal cut-out `K1` pin 1 |
| `3` (`+` DC) | Control | **H1/H2** | `+12V` (from `PS1` `+12V` via `J6`/`J4` → `J2` pin 1) |
| `4` (`-` DC) | Control | **H1/H2** | `SSR_CTRL_N` (from `Q1` Collector via `J2` pin 2) |

### `PS1` — Delta `PMT-12V35W2BA` (`pmt-35w_spec.pdf`)
| Terminal | Class | Connection |
|---|---|---|
| `L` | **H3** | `L_FUSED` (from fuse `F1` pin 2) |
| `N` | **H3** | `MAINS_N` (Neutral from `J1` pin 2) |
| `FG` / `⏚` | **H3** | `MAINS_PE` (Protective Earth star lug `J3` + `J1` pin 3) |
| `-V` | **H2** | `GND` (secondary 0 V reference) |
| `+V` | **H2** | `+12V` (12.0 VDC, 2.9 A max) |

---

## 2. Part A — H3 Mains & Heater Wiring (`power_chain.kicad_sch`, `P1.S2.T2` ONLY)

> **Wire gauge & insulation:** ≥ 1.0 mm² (18 AWG) 300/500 V mains-rated cable for inlet/PSU; **high-temperature fiberglass/silicone wire** (≥ 200 °C rated, ≥ 1.0 mm²) for heater/cut-out inside oven cavity. **Maintain ≥ 10 mm separation** from all Part B/C wiring.

| Net Name | From (Ref.Pin) | To (Ref.Pin) | Color (NZ AS/NZS) | Notes |
|---|---|---|---|---|
| `MAINS_L` | `J1.1` (Mains Inlet Live) | `F1.1` (IP2X Fuse Holder In) | Brown | Keep shortest possible; strain relief at `J1` |
| `L_FUSED` | `F1.2` (Fuse Out) | `U1.1` (`D2410PG AC1`) & `PS1.1` (`PMT L`) | Brown | Ceramic slow-blow `T6.3A`/`T8A` 250 VAC |
| `L_SWITCHED` | `U1.2` (`D2410PG AC2`) | `K1.1` (Thermal Cut-Out In) | Brown (high-temp) | Mount `U1` on heatsink with thermal paste |
| `L_HEATER` | `K1.2` (Thermal Cut-Out Out) | `J2.1` (Oven Heater Element +) | Brown (high-temp) | `K1` mounted directly to heater block/chamber |
| `MAINS_N` | `J1.2` (Mains Inlet Neutral) | `J2.2` (Oven Heater Return) & `PS1.2` (`PMT N`) | Blue | Insulated crimp lugs |
| `MAINS_PE` | `J1.3` (Mains Inlet Earth) | `J3.1` (Oven Metal Chassis), `J3.2` (Enclosure), `PS1.3` (`PMT FG`) | Green/Yellow | M4 ring lugs + star lock-washers; verify `< 0.1 Ω` |

---

## 3. Part B — H2 12 V → 5 V LM2596 Buck Wiring (`power_chain.kicad_sch`, `P1.S2.T1`)

> **Layout rule (LM2596 switching loop):** Keep `C1`, `U2`, `D1`, `L1`, and `C2` tight together with short, thick jumper leads (≥ 22 AWG solid) and a single star `GND` node at `U2.3`/`C1-`/`D1-A`/`C2-` to minimize switching ripple.

| Net Name | From (Ref.Pin) | To (Ref.Pin) | Wire Color | Notes |
|---|---|---|---|---|
| `+12V` | `PS1.4` (`+V`) | `C1.1 (+)`, `U2.1 (VIN)`, `J6.1` (to Control Side `J4.1`) | Red | Verify `+12.0 V` before connecting `U2` |
| `GND` | `PS1.5` (`-V`) | `C1.2 (-)`, `U2.3 (GND)`, `U2.5 (ON/OFF)`, `D1.2 (Anode)`, `C2.2 (-)`, `C3.2`, `R1.2`, `J4.2`, `J6.2` | Black | Single star ground node |
| `SW_NODE` | `U2.2 (OUT)` | `D1.1 (Cathode)` & `L1.1` (`47 µH`) | Yellow | Short heavy lead (high-di/dt node) |
| `+5V` | `L1.2` (`47 µH`) | `C2.1 (+)`, `C3.1`, `R2.1 (3.09 kΩ)`, `C4.1 (10 nF)`, `J4.1` (to DISCO `JP2`) | Orange | **Verify `5.03 V ± 0.15 V` unloaded BEFORE wiring to `JP2`!** |
| `FB_5V` | `U2.4 (FB)` | `R2.2 (3.09 kΩ)`, `C4.2 (10 nF)`, `R1.1 (1.00 kΩ)` | White | Route away from `L1` / `SW_NODE` |

---

## 4. Part C — H1 Control-Side Wiring (`control_side.kicad_sch`, `P1.S2.T1`)

### C1. Board Power & Jumper Setup (STM32F746G-DISCO — UM1907 Rev 8 §6.4–§6.5)
- Move **`JP1`** jumper on STM32F746G-DISCO to **`5V ext`** position (when running off LM2596; leave on `5V link` ONLY when running standalone from ST-Link USB with `J4` disconnected).
- Connect `power_chain J4.1 (+5V)` → `control_side J3.1` → **STM32F746G-DISCO `JP2` `+5V` pin**.
- Connect `power_chain J4.2 (GND)` → `control_side J3.2` → **STM32F746G-DISCO `JP2` `GND` pin** (common ground with `CN6.6`/`CN6.7`).
- **Power-up order (UM1907 §6.5):** Power external 5 V FIRST (confirm red LED `LD2` lights), THEN plug ST-Link USB cable into PC.

### C2. MAX31855K Eval Board ↔ STM32F746G-DISCO (`SPI2`, **3.3 V ONLY**)
| Net Name | STM32F746G-DISCO Header / Pin | MCU Pin | MAX31855 Eval (`U2`) | Extra Component | Wire Color |
|---|---|---|---|---|---|
| `+3V3` | `CN6` pin 4 (`+3V3`) | 3.3 V rail | `VCC` (Pin 1) | `C1 = 100 nF` to `GND`; `R3 = 10 kΩ` top | Red (3.3 V) |
| `GND` | `CN6` pin 6 (`GND`) | GND | `GND` (Pin 2) | `C1` bottom | Black |
| `SPI2_SCK` | `CN7` pin 6 (`D13`) | `PI1` (AF5) | `SCK` (Pin 3) | *(shared with on-board `LD1`)* | Yellow |
| `SPI2_MISO` | `CN7` pin 5 (`D12`) | `PB14` (AF5) | `SO` (Pin 5) | — | Green |
| `MAX_CS_N` | `CN7` pin 3 (`D10`) | `PA8` (GPIO) | `CS` (Pin 4) | `R3 = 10 kΩ` pull-up to `+3V3` | Blue |
| `TC_POS` | — | — | `T+` (Pin 6) | `C2 = 10 nF` across `T+`/`T-` | Yellow (K-type Chromel `+`) |
| `TC_NEG` | — | — | `T-` (Pin 7) | `C2 = 10 nF` across `T+`/`T-` | Red (K-type Alumel `-`) |

### C3. Low-Side NPN SSR Driver (`PI2` → `BC547B` → `D2410PG` Pins 3/4)
| Net Name | From | To | Component / Value | Wire Color |
|---|---|---|---|---|
| `SSR_DRV_GPIO` | `CN7` pin 1 (`D8`, MCU **`PI2`**) | `R1.1` | `R1 = 2.2 kΩ` (1/4 W 1%) | Purple |
| `Q1_BASE` | `R1.2` | `Q1.2` (`BC547B` Base) & `R2.1` | `R2 = 10 kΩ` pull-down to `GND` (fail-safe) | White |
| `GND` | `R2.2` & `Q1.3` (`BC547B` Emitter) | Common `GND` (`CN6.7` / `J4.2`) | — | Black |
| `+12V` | `power_chain J6.1` (`+12V`) | `R4.1 (1.0 kΩ)` & `J2.1` (`D2410PG` terminal `3 (+)`) | — | Red (12 V) |
| `LED_A` | `R4.2 (1.0 kΩ)` | `D1.1` (Amber LED Anode) | Status indicator (~10 mA) | Orange |
| `SSR_CTRL_N` | `Q1.1` (`BC547B` Collector) | `D1.2` (LED Cathode) & `J2.2` (`D2410PG` terminal `4 (-)`) | Low-side switched sink (7–12 mA) | Grey |

---

## 5. Pre-Power Unpowered Checks & Staged Energising Sequence (Feeds `P1.S2.T1`)

1. **Unpowered continuity & short checks (DMM on Ω / beep, ALL power disconnected):**
   - Verify NO short (`> 1 kΩ`) across `+12V ↔ GND`, `+5V ↔ GND`, `+3V3 ↔ GND`.
   - Verify `Q1` pinout (`1=C, 2=B, 3=E`) and `R2 = 10 kΩ` measured from `Q1` Base to `GND`.
   - Verify `MAX31855 VCC` connects to `CN6.4 (+3V3)` and has **zero** continuity to `+5V` or `+12V`.
   - Verify `D1` Schottky catch diode (`1N5824`) polarity: banded **Cathode** on `U2.2 (OUT)`, **Anode** on `GND`.
2. **Stage 1 — 12 V rail only (`U2` disconnected or current-limited bench supply @ 12 V / 0.5 A):**
   - Confirm `12.0 V ± 0.3 V` across `C1`; verify correct polarity.
3. **Stage 2 — LM2596 5 V buck unloaded (`J4` disconnected from STM32F746G-DISCO):**
   - Power `U2` from 12 V; measure `J4.1` to `J4.2`: must read **`5.03 V ± 0.15 V`** (4.88–5.18 V) with `< 100 mV` ripple. Do **NOT** connect STM32F746G-DISCO if outside `4.75–5.25 V`!
4. **Stage 3 — Board + H1 Control Side (`U1` SSR AC side still disconnected!):**
   - Set `JP1` to `5V ext`, connect `J4` to `JP2`, energize 5 V → verify red `LD2` ON and `CN6.4` = `3.30 V ± 0.10 V`.
   - Hold STM32 RESET button → verify SSR status LED `D1` stays **OFF** and `J2` voltage (`+12V` to `SSR_CTRL_N`) is `< 0.2 V`.
   - Apply temporary `3.3 V` test drive to `R1.1` (with `PI2` disconnected) → verify `D1` lights cleanly and `J2.1–J2.2` measures `~11.8 V` (BC547B saturated, `Vce < 0.2 V`); release jumper → `D1` immediately turns OFF.
5. **Stage 4 — H3 Mains & Oven Wiring (`P1.S2.T2`):**
   - Proceed ONLY after `hardware/safety/hazard_analysis.md` §5 is signed by the lead and `F1`/`K1` are on hand.
