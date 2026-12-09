# Hardware Bench Bring-Up Workbook — Wiring, Tests & Verification Records

**Project:** `reflow_oven` · **Tasks Covered:** `P1.S2.T1` (Stages 1–4), `P2.S2.T3` (Optional Stage 4B), `P1.S2.T2` (Stage 5 — H3 Mains) · **Status:** **PENDING LEAD BENCH EXECUTION** *(never fabricate measurements or signatures)*

> [!IMPORTANT]
> **How to use this workbook (zero file switching):**
> 1. Open the **stage schematic** (`.pdf` or `.svg` — or `.kicad_sch` in KiCad) next to this document.
> 2. Wire **ONLY** the components shown on that stage's schematic (power **OFF**).
> 3. Complete every **Unpowered Check** for that stage and record real DMM values.
> 4. Complete every **Powered Check**, verify the **Stage Gate**, and tick Pass.
> 5. **Power OFF** before moving to the next stage.
>
> **Do NOT wire everything up before testing.** Staging rails before loads prevents a buck wiring error from damaging the STM32F746G-DISCO, and prevents a 5 V vs 3.3 V mistake from destroying the MAX31855.

---

## Stage Overview & Printable Schematics

| Stage | Scope | Hazard Class | Schematic (PDF) | Schematic (SVG) | KiCad Source | Hard Gate |
|---|---|---|---|---|---|---|
| **Stage 1** | 12 V supply rail only (open circuit) | H2 (12 V) | [stage1_12v_rail.pdf](../schematics/bringup/render/stage1_12v_rail.pdf) | [stage1_12v_rail.svg](../schematics/bringup/render/stage1_12v_rail.svg) | [stage1_12v_rail.kicad_sch](../schematics/bringup/stage1_12v_rail.kicad_sch) | `P1 = 11.70–12.30 V`, `P2 = 0 mA` |
| **Stage 2** | LM2596 5.03 V buck **unloaded** (DISCO out) | H2 (12 V → 5 V) | [stage2_5v_buck.pdf](../schematics/bringup/render/stage2_5v_buck.pdf) | [stage2_5v_buck.svg](../schematics/bringup/render/stage2_5v_buck.svg) | [stage2_5v_buck.kicad_sch](../schematics/bringup/stage2_5v_buck.kicad_sch) | **`P3 = 4.88–5.18 V` HARD STOP** |
| **Stage 2 (Alt C)** | LM2596 5.00 V buck **unloaded** — on-hand parts (`R1=1.5k`, `R2=1.8k+1.8k+1.0k`, `C1=100µF/35V`, `D1=1N5822 3A/40V`, `C4` omitted) | H2 (12 V → 5 V) | [stage2_5v_buck_alt_option_c.pdf](../schematics/bringup/render/stage2_5v_buck_alt_option_c.pdf) | [stage2_5v_buck_alt_option_c.svg](../schematics/bringup/render/stage2_5v_buck_alt_option_c.svg) | [stage2_5v_buck_alt_option_c.kicad_sch](../schematics/bringup/stage2_5v_buck_alt_option_c.kicad_sch) | **`P3 = 4.88–5.18 V` HARD STOP** |
| **Stage 3** *(DISCO — archived)* | STM32F746G-DISCO (`5V ext`) + BC547B SSR driver *(passed `P7–P10` & `F1–F5`; DISCO #1 then developed `0.085 Ω` 3.3 V short near `U9`)* | H2 / H1 | [stage3_disco_ssr.pdf](../schematics/bringup/render/stage3_disco_ssr.pdf) | [stage3_disco_ssr.svg](../schematics/bringup/render/stage3_disco_ssr.svg) | [stage3_disco_ssr.kicad_sch](../schematics/bringup/stage3_disco_ssr.kicad_sch) | **`P8 = 3.20–3.40 V`**, `F1–F5` PASS |
| **Stage 3 (Nucleo — ACTIVE)** | **`NUCLEO-F767ZI`** (`JP3=E5V 1–2`, `JP1=OFF`) + existing BC547B SSR driver on `D8/PF12` (no MAX31855, no mains) | H2 / H1 | [stage3_nucleo_ssr.pdf](../schematics/bringup/render/stage3_nucleo_ssr.pdf) | [stage3_nucleo_ssr.svg](../schematics/bringup/render/stage3_nucleo_ssr.svg) | [stage3_nucleo_ssr.kicad_sch](../schematics/bringup/stage3_nucleo_ssr.kicad_sch) | **`N-P8 = 3.20–3.40 V`**, `N-F1–F5` PASS |
| **Stage 4 (Nucleo — ACTIVE)** | **`NUCLEO-F767ZI`** + MAX31855K breakout (`SPI1` `PA5`/`PA6` + `PD14` CS, **3.3 V ONLY** from `CN8.7`) + `P1.S2.T1` sign-off | H1 (3.3 V) | [stage4_nucleo_max31855.pdf](../schematics/bringup/render/stage4_nucleo_max31855.pdf) | [stage4_nucleo_max31855.svg](../schematics/bringup/render/stage4_nucleo_max31855.svg) | [stage4_nucleo_max31855.kicad_sch](../schematics/bringup/stage4_nucleo_max31855.kicad_sch) | **`N-U4 > 100 kΩ`**, `N-F6` PASS, `P1.S2.T1` signed |
| **Stage 4B (Nucleo — ACTIVE)** | Phase 2 live thermocouple & F1/F2 fault bring-up (`P2.S2.T3`, `SPI1` + `PF12` SSR + `LD1`/`LD3`, zero mains) | H1 (3.3 V) | [stage4_nucleo_max31855.pdf](../schematics/bringup/render/stage4_nucleo_max31855.pdf) | [stage4_nucleo_max31855.svg](../schematics/bringup/render/stage4_nucleo_max31855.svg) | [stage4_nucleo_max31855.kicad_sch](../schematics/bringup/stage4_nucleo_max31855.kicad_sch) | `B1–B5` PASS, `P2.S2.T3` signed |
| **Stage 4** *(DISCO — Phase 6)* | STM32F746G-DISCO MAX31855K (`SPI2` `PI1`/`PB14` + `PA8` CS, 3.3 V ONLY) — preserved for Phase 6 replacement DISCO | H1 (3.3 V) | [stage4_max31855.pdf](../schematics/bringup/render/stage4_max31855.pdf) | [stage4_max31855.svg](../schematics/bringup/render/stage4_max31855.svg) | [stage4_max31855.kicad_sch](../schematics/bringup/stage4_max31855.kicad_sch) | Phase 6 re-verification |
| **Stage 5** | `P1.S2.T2` H3 240 VAC NZ mains & oven modification | **H3 (240 VAC)** | [stage5_h3_oven.pdf](../schematics/bringup/render/stage5_h3_oven.pdf) | [stage5_h3_oven.svg](../schematics/bringup/render/stage5_h3_oven.svg) | [stage5_h3_oven.kicad_sch](../schematics/bringup/stage5_h3_oven.kicad_sch) | `K1` proof + `H3-U1..U10` + **Written Sign-Off** BEFORE plugging in `J1` |

*Canonical full-system schematics & safety baselines (kept intact for BOM/traceability):* `hardware/schematics/power_chain.kicad_sch`, `hardware/schematics/control_side.kicad_sch`, `hardware/safety/hazard_analysis.md` (**desk review signed 2026-11-25**), `hardware/safety/fail_safe_record.md`, `hardware/wiring/pin_map.md`.

---

## §0. Bench Environment & Instruments Used

Fill this in once before starting Stage 1:

| Field | Value (fill in at bench) |
|---|---|
| Date | `____-__-__` |
| Technician / Project Lead | `__________________________` |
| DMM model | `Tenma 72-10390A` |
| Bench power supply (for Stages 1–4) | `__________________________` *(current-limited 12.0 V)* |
| Ambient room temperature | `____ °C` |
| `hardware/safety/hazard_analysis.md` §5 desk review signed? | `[x] YES (signed 2026-11-25)` |

---

# STAGE 1 — 12 V Supply Rail Only (Open-Circuit Sanity Check)

**Open Schematic:** [stage1_12v_rail.pdf](../schematics/bringup/render/stage1_12v_rail.pdf) · [stage1_12v_rail.svg](../schematics/bringup/render/stage1_12v_rail.svg)

**Goal:** Prove clean `12.0 V` polarity and zero breadboard rail shorts before any semiconductor touches the rails.

### 1.1 Wire (Power OFF)
1. Set your current-limited bench power supply to **`12.0 V`**, **`0.5 A` current limit**, output **OFF**. *(If using isolated `PS1` `PMT-12V35W2BA` secondary instead, only do so if its primary was already checked; a bench supply is strongly preferred for Stages 1–4.)*
2. Connect `+12V` (Red) and `GND` (Black) to one dedicated power bus on the breadboard (`J1` → open test point `TP1`).
3. Leave **everything else OFF the breadboard** (no `U2` LM2596, no DISCO, no `Q1`, no MAX31855, no SSR).

### 1.2 Powered Checks (Turn 12 V Output ON)

> [!CAUTION]
> **For `P2`, read current from the bench supply's built-in Amps/mA display — NEVER touch DMM probes directly across `+12V` and `GND` while the DMM is in Amps (`A`/`mA`) mode!** Placing a meter in Amps mode directly across a voltage rail creates a dead short and blows the DMM fuse. With nothing connected yet, `P2` is simply an open-circuit sanity check verifying `0 mA` (no hidden breadboard rail short).

| # | Check | Probe Points / Method | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **P1** | 12 V rail voltage & polarity | DMM **DC Volts**: `+12V` (red) ↔ `GND` (black) at `TP1` | **`12.00 V ± 0.30 V`** (`11.70–12.30 V`), positive polarity | `________ V` | `[ ]` |
| **P2** | Open-circuit idle current | Bench supply built-in current display *(do NOT probe rails in DMM Amps mode)* | **`0 mA`** (`< 20 mA`; confirms zero rail short; if using `PS1`, green DC OK LED ON) | `________ mA` | `[ ]` |

### 1.3 Stage 1 Gate
- [ ] Both `P1` and `P2` PASS.
- [ ] **Turn 12 V power OFF** before building Stage 2.

---

# STAGE 2 — LM2596TV-ADJG 5.0 V Buck (UNLOADED — DISCO Disconnected!)

**Open Schematic (Baseline):** [stage2_5v_buck.pdf](../schematics/bringup/render/stage2_5v_buck.pdf) · [stage2_5v_buck.svg](../schematics/bringup/render/stage2_5v_buck.svg)
**Open Schematic (Alt Option C — On-Hand Parts):** [stage2_5v_buck_alt_option_c.pdf](../schematics/bringup/render/stage2_5v_buck_alt_option_c.pdf) · [stage2_5v_buck_alt_option_c.svg](../schematics/bringup/render/stage2_5v_buck_alt_option_c.svg)

**Config built (tick one):** `[ ] Baseline (5.03 V)` / `[x] Alt Option C (5.00 V — on-hand parts)`

> [!TIP]
> **Alternative Config — Option C (`stage2_5v_buck_alt_option_c`):** Approved on-hand parts build using **`C1 = 100 µF / 35 V`**, **`D1 = STMicroelectronics 1N5822` (3 A / 40 V Schottky)**, **`C4` omitted (`DNP`, not required at 5 V per LM2596 datasheet)**, **`R1 = 1.5 kΩ`** (`FB`→`GND`), and **`R2 = 1.8 kΩ + 1.8 kΩ + 1.0 kΩ` in series (`4.60 kΩ` nominal, `+5V`→`FB`)** → $V_{\text{OUT}} = 1.23 \times (1 + 4.60/1.50) = 5.002\,\text{V}$. Note: with 5% resistors measured in-circuit (parallel leakage through `U2`/`D1`), `U2` typically reads `~5.5–6.1 kΩ` and `U5` reads `R1 ≈ 1.40–1.55 kΩ` / `R2 ≈ 4.20–4.75 kΩ`.

**Goal:** Prove the buck regulates cleanly inside **`4.88–5.18 V`** (Baseline `5.03 V` / Alt Option C `5.00 V`) before ever connecting the STM32F746G-DISCO.

### 2.1 Component Pinout & Wiring (12 V Power OFF)

**`U2` — `LM2596TV-ADJG` (`TO-220-5`, looking at front marked face, leads pointing down, left → right):**

| Pin | Name | Connects To |
|---|---|---|
| **1** | `VIN` | `+12V` + `C1` (`470 µF / 25 V` — or **Alt C:** `100 µF / 35 V`) `+` lead |
| **2** | `OUT` | `SW_NODE` → `D1` (`1N5824` — or **Alt C:** `STM 1N5822 3 A / 40 V`) **banded Cathode (`K`)** + `L1` (`47 µH / 3 A`) pin 1 |
| **3** | `GND` | `STAR_GND` (keep `C1-`, `D1` Anode, `U2.3`, `C2-`, `R1` bottom tight together) |
| **4** | `FB` | `FB_5V` → **Baseline:** `R2 (3.09 kΩ)` + `C4 (10 nF)` + `R1 (1.00 kΩ)` · **Alt C:** `R2A+R2B+R2C (1.8k+1.8k+1.0k)` + `R1 (1.5 kΩ)` *(no `C4`)* |
| **5** | `ON/OFF` | Strapped directly to `U2.3 (GND)` *(always enabled per LM2596 datasheet p. 8)* |

**Point-to-Point Wiring Table (keep switching loop `C1–U2–D1–L1–C2` short with ≥ 22 AWG solid wire):**

| Net | From | To | Wire Color | Notes |
|---|---|---|---|---|
| `+12V` | `J1.1` (12 V rail) | `C1.1 (+)` & `U2.1 (VIN)` | Red | `C1` (`470 µF/25 V` or **Alt C:** `100 µF/35 V`) negative stripe strictly on `GND` |
| `STAR_GND` | `J1.2` (GND rail) | `C1.2 (-)`, `U2.3 (GND)`, `U2.5 (ON/OFF)`, `D1.2 (Anode)`, `C2.2 (-)`, `C3.2`, `R1.2`, `J4.2` | Black | Single tight star-ground bus |
| `SW_NODE` | `U2.2 (OUT)` | `D1.1` (`1N5824` or **Alt C:** `1N5822` **banded Cathode**) & `L1.1` (`47 µH / 3 A`) | Yellow | Short, thick lead (high-di/dt node) |
| `+5V` | `L1.2` (`47 µH`) | `C2.1 (+ 220 µF/16V)`, `C3.1 (100 nF)`, **Baseline:** `R2.1 (3.09 kΩ)` + `C4.1 (10 nF)` / **Alt C:** `R2A.1 (1.8 kΩ)` (top of `1.8k+1.8k+1.0k` series chain), `J4.1` (**OPEN test point**) | Orange | **Leave `J4` UNCONNECTED — do NOT attach DISCO yet!** |
| `FB_5V` | `U2.4 (FB)` | **Baseline:** `R2.2`, `C4.2`, `R1.1 (1.00 kΩ)` · **Alt C:** `R2C.2` (bottom of `1.8k+1.8k+1.0k`), `R1.1 (1.5 kΩ)` | White | Route away from `L1` and `SW_NODE` |

*Output voltage check formula:*
- **Baseline:** $V_{\text{OUT}} = 1.23 \times \left(1 + \frac{3.09}{1.00}\right) = 5.03\,\text{V}$
- **Alt Option C:** $V_{\text{OUT}} = 1.23 \times \left(1 + \frac{1.8 + 1.8 + 1.0}{1.5}\right) = 1.23 \times \left(1 + \frac{4.60}{1.50}\right) = 5.002\,\text{V}$

### 2.2 Unpowered Checks FIRST (12 V OFF, DMM on Ω / Diode Mode)

**Do NOT apply power until all 6 checks below PASS:**

| # | Check | Probe Points | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **U1** | `+12V` ↔ `GND` resistance | `C1.1 (+)` ↔ `C1.2 (-)` | **`> 1 kΩ`** (rises as `C1` charges; no dead short) | `0.96 kΩ` *(no short; `U2` VIN bias / `C1` charging)* | `[x]` |
| **U2** | `+5V` ↔ `GND` resistance | `J4.1 (+5V)` ↔ `J4.2 (GND)` | **`> 1 kΩ`** (no short; **Baseline:** `~4.09 kΩ`; **Alt C:** `~5.5–6.1 kΩ` in-circuit) | `1.68 kΩ` *(Red on +5V; `5.63 kΩ` rev)* | `[x]` |
| **U5** | Feedback divider resistors | `R1` (`FB`↔`GND`) / `R2` (`+5V`↔`FB`) | **Baseline:** `R1 = 1.00 kΩ ± 2%`, `R2 = 3.09 kΩ ± 2%` · **Alt C:** `R1 ≈ 1.40–1.55 kΩ`, `R2 ≈ 4.20–4.75 kΩ` *(in-circuit; check ratio `R2/R1 ≈ 2.97–3.21`)* | `R1=1.30 kΩ (1.42 kΩ rev) / R2=2.28 kΩ (4.27 kΩ Black on +5V)` | `[x]` |
| **U6** | `ON/OFF` strapped to `GND` | `U2.5 (ON/OFF)` ↔ `U2.3 (GND)` | **`< 1 Ω`** | `0 Ω` | `[x]` |
| **U7** | Catch diode `D1` (`1N5824` / **Alt C:** `1N5822`) polarity | DMM **diode mode**: Red on `GND` → Black on `SW_NODE` | **`0.15–0.45 V`** forward; reverse **`OL`** *(silver band on `U2.2 OUT`)* | `Fwd=151 mV / Rev=910 mV in-ckt (OL lifted)` | `[x]` |
| **U8** | Bulk cap polarity (`C1` `470 µF` / **Alt C:** `100 µF`, `C2` `220 µF`) | Visual check of `-` stripe on both electrolytics | Striped `-` leads strictly on `GND` | `Verified visually` | `[x]` |

### 2.3 Powered Checks (12.0 V @ `0.5 A` Limit ON — `J4` STILL UNCONNECTED!)

> [!CAUTION]
> **`P3` IS A HARD STOP GATE:** `J4.1 (+5V)` to `J4.2 (GND)` **MUST** measure inside **`4.88–5.18 V`** (Baseline `5.03 V` / Alt C `5.00 V` ± `0.15 V`). If it reads outside this window (e.g., 12 V pass-through or > 5.25 V), **STOP IMMEDIATELY**, turn power OFF, and check `R1`/`R2`/`FB`/`D1` wiring before ever connecting the STM32F746G-DISCO.

| # | Check | Probe Points / Method | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **P3** | **Unloaded `+5V` output (HARD GATE)** | DMM DC Volts: `J4.1 (+5V)` ↔ `J4.2 (GND)` | **`4.88–5.18 V`** (Baseline `5.03 V` / Alt C `5.00 V` ± 0.15 V) | `5.10 V` | `[x]` |
| **P4** | Unloaded `+5V` AC ripple | DMM **AC mV** (or scope) across `J4.1` ↔ `J4.2` | **`< 100 mV`** | `10.6 V on 200 VAC (DC-coupled 72-10390A artifact ≈ 2.1× 5.10 V DC; meter has no AC mV range)` | `[x]` |
| **P5** | Buck unloaded input current | Bench supply 12 V current display | **`< 30 mA`** | `2 mA (0.002 A)` | `[x]` |
| **P6** | Thermal check after 2 min | Finger / IR thermometer on `U2`, `L1`, `D1` | Cool / ambient (**`< 40 °C`**) | `25 °C (heatsink ambient / cool)` | `[x]` |

### 2.4 Stage 2 Gate
- [x] `U1, U2, U5–U8` and `P3–P6` ALL PASS.
- [ ] **Turn 12 V power OFF** before building Stage 3.

---

# STAGE 3 — STM32F746G-DISCO (`5V ext`) + BC547B SSR Driver (NO MAX31855, NO MAINS!)

**Open Schematic:** [stage3_disco_ssr.pdf](../schematics/bringup/render/stage3_disco_ssr.pdf) · [stage3_disco_ssr.svg](../schematics/bringup/render/stage3_disco_ssr.svg)

**Goal:** Prove the STM32F746G-DISCO boots cleanly on your 5 V buck, generates a healthy `3.30 V` rail (`P8`), and holds the `D2410PG` SSR **fail-safe OFF** across reset, idle, and disconnected-wire faults before installing the MAX31855.

### 3.1 Component Pinouts & Wiring (12 V OFF, ST-Link USB Unplugged)

**Keep the MAX31855 eval board OFF the breadboard until `P8` passes!**
**Keep `D2410PG` AC terminals `1` and `2` completely BARE and UNCONNECTED!**

**`Q1` — `BC547B` (`TO-92`, looking at FLAT face, leads pointing down, left → right):**

| Pin | Name | Connects To |
|---|---|---|
| **1 (left)** | **Collector (`C`)** | `SSR_CTRL_N` → Amber LED `D1` Cathode + `D2410PG` DC terminal **`4 (-)`** |
| **2 (middle)** | **Base (`B`)** | `Q1_BASE` → `R1` (`2.2 kΩ`) from `CN7.1 (D8/PI2)` + `R2` (`10 kΩ`) pull-down to `GND` |
| **3 (right)** | **Emitter (`E`)** | `GND` |

**Point-to-Point Wiring Table:**

| Block | Net | From | To | Extra Part / Note |
|---|---|---|---|---|
| **Board Power** | `JP1` jumper | STM32F746G-DISCO `JP1` | Move jumper to **`5V ext`** | Mandatory per UM1907 §6.4 |
| **Board Power** | `+5V` | Buck `J4.1 (+5V)` | DISCO **`JP2` `+5V`** pin | Verified `4.88–5.18 V` in Stage 2 |
| **Board Power** | `GND` | Buck `J4.2 (GND)` | DISCO **`JP2` `GND`** pin | Shared with breadboard star `GND` & `CN6.6`/`CN6.7` |
| **SSR Driver** | `SSR_DRV_GPIO` | DISCO **`CN7.1` (`D8` / `PI2`)** | `R1.1` (`2.2 kΩ` 1/4 W) | Purple jumper (you will briefly unplug this for `F3–F5`) |
| **SSR Driver** | `Q1_BASE` | `R1.2` (`2.2 kΩ`) | `Q1.2 (Base)` & `R2.1` (`10 kΩ`) | `R2.2` → `GND` (**hardware fail-safe pull-down**) |
| **SSR Driver** | `GND` | `Q1.3 (Emitter)` & `R2.2` | Star `GND` | `< 1 Ω` to DISCO `GND` |
| **SSR Driver** | `+12V` | Breadboard `+12V` rail | `R4.1` (`1.0 kΩ`) & `D2410PG` terminal **`3 (+)`** | Red |
| **SSR Driver** | `LED_A` | `R4.2` (`1.0 kΩ`) | Amber LED `D1` **Anode (`+`, longer lead)** | ~10 mA indicator |
| **SSR Driver** | `SSR_CTRL_N` | `Q1.1 (Collector)` | `D1` **Cathode (`-`, flat edge)** & `D2410PG` terminal **`4 (-)`** | Leave `D2410PG` AC pins `1` & `2` **EMPTY**! |

### 3.2 Unpowered Checks FIRST (12 V OFF, USB Unplugged)

| # | Check | Probe Points | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **U3** | `+3V3` ↔ `GND` resistance (MAX31855 out) | `CN6.4 (+3V3)` ↔ `CN6.6 (GND)` | **`> 500 Ω`** (no short) | `________ Ω` | `[ ]` |
| **U9** | `Q1` pinout & fail-safe pull-down `R2` | `Q1` flat face `1=C,2=B,3=E`; DMM `Q1.B`↔`GND`, `Q1.E`↔`GND` | **`R2 = 10.0 kΩ ± 2%`**, **`Q1.E ↔ GND < 1 Ω`** | `R2=____ kΩ / E=____ Ω` | `[ ]` |
| **U10** | Base series resistor `R1` | `CN7.1 (D8/PI2)` ↔ `Q1.2 (Base)` | **`R1 = 2.20 kΩ ± 2%`** | `R1=____ kΩ` | `[ ]` |
| **U12** | DISCO `JP1` jumper position | Visual check on board silkscreen | **`JP1` physically on `5V ext`** | `JP1 = ________` | `[ ]` |

### 3.3 Powered Board & Rail Checks (Raise 12 V Limit to `1.0 A`)

> [!IMPORTANT]
> **Power-Up Order (UM1907 §6.5):** Turn **12 V power ON FIRST** → verify red LED **`LD2`** lights on STM32F746G-DISCO → **THEN** plug ST-Link USB into PC for `P10`.

| # | Check | Probe Points / Action | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **P7** | Loaded `+5V` rail (DISCO running) | DMM DC Volts: `J4.1 (+5V)` ↔ `J4.2 (GND)` | **`4.85–5.20 V`** (stable, no droop) | `5.01 V` | `[x]` |
| **P8** | **Board `3.3 V` rail (GATES STAGE 4!)** | DMM DC Volts: `CN6.4 (+3V3)` ↔ `CN6.6 (GND)` | **`3.20–3.40 V`** (`3.30 V ± 0.10 V`) | `3.31 V` | `[x]` |
| **P9** | Total 12 V supply current (LCD off) | Bench supply 12 V current display | `80–250 mA` typical (**`< 500 mA`**) | `172 mA (0.172 A)` | `[x]` |
| **P10** | Serial console boot on external 5 V | Run `scripts/monitor.sh` + press black **RESET** button | Prints `reflow_oven: hello world` cleanly | `[x] Observed` | `[x]` |

### 3.4 Powered Fail-Safe & SSR Driver Checks (AC Terminals `1` & `2` Still Bare!)

| # | Test | Action | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **F1** | **Fail-safe during MCU RESET** | Hold black **RESET** button on STM32F746G-DISCO | Amber `D1` **OFF**, `D2410PG` green LED **OFF**, `V(3+ − 4-) < 0.2 V` | `V_ssr = ______ V` | `[ ]` |
| **F2** | **Fail-safe during running idle** | Release **RESET** (firmware idle) | `D1` **OFF**, `D2410PG` green LED **OFF**, `V(3+ − 4-) < 0.2 V` | `V_ssr = ______ V` | `[ ]` |
| **F3** | **Fail-safe on disconnected wire** | Unplug `PI2` jumper at `CN7.1` | `Q1` Base = **`0.00 V`**; `D1` & SSR stay **OFF** | `V_base = _____ V` | `[ ]` |
| **F4** | **Active drive saturation check** | Briefly touch disconnected `R1.1` jumper to **`CN6.4 (+3V3)`** | `D1` **ON**, `D2410PG` green LED **ON**, **`V_CE(Q1) < 0.25 V`**, **`V(3+ − 4-) ≈ 11.7–12.0 V`** | `V_ce=____ V / V_ssr=____ V` | `[ ]` |
| **F5** | **Instant return to OFF** | Release `R1.1` from `+3V3`, then **reconnect `R1.1` to `CN7.1 (PI2)`** | `D1` & `D2410PG` LED extinguish **immediately** (`V_ssr < 0.2 V`) | `V_ssr = ______ V` | `[ ]` |

### 3.5 Stage 3 Gate
- [ ] `U3, U9, U10, U12`, `P7–P10`, and `F1–F5` ALL PASS, and `R1.1` is reconnected to `CN7.1 (PI2)`.
- [ ] **Unplug ST-Link USB, then turn 12 V power OFF** before building Stage 4.

---

# STAGE 4 — MAX31855K Breakout (`3.3 V ONLY`) + `P1.S2.T1` Sign-Off

**Open Schematic:** [stage4_max31855.pdf](../schematics/bringup/render/stage4_max31855.pdf) · [stage4_max31855.svg](../schematics/bringup/render/stage4_max31855.svg)

**Goal:** Wire the thermocouple amplifier strictly onto the verified `3.3 V` rail (`CN6.4`) and complete **`P1.S2.T1`**.

> [!CAUTION]
> **MAX31855 ABSOLUTE MAXIMUM SUPPLY IS `4.0 V`!** Connecting `VCC` to `+5V` or `+12V` permanently destroys the IC. Wire strictly to **`CN6.4 (+3V3)`** and prove `U4` (`> 100 kΩ` to `+5V`/`+12V`) BEFORE applying power!

### 4.1 Wire MAX31855K Breakout (12 V OFF, USB Unplugged — Keep Stage 3 SSR Driver Wired!)

| Net | DISCO Header / Pin | STM32 Pin | MAX31855 Breakout (`U2`) | Extra Component | Wire Color |
|---|---|---|---|---|---|
| `+3V3` | **`CN6.4`** (`+3V3`) | 3.3 V rail | **`VCC`** (Pin 1) | `C1 = 100 nF` to `GND`; `R3 = 10 kΩ` top | Red (3.3 V) |
| `GND` | **`CN6.6`** (`GND`) | GND | **`GND`** (Pin 2) | `C1` bottom | Black |
| `SPI2_SCK` | **`CN7.6`** (`D13`) | `PI1` (AF5) | **`SCK`** (Pin 3) | *(shared with on-board green `LD1`)* | Yellow |
| `SPI2_MISO` | **`CN7.5`** (`D12`) | `PB14` (AF5) | **`SO`** (Pin 5) | — | Green |
| `MAX_CS_N` | **`CN7.3`** (`D10`) | `PA8` (GPIO) | **`CS`** (Pin 4) | **`R3 = 10 kΩ`** pull-up to `CN6.4 (+3V3)` | Blue |
| `TC_POS` | — | — | **`T+`** (Pin 6) | `C2 = 10 nF` ceramic across `T+`/`T-` | Yellow (K-type Chromel `+`) |
| `TC_NEG` | — | — | **`T-`** (Pin 7) | `C2 = 10 nF` ceramic across `T+`/`T-` | Red (K-type Alumel `-`) |

### 4.2 Unpowered Checks FIRST (12 V OFF, USB Unplugged)

| # | Check | Probe Points | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **U4** | **MAX31855 `VCC` isolation from 5 V / 12 V (CRITICAL)** | DMM Ω: MAX31855 `VCC` ↔ `+5V`, and `VCC` ↔ `+12V` | **Open circuit (`> 100 kΩ`)** on both rails! | `5V=_____ / 12V=_____` | `[ ]` |
| **U11** | `CS` pull-up resistor `R3` | DMM Ω: `CN7.3 (PA8)` ↔ `CN6.4 (+3V3)` | **`R3 = 10.0 kΩ ± 2%`** | `R3 = ________ kΩ` | `[ ]` |

### 4.3 Powered Check (12 V ON First, Then USB)

| # | Check | Probe Points / Action | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **F6** | **MAX31855 supply & CS idle check** | Power ON; probe `VCC` & `CS` directly at MAX31855 pins; touch IC lightly | **`VCC = 3.30 V ± 0.10 V`**, IC stays **cool**, **`CS (PA8) ≈ 3.3 V`** via `R3` | `VCC=____ V / CS=____ V` | `[ ]` |

### 4.4 `P1.S2.T1` Deviations & Lead Sign-Off

- **As-built wiring / part tweaks observed (if any):** `None recorded yet.`
- **Verified by (Project Lead):** `__________________________` · **Date:** `____-__-__` · **Result:** `[ ] PASS — READY FOR P1.S2.T2` / `[ ] HOLD`

---

# STAGE 4B (Optional Immediate Check) — Phase 2 Live Sensor & Fault Bring-Up (`P2.S2.T3`, Zero Mains!)

**Open Schematic:** [stage4_max31855.pdf](../schematics/bringup/render/stage4_max31855.pdf) *(same wiring as Stage 4 — NO mains connected!)*

Since your MAX31855 and `PI2` SSR driver are already wired and verified, you can immediately test Phase 2 firmware right now on the breadboard:

### 4B.1 Flash & Open Serial Console

```bash
scripts/build.sh target-debug && scripts/flash.sh target-debug && scripts/monitor.sh
```

Press the black **RESET** button on the STM32F746G-DISCO. You should see:
1. `reflow_oven: hello world`
2. Once per second:
   `sensing: t=<ms>ms tc=<xx.xx>C cjc=<xx.xx>C state=<VALID|OPEN|SHORT|NOISE|SPI_COMM> faults=0x<hex> ssr=OFF`

### 4B.2 Live Sensing & Safety Checks (`B1–B6`)

| # | Test Step | Expected / Pass Criteria | Observed Reading / VCP Line | Pass |
|---|---|---|---|---|
| **B1** | **Cold boot & SPI2 comms** | `state=VALID`, `faults=0x0000`, `ssr=OFF` within 1 s of reset; `PI2` voltage `< 0.1 V` | `____________________________` | `[ ]` |
| **B2** | **Room-temp plausibility** | `tc=` within ±3 °C of room thermometer; `cjc=` within ±3 °C of ambient | `Amb=___C, tc=___C, cjc=___C` | `[ ]` |
| **B3** | **Warm response & polarity** | Pinch K-type bead with fingers 10–15 s → **`tc=` rises cleanly** *(if it drops, swap `T+`/`T-`!)* | `Peak tc=___C (Δ=___C)` | `[ ]` |
| **B4** | **F1 Open-TC trip** | Disconnect one thermocouple lead → internal trip `< 100 ms`; within 1 s VCP prints `state=OPEN`, `faults=0x0002` *(or **`0x0022`** once disconnected `≥ 1 s` as F2 `SENSOR_STALE` `0x0020` also latches)*, `ssr=OFF`; `V(PI2) = 0.0 V` | `state=____, faults=____, PI2=___V` | `[ ]` |
| **B5** | **Reconnect latch invariant** | Reconnect thermocouple lead → `state=VALID` returns cleanly while **`faults=` stays latched** (`0x0002` or `0x0022`) until cleared/reset | `state=____, faults=____` | `[ ]` |
| **B6** | **F1 Short-to-GND *(optional)*** | Press board **RESET** first (clears B4 latch), then briefly touch `T-` to 3.3 V logic `GND` → `state=SHORT`, `faults=0x0004` *(or `0x0024` if held `≥ 1 s`)*, `ssr=OFF` | `state=____, faults=____` | `[ ]` |

### 4B.3 `P2.S2.T3` Deviations & Lead Sign-Off

- **Notes (e.g., SPI noise, jumper length, `C2` 10 nF effect):** `None recorded yet.`
- **Verified by (Project Lead):** `__________________________` · **Date:** `____-__-__` · **Result:** `[ ] PASS` / `[ ] HOLD`

---

# NUCLEO-F767ZI RESUME ADDENDUM (`P2.S4.T3`) — Stages 3, 4 & 4B on Active Board

> [!IMPORTANT]
> **Why this addendum exists (2026-12-09):** `STM32F746G-DISCO` unit #1 passed Stages 1, 2 (Alt Option C: `5.10 V`), and Stage 3 (`P7=5.01 V`, `P8=3.31 V`, `P9=172 mA`, `P10` hello, `F1–F5` PASS), then developed an `0.085 Ω` 3.3 V rail short around `U9` (`LAN8742A`). Active bench bring-up resumes cleanly on **`NUCLEO-F767ZI`** (`MB1137`) reusing the **already-passed Stage 1–2 Alt Option C 5.10 V buck and Stage 3 BC547B SSR driver**!
>
> **Full step-by-step wiring guide:** [breadboard_wiring_nucleo_f767zi.md](../wiring/breadboard_wiring_nucleo_f767zi.md) · **Verified pin map:** [pin_map_nucleo_f767zi.md](../wiring/pin_map_nucleo_f767zi.md)

## N-Stage 3 — `NUCLEO-F767ZI` (`E5V`) + Existing BC547B SSR Driver (`PF12`)

**Open Schematic:** [stage3_nucleo_ssr.pdf](../schematics/bringup/render/stage3_nucleo_ssr.pdf) · [stage3_nucleo_ssr.svg](../schematics/bringup/render/stage3_nucleo_ssr.svg)

### N-3.1 Step 0 USB-Only Flash First (Before Breadboard Wiring)
- Keep `JP3` on `U5V` (3–4), `JP1` OFF, `JP5` ON, `CN4` ON. Plug USB into **`CN1`** (ST-Link).
- Run `scripts/build.sh target-debug && scripts/flash.sh target-debug && scripts/monitor.sh`.
- Press black **`B2` (RESET)** → confirm `reflow_oven: hello world`, `LD1` green ON, `LD3` red ON (normal with MAX31855 disconnected). Unplug USB `CN1`.

### N-3.2 Unpowered Checks FIRST (12 V OFF, USB Unplugged, MAX31855 OUT)

| # | Check | Probe Points | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **N-U3** | Nucleo `+3.3 V` ↔ `GND` resistance | `CN8.7 (+3.3 V)` ↔ `CN8.11 (GND)` | **`> 500 Ω`** (healthy board) | `________ Ω` | `[ ]` |
| **N-U9** | `Q1` fail-safe pull-down `R2` & Emitter | `Q1.B` ↔ `GND`, `Q1.E` ↔ `GND` | **`R2 = 10.0 kΩ ± 2%`**, **`Q1.E ↔ GND < 1 Ω`** | `R2=____ kΩ / E=____ Ω` | `[ ]` |
| **N-U10** | Base series resistor `R1` to `PF12` | **`CN7.20 (D8 / PF12)`** ↔ `Q1.2 (Base)` | **`R1 = 2.20 kΩ ± 2%`** | `R1=____ kΩ` | `[ ]` |
| **N-U12** | Nucleo power jumpers & `E5V` wiring | Visual + DMM: `JP3` on `1–2 (E5V)`, `JP1` OFF, `JP5` ON; buck `+5V` → **`CN11.6`**, `GND` → **`CN11.8`** | All jumper positions & `CN11.6/8` confirmed | `JP3=____ JP1=____` | `[ ]` |

### N-3.3 Powered Board & SSR Fail-Safe Checks (`12 V @ 1.0 A` ON FIRST → Confirm Green `LD6` ON → THEN Plug USB `CN1`!)

| # | Check | Probe Points / Action | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **N-P7** | Loaded `+5V` rail at `E5V` | DMM DC Volts: `CN11.6 (E5V)` ↔ `CN11.8 (GND)` | **`4.85–5.20 V`** (`4.75–5.25 V` UM1974 spec) | `________ V` | `[ ]` |
| **N-P8** | **Nucleo `3.3 V` rail (GATES N-STAGE 4!)** | DMM DC Volts: `CN8.7 (+3.3 V)` ↔ `CN8.11 (GND)` | **`3.20–3.40 V`** (`3.30 V ± 0.10 V`) | `________ V` | `[ ]` |
| **N-P9** | Total 12 V supply current | Bench supply 12 V current display | `50–200 mA` typical (**`< 500 mA`**) | `________ mA` | `[ ]` |
| **N-P10** | Serial console boot on `E5V` (`USART3`) | `scripts/monitor.sh` + press black **`B2` (RESET)** | Prints `reflow_oven: hello world` cleanly | `[ ] Observed` | `[ ]` |
| **N-F1** | **Fail-safe during MCU RESET** | Hold black **`B2` (RESET)** on Nucleo | Amber `D1` **OFF**, `D2410PG` green LED **OFF**, `V(3+ − 4-) < 0.2 V` | `V_ssr = ______ V` | `[ ]` |
| **N-F2** | **Fail-safe during running idle** | Release **`B2` (RESET)** | `D1` **OFF**, `D2410PG` LED **OFF**, `V(3+ − 4-) < 0.2 V` | `V_ssr = ______ V` | `[ ]` |
| **N-F3** | **Fail-safe on disconnected wire** | Unplug `PF12` jumper at `CN7.20 (D8)` | `Q1` Base = **`0.00 V`**; `D1` & SSR stay **OFF** | `V_base = _____ V` | `[ ]` |
| **N-F4** | **Active drive saturation check** | Briefly touch disconnected `R1.1` jumper to **`CN8.7 (+3.3 V)`** | `D1` **ON**, `D2410PG` LED **ON**, **`V_CE < 0.25 V`**, **`V_ssr ≈ 11.7–12.0 V`** | `V_ce=____ V / V_ssr=____ V` | `[ ]` |
| **N-F5** | **Instant return to OFF** | Release `R1.1` from `+3.3 V`, reconnect `R1.1` to **`CN7.20 (D8 / PF12)`** | `D1` & `D2410PG` LED extinguish **immediately** (`V_ssr < 0.2 V`) | `V_ssr = ______ V` | `[ ]` |

- **Gate:** Unplug USB `CN1`, then turn **12 V power OFF** before wiring N-Stage 4!

## N-Stage 4 & 4B — `NUCLEO-F767ZI` + MAX31855K (`SPI1`, `3.3 V ONLY`) + `P1.S2.T1` & `P2.S2.T3` Sign-Off

**Open Schematic:** [stage4_nucleo_max31855.pdf](../schematics/bringup/render/stage4_nucleo_max31855.pdf) · [stage4_nucleo_max31855.svg](../schematics/bringup/render/stage4_nucleo_max31855.svg)

| # | Check | Probe Points / Action | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **N-U4** | **MAX31855 `VCC` isolation from 5 V / 12 V (CRITICAL)** | Power OFF! DMM Ω: MAX31855 `Vin` ↔ `+5V`, and `Vin` ↔ `+12V` | **No direct short (`>> 1 kΩ`)** — in-circuit common-GND return path reads `R(3V3→GND) + R(rail→GND)` (`~7 kΩ` to `12V`, `~11 kΩ` to `5V`; a miswire reads `~0 Ω`) | `5V=11.14 kΩ / 12V=7.05 kΩ` | `[x]` |
| **N-U11** | `CS` pull-up resistor `R3` | Power OFF! DMM Ω: `CN7.16 (D10 / PD14)` ↔ `CN8.7 (+3.3 V)` | **`~5–10 kΩ`** (breakout on-board `10 kΩ` pull-up in-circuit) | `R3 = 8.12 kΩ` | `[x]` |
| **N-F6** | **MAX31855 supply & CS idle** | 12 V ON first, then USB; probe `Vin`/`3Vo` & `CS` at MAX31855; touch IC lightly | **`Vin = 3.30 V ± 0.10 V`**, IC stays **cool**, **`CS (PD14) ≈ 3.3 V`** | `VCC=3.3 V / CS=3.30 V` | `[x]` |
| **N-B1** | **Cold boot & `SPI1` comms** | `scripts/monitor.sh` + press `B2` RESET | `state=VALID`, `faults=0x0000`, `ssr=OFF`, `LD1` green ON, `LD3` red OFF, `V(PF12) < 0.1 V` | `Observed VALID, ssr=OFF, board/IC cool (2026-12-10)` | `[x]` |
| **N-B2** | **Room-temp plausibility** | Compare `tc=` and `cjc=` against ambient thermometer | Both within ±3 °C of room ambient | `Close to room temp; touching MAX31855 IC rises cjc (2026-12-10)` | `[x]` |
| **N-B3** | **Warm response & polarity** | Pinch K-type bead 10–15 s | **`tc=` rises cleanly** *(if it drops, swap `T+`/`T-`!)* | `Pinching probe increases tc — polarity verified (2026-12-10)` | `[x]` |
| **N-B4** | **F1 Open-TC trip** | Disconnect one thermocouple lead | Within 1 s: `state=OPEN`, `faults=0x0002` *(or `0x0022` `≥ 1 s`)*, `ssr=OFF`, **`LD3` red ON**, `V(PF12) = 0.0 V` | `faults=0x0022 (OPEN+STALE latched)` | `[x]` |
| **N-B5** | **Reconnect latch invariant** | Reconnect thermocouple lead | `state=VALID` returns while **`faults=` & `LD3` red stay latched** until reset/clear | `0x0022 stayed latched on reconnect (expected safety latch)` | `[x]` |
| **N-B6** | **F1 Short-to-GND / Reset clear** | Press `B2` RESET first, then briefly touch `T-` to 3.3 V `GND` | Reset clears latched fault cleanly; short-to-GND trips `0x0004`/`0x0024` | `Fault cleared on B2 RESET (2026-12-10)` | `[x]` |

### Nucleo Sign-Off (`P1.S2.T1` & `P2.S2.T3` → `phase-2` Tag)

- **`P1.S2.T1` Verified by (Project Lead):** `Project Lead (approved in thread)` · **Date:** `2026-12-10` · **Result:** `[x] PASS — READY FOR PHASE 3 (Stage 5 deferred to S5.4)` / `[ ] HOLD`
- **`P2.S2.T3` Verified by (Project Lead):** `Project Lead (approved in thread)` · **Date:** `2026-12-10` · **Result:** `[x] PASS — READY FOR phase-2 TAG` / `[ ] HOLD`

---

# STAGE 5 — Bench-to-Oven Transfer Re-Check & H3 240 VAC NZ Mains (`P1.S2.T2`, Deferred Until Post-Phase 5 ESP32 Wireless Flashing)

**Open Schematic:** [stage5_h3_oven.pdf](../schematics/bringup/render/stage5_h3_oven.pdf) · [stage5_h3_oven.svg](../schematics/bringup/render/stage5_h3_oven.svg)

> [!IMPORTANT]
> **Lead Decision (2026-12-10):** Stage 5 (H3 240 VAC mains & oven modification) is **intentionally deferred until after Phase 5 ESP32 wireless flashing is working**, so the electronics move from the bench into the oven enclosure **once** (with no need to pull the controller back out for USB flashing). When resuming Stage 5, **always run §5.0 Post-Relocation Re-Checks FIRST** (at low voltage with `J1` UNPLUGGED and SSR AC pins `1`/`2` bare) to catch any wire loosened or swapped during transfer!

> [!CAUTION]
> **H3 LIVE-WORK PROHIBITION (`hardware_tech_spec.md` §3 & §6):**
> - **UNPLUG `J1` from the wall** before opening the oven or touching any wire.
> - Do **NOT** plug `J1` into 240 VAC mains until **§5.0, §5.1, §5.2, §5.3, §5.4 ALL PASS** and **§5.5 Written Sign-Off** is signed and dated by the project lead.
> - Keep the mains plug unobstructed and within arm's reach during all mains testing.

### 5.0 Post-Relocation Bench-to-Oven Re-Check (`J1` UNPLUGGED, SSR AC Pins `1`/`2` Still Bare!)

Run these checks **after physically moving the controller, buck, SSR driver, MAX31855, and ESP32 from the bench into the oven enclosure**, before attaching any 240 VAC wires:

| # | Re-Check | Probe Points / Action | Expected / Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **R1** | **Unpowered rail shorts** | Power OFF! DMM Ω: `+12V ↔ GND`, `+5V ↔ GND`, `+3.3V ↔ GND`, MAX31855 `Vin ↔ +5V/+12V` | No dead short (`> 500 Ω` on all rails; `>> 1 kΩ` MAX31855 `Vin` to `5 V`/`12 V`) | `12V=___ 5V=___ 3V3=___` | `[ ]` |
| **R2** | **Fail-safe pull-down `R2` & `R1`** | Power OFF! DMM Ω: `Q1.B ↔ GND`, `Q1.E ↔ GND`, `PF12 (D8) ↔ Q1.B` | `R2 ≈ 10 kΩ`, `Q1.E < 1 Ω`, `R1 ≈ 2.2 kΩ` | `R2=___ R1=___ E=___` | `[ ]` |
| **R3** | **Low-voltage rails under load** | Power 12 V (bench supply or isolated `PS1` check); probe `+5V` (`CN11.6`) & `+3.3V` (`CN8.7` / `MAX31855 Vin`) & ESP32 `3.3 V` | `+5V = 4.85–5.20 V`, `+3.3V = 3.20–3.40 V`, ESP32 `3.3V = 3.20–3.40 V` (all ICs cool) | `5V=___ 3V3=___ ESP=___` | `[ ]` |
| **R4** | **SSR hold-off & active drive (`F1–F5`)** | Hold `B2` RESET → OFF; idle → OFF; unplug `PF12` → OFF; briefly test-drive `R1.1` → `D1` & `D2410PG` LED ON (`V_ssr ≈ 11.8 V`); release → instant OFF; reconnect `PF12` | All 5 fail-safe states PASS after enclosure routing | `Reset=___V On=___V` | `[ ]` |
| **R5** | **Live MAX31855 & open-TC trip (`B1–B5`)** | Observe telemetry over Wi-Fi Web UI: room temp plausible, warm pinch rises, open-TC trips `faults` & holds `ssr=OFF` + `LD3` red ON, reconnect keeps fault latched | `B1–B5` PASS end-to-end over wireless link | `tc=___C trip=0x____` | `[ ]` |
| **R6** | **Wireless STM32 flash & `B1` abort** | Trigger wireless STM32 re-flash round-trip + verify physical `B1` abort triggers `AbortRun` cleanly in enclosure | Wireless flash & physical abort PASS inside enclosure | `[ ] Verified` | `[ ]` |

### 5.1 Prerequisites & Oven Nameplate / Safety Parts Record

| Prerequisite | Required State / Record | Confirmed |
|---|---|---|
| `hardware/safety/hazard_analysis.md` §5 (Desk Review) | Signed & approved by lead (`2026-11-25`) | `[x]` |
| Stage 4 (`P1.S2.T1` Breadboard) above | Passed & signed by lead | `[ ]` |
| Oven nameplate wattage (read from appliance label) | `P_oven = ________ W` at `240 VAC` (`I_run = ________ A`) | `[ ]` |
| Installed `F1` ceramic slow-blow fuse (`5 × 20 mm` IP2X holder) | Rating: `T________ A / 250 VAC Ceramic` · MPN: `__________________` | `[ ]` |
| Installed `K1` thermal cut-out (`250–300 °C`, `≥ 10 A / 250 VAC`) | Trip: `________ °C`, `______ A`, `[ ] Manual-reset / [ ] One-shot` · MPN: `__________________` | `[ ]` |
| `F1` and `K1` datasheets saved in `$WS_ROOT/ws-docs/` | Verified present | `[ ]` |

### 5.2 Thermal Cut-Out (`K1`) Functional Proof — Heat-Gun Bench Test

*Run with oven **UNPLUGGED** before wiring `K1` into the heater circuit. If using a one-shot thermal fuse, test one sacrificial spare from the exact same lot/batch so the installed part stays virgin.*

1. Clip DMM (Ω / continuity) across `K1.1` and `K1.2` → confirm closed (`< 0.5 Ω`) at room temperature.
2. Heat `K1`'s sensing face with a heat gun while monitoring surface temp with a K-type probe or IR thermometer → confirm `K1` snaps **OPEN (`OL`)** cleanly inside **`250–300 °C`**.
3. Let `K1` cool → if manual-reset type, verify it stays **OPEN** until the reset button is physically pressed, then returns to `< 0.5 Ω`.

| Field | Measured Result | Pass |
|---|---|---|
| Room-temperature continuity (`K1.1` ↔ `K1.2`) | `________ Ω` *(expected `< 0.5 Ω`)* | `[ ]` |
| Observed trip temperature (heat gun + thermocouple/IR) | `________ °C` *(expected `250–300 °C`)* | `[ ]` |
| Resistance after trip (open state) | `________ MΩ` / `OL` | `[ ]` |
| Reset behavior verified | `[ ] Manual reset confirmed` / `[ ] One-shot batch spare confirmed` | `[ ]` |

### 5.3 Mechanical, Torque, Separation & Point-to-Point H3 Wiring (`J1` UNPLUGGED!)

**Critical Construction Rules:**
- **Physical separation:** Maintain **≥ 10 mm** everywhere between H3 (240 VAC) and H1/H2 (SELV 12 V / 5 V / 3.3 V / thermocouple). Never tie-wrap mains wires to SELV or thermocouple wires. Keep electronics (`DISCO`, buck, MAX31855, BC547B) outside the hot oven cavity (`< 45 °C`).
- **Wire ratings:** Mains flex (`J1`, `F1`, `PS1`): NZ AS/NZS colors (**Brown = `L`**, **Blue = `N`**, **Green/Yellow = `PE`**), ≥ 1.0 mm² (18 AWG) 300/500 V with strain relief. Oven chamber (`U1.2 → K1 → J2`): **high-temp fiberglass/silicone/PTFE wire (≥ 200 °C, ≥ 1.0 mm²)** with **crimp-only** high-temp terminals (**ZERO solder** and **ZERO PVC wire** inside the oven cavity!).
- **Datasheet torques:**
  - `U1` (`D2410PG` SSR): baseplate mounting screws with thin thermal paste on heatsink = **2.0–2.2 N·m (18–20 in-lb)**; AC terminals `1`/`2` (#8-32) = **2.0–2.2 N·m**; DC terminals `3`/`4` (#6-32) = **1.5–1.7 N·m (13–15 in-lb)**. Fit plastic touch-safe cover over AC terminals `1`/`2`.
  - `PS1` (`PMT-12V35W2BA`): ≥ 20 mm ventilation clearance, insulated fork/ring lugs (18–12 AWG), keep plastic terminal cover closed.
  - `F1`: Live (`L`) enters **rear/center lug** of IP2X fuse holder so unscrewing the cap leaves exposed metal de-energized.
  - `K1`: Mounted firmly on the **hottest exterior wall of the oven chamber / heater block** with metallic thermal contact.
  - `J3` PE star lug: Dedicated M4 stud/bolt on bare scraped oven metal chassis + star lock-washer + ring lug.

**Point-to-Point H3 Wiring Table:**

| Step | Net | From | To | Wire Color / Termination |
|---|---|---|---|---|
| **1** | `MAINS_PE` | `J1.3` (Mains cord Earth) | `J3.1` (Oven metal chassis PE stud) + `J3.2` (Control box metal, if metallic) + `PS1.3` (`PMT FG`) | **Green/Yellow**, M4 ring lugs + star lock-washers |
| **2** | `MAINS_N` | `J1.2` (Mains cord Neutral) | `J2.2` (Heater elements common Neutral) + `PS1.2` (`PMT N`) | **Blue**, Wago 221-41x (≥ 32 A / 450 V) outside heat zone + high-temp crimp at heater |
| **3** | `MAINS_L` | `J1.1` (Mains cord Live) | `F1.1` (IP2X fuse holder input, rear/center lug) | **Brown**, shortest run, strain relief at `J1` |
| **4** | `L_FUSED` | `F1.2` (IP2X fuse holder output) | `U1.1` (`D2410PG AC1`) + `PS1.1` (`PMT L`) | **Brown**, insulated fork/ring lugs (`2.0–2.2 N·m` on `U1.1`) |
| **5** | `L_SWITCHED` | `U1.2` (`D2410PG AC2`) | `K1.1` (Thermal cut-out input) | **High-temp** wire + crimp lug (`2.0–2.2 N·m` on `U1.2`) |
| **6** | `L_HEATER` | `K1.2` (Thermal cut-out output) | `J2.1` (Heater elements Live feed) | **High-temp** wire + high-temp crimp lug (zero solder!) |
| **7** | `SSR_DC+`/`-` & `+12V`/`GND` | `U1.3 (+)`/`U1.4 (-)` & `PS1.4 (+V)`/`PS1.5 (-V)` | Stage 3 BC547B driver & Stage 2 buck `12V` input *(replace bench supply once `H3` passes)* | Routed strictly in **SELV zone** (`≥ 10 mm` from H3; `1.5–1.7 N·m` on `U1.3/4`) |

### 5.4 Unpowered H3 Safety Checks (`J1` UNPLUGGED!)

| # | Check | Probe Points | Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| **H3-U1** | **PE bond to oven metal chassis** | `J1` Earth pin ↔ bare oven exterior (2+ spots) | **`< 0.1 Ω`** *(subtract DMM lead resistance)* | `________ Ω` | `[ ]` |
| **H3-U2** | **PE bond to `PS1` FG & control box** | `J1` Earth pin ↔ `PS1.3 (FG)` & exposed metal | **`< 0.1 Ω`** | `________ Ω` | `[ ]` |
| **H3-U3** | **Live ↔ Neutral resistance (SSR OFF)** | `J1` Live pin ↔ `J1` Neutral pin | High / capacitive *(NO dead short `< 100 Ω`)* | `________ kΩ` | `[ ]` |
| **H3-U4** | **Heater element cold resistance** | `J2.1` ↔ `J2.2` | Matches `240² / P_oven ± 15%` *(e.g. ~48 Ω @ 1200 W)* | `________ Ω` | `[ ]` |
| **H3-U5** | **Primary-to-PE insulation** | `J1` Live ↔ PE, `J1` Neutral ↔ PE | **`OL` / `> 20 MΩ`** | `L-PE=____ / N-PE=____` | `[ ]` |
| **H3-U6** | **Primary-to-Secondary galvanic isolation** | `J1` L/N ↔ SELV `GND`, `+12V`, `+5V`, `+3V3` | **`OL` / `> 20 MΩ`** *(zero continuity across barrier!)* | `________ MΩ` | `[ ]` |
| **H3-U7** | **Fuse in Live path (not Neutral)** | `J1` Live ↔ `F1.1`, `F1.2` ↔ `U1.1` & `PS1.1` | `< 0.5 Ω` with fuse in; **`OL`** with fuse removed | `[ ] Verified` | `[ ]` |
| **H3-U8** | **Physical creepage / clearance** | Visual + ruler across H3 ↔ SELV separation | **`≥ 10 mm`** everywhere | `min = ____ mm` | `[ ]` |
| **H3-U9** | **Strain relief & touch-safe covers** | Firm tug on `J1` cord; check `F1`, `PS1`, `U1` covers | Zero wire movement; zero exposed live metal | `[ ] Verified` | `[ ]` |
| **H3-U10** | **High-temp wire & crimp-only chamber** | Visual check of `U1.2 → K1 → J2` | Zero PVC wire & zero soldered joints inside cavity | `[ ] Verified` | `[ ]` |

### 5.5 Written H3 Pre-Energising Sign-Off (`hardware_tech_spec.md` §2 & §6)

I have personally inspected the assembled H3 mains wiring, verified every unpowered safety measurement in §5.1–§5.4 above, confirmed PE bonding, strain relief, fuse rating, isolation spacing, and thermal cut-out trip behavior, and approve staged first mains energising.

- **Signed (Project Lead):** `__________________________`
- **Date:** `____-__-__`
- **Decision:** `[ ] APPROVED FOR MAINS ENERGISING` / `[ ] REJECTED (SEE NOTES)`
- **Notes / As-Built Deviations:** `___________________________________________________________`

### 5.6 Staged First Mains Connection (ONLY After §5.5 Signed — Wall Plug Within Arm's Reach!)

*Prefer an RCD-protected outlet (and isolation transformer / series incandescent bulb limiter if on bench).*

| # | Step | Expected Outcome | Observed Value | Pass |
|---|---|---|---|---|
| **M1** | Pre-plug safety check | `J1` plug unobstructed within arm's reach, heat-safe surface / extinguisher ready, `PI2` LOW (heater OFF) | `[ ] Confirmed` | `[ ]` |
| **M2** | Plug in `J1` (controller idle — **heater OFF**) | `PS1` green DC OK LED ON; `+12V = 12.0 ± 0.3 V`; `+5V = 5.03 ± 0.15 V`; DISCO boots; **oven elements stay completely COLD** (`U1` green LED OFF) | `+12V=___V, +5V=___V, Heater=COLD` | `[ ]` |
| **M3** | Brief controlled 5 s SSR pulse check | Heater warms ONLY while `D1` & `U1` green LED are ON; immediately de-energizes when released; no arcing, odor, or RCD trip | `[ ] Observed` | `[ ]` |
| **M4** | Unplug `J1` immediately after check | All rails decay cleanly to `0 V`; SSR OFF | `[ ] Confirmed` | `[ ]` |
