# oven_wiring.md — H3 Mains & Oven Modification Guide (`P1.S2.T2`)

**Date:** 2026-11-24 · **Task:** `P1.S2.T2` · **Hazard Class:** **H3 (240 VAC 50 Hz NZ Mains + > 250 °C Thermal Load)** · **Schematic:** `hardware/schematics/power_chain.kicad_sch` · **Prerequisites:**
1. `hardware/safety/hazard_analysis.md` §5 signed by lead.
2. `hardware/safety/verification_record_power.md` (`P1.S2.T1`) PASSED and signed.
3. To-procure safety parts (`F1` ceramic slow-blow fuse + IP2X holder, `K1` 250–300 °C ≥ 10 A thermal cut-out) received and inspected (`docs/procurement.md`).

> **STOP — H3 LIVE-WORK PROHIBITION (`hardware_tech_spec.md` §3 Rule 4):**
> Unplug the mains cord (`J1`) from the wall before opening the oven or touching **any** wire. Never energize the mains side until every unpowered check in `hardware/safety/signoff_h3.md` passes and is signed. Keep the mains plug unobstructed and within arm's reach during all testing.

---

## 1. Physical Architecture & Isolation Zoning

Divide the chassis / external control box into two **physically separated zones** (minimum **≥ 10 mm** air/surface spacing everywhere, exceeding AS/NZS 62368-1 6.4 mm reinforced creepage):

```text
  ===================== H3 MAINS ZONE (240 VAC) =====================  |  === H2/H1 SELV ZONE (12V/5V/3.3V) ===
                                                                       |
  [J1 NZ Mains Plug + Strain Relief]                                   |
     |-- L (Brown) --> [F1 IP2X Ceramic Fuse] --+-- L_FUSED ---------->+--[PS1 PMT-12V35W2BA]--+--> +12V / GND
     |                                          |                      |    (4.0 kVAC barrier) |    -> LM2596 -> +5V
     |                                          +--> [U1 D2410PG AC1]  |                       |    -> STM32F746G-DISCO
     |                                               [U1 D2410PG AC2]--+--[U1 4000Vrms Opto]---+--< DC+ / DC- (3/4)
     |                                                  | L_SWITCHED   |                            from BC547B (PI2)
     |                                                  v              |
     |                                         [K1 Thermal Cut-Out]    |  [K-Type Ungrounded Thermocouple]
     |                                         (mounted on chamber)    |    --> routed away from mains
     |                                                  | L_HEATER     |    --> MAX31855 eval (3.3V)
     |                                                  v              |
     |-- N (Blue) ------------------------------+--> [J2 Heater Load]  |
     |                                          +--> [PS1 PMT N]       |
     |                                                                 |
     |-- PE (Green/Yellow) ---------------------+--> [J3 Oven Chassis] |
                                                +--> [J3 Ctrl Encl.]   |
                                                +--> [PS1 PMT FG/PE]   |
```

**Physical separation rules:**
- **Never** tie-wrap H3 mains conductors together with H1/H2 low-voltage wires or the thermocouple lead.
- **Keep the STM32F746G-DISCO, LM2596 buck, MAX31855, and BC547B outside the oven's hot side-cavity** (or in a separate insulated/grounded control enclosure) so electronics remain `< 45 °C` during 250 °C reflow cycles.
- **Thermal cut-out (`K1`)** must mount firmly with metallic thermal contact on the **hottest exterior wall of the oven chamber / heater block** (away from cool air inlets) using high-temperature crimp lugs — **never solder** any mains connection near the oven chamber (solder melts at 183–217 °C!).

---

## 2. Mechanical Mounting, Wire Specs & Datasheet Torque Values

| Component | Datasheet Mounting / Wiring Spec | Notes |
|---|---|---|
| **`U1` Crydom `D2410PG` SSR** (`d2410pg_datasheet.pdf`) | Mount aluminum baseplate to finned heatsink (or cool metal panel acting as heatsink) with thin thermal paste; mounting screw torque **18–20 in-lb (2.0–2.2 N·m)**; AC load terminals `1`/`2` (#8-32 UNC) torque **18–20 in-lb (2.0–2.2 N·m)**; DC control terminals `3`/`4` (#6-32 UNC) torque **13–15 in-lb (1.5–1.7 N·m)**. | Built-in green LED (`G` option) shows DC control active. Install plastic touch-safe cover over AC terminals `1`/`2`. |
| **`PS1` Delta `PMT-12V35W2BA`** (`pmt-35w_spec.pdf`) | Enclosed convection-cooled chassis (`99 × 82 × 29 mm`); leave ≥ 20 mm airflow clearance around ventilation slots; M3.5 × 5 terminal block accepts **18–12 AWG** insulated fork/ring crimp lugs; keep integrated plastic terminal cover (`2BA` variant) closed at all times. | Built-in green DC OK LED. Mount outside oven heat zone (`< 50 °C` ambient). |
| **`F1` Mains Fuse + IP2X Holder** (`docs/procurement.md` §2) | 5 × 20 mm **ceramic slow-blow (T)** 250 VAC fuse sized from oven rating label (`I_run = P_oven / 240 V` → next standard T rating: `T5 A` for 1000 W, `T6.3 A` for 1200 W, `T8 A` for 1500 W). Panel-mount finger-safe IP2X holder with cover. | Live (`L`) enters rear/center pin of fuse holder so unscrewing cap de-energizes exposed contact. |
| **`K1` Thermal Cut-Out** (`docs/procurement.md` §1) | `250–300 °C`, ≥ 10 A / 250 VAC, manual-reset bimetal preferred (or one-shot thermal fuse). Crimp-only high-temp spade/butt splices (zero solder!). | Wired strictly in series between `U1` pin `2` (`L_SWITCHED`) and heater element `J2.1` (`L_HEATER`). |
| **Mains wiring (`J1`, `F1`, `PS1`)** | NZ AS/NZS color code: **Brown = Live (`L`)**, **Blue = Neutral (`N`)**, **Green/Yellow = PE**. Minimum **1.0 mm² (18 AWG)** 300/500 V double-insulated flex + cable gland strain relief at `J1`. | Use insulated crimp lugs/ferrules; zero stray copper strands. |
| **Oven chamber wiring (`U1.2` → `K1` → `J2`)** | **High-temperature fiberglass-braided silicone/PTFE wire** (≥ 200 °C continuous, ≥ 1.0 mm² / 18 AWG) with uninsulated high-temp nickel/steel crimp terminals + fiberglass sleeving. | Reuse/match existing oven high-temp wiring grade; never use PVC wire inside the oven cavity. |
| **PE Bonding (`J3`)** | Dedicated M4 brass/steel stud or bolt on bare scraped oven metal chassis + star lock-washer + ring lug (`Green/Yellow`, ≥ 1.0 mm²). Bond **both** oven metal chassis and `PS1` `FG/PE` back to `J1` PE pin. | Never share a PE stud with a mechanical structural bolt that could loosen; verify `< 0.1 Ω` everywhere. |
| **K-Type Thermocouple (`J1` on control sheet)** | **Ungrounded** fiberglass/mineral-insulated K-type probe entering chamber through existing vent/grommet; tip suspended near PCB tray center (not touching metal wall or quartz heater tube). | Keep thermocouple leads ≥ 25 mm away from AC heater wires to avoid 50 Hz pickup. |

---

## 3. Exact Point-to-Point Oven Mains Wiring Table

*Match existing desktop oven internal thermostat/timer bypass:*
- **Option A (recommended):** Bypass the oven's mechanical timer and set/bypass its mechanical bimetal thermostat ONLY AFTER `K1` (250–300 °C dedicated safety cut-out) is installed in series with the heating elements (`J2`). Keep the oven's own original mechanical over-temp thermal fuse in series if it is rated ≥ 260 °C (if it is rated `< 240 °C`, replace it with `K1` rated `250–300 °C` so normal lead-free reflow at 245 °C does not nuisance-trip!).
- If the oven has multiple heating elements (top + bottom), preserve the oven's original parallel/series element wiring so total current stays within the oven's nameplate rating (`≤ 10 A` for `D2410PG`).

| Step | Net | From | To | Termination |
|---|---|---|---|---|
| 1 | `MAINS_PE` | `J1.3` (Mains cord Green/Yellow) | `J3.1` (Oven metal chassis PE stud) + `J3.2` (Control box metal, if metallic) + `PS1.3` (`PMT FG`) | M4 ring lugs + star washers; verify `< 0.1 Ω` |
| 2 | `MAINS_N` | `J1.2` (Mains cord Blue) | `J2.2` (Heater elements common Neutral) + `PS1.2` (`PMT N`) | Insulated Wago 221-41x (≥ 32 A / 450 V) or rated barrier strip outside heat zone + high-temp crimp at heater |
| 3 | `MAINS_L` | `J1.1` (Mains cord Brown) | `F1.1` (IP2X fuse holder input, center/rear lug) | Insulated crimp + heat-shrink |
| 4 | `L_FUSED` | `F1.2` (IP2X fuse holder output) | `U1.1` (`D2410PG` terminal `1`) + `PS1.1` (`PMT L`) | Insulated fork/ring lugs (torque `2.0–2.2 N·m` on `U1.1`) |
| 5 | `L_SWITCHED` | `U1.2` (`D2410PG` terminal `2`) | `K1.1` (Thermal cut-out input) | High-temp wire + crimp lug |
| 6 | `L_HEATER` | `K1.2` (Thermal cut-out output) | `J2.1` (Heater elements Live feed) | High-temp wire + high-temp crimp lug |
| 7 | `SSR_CTRL+` / `-` | `U1.3 (+)` / `U1.4 (-)` | Control-side `J2.1 (+12V)` / `J2.2 (Q1 Collector)` | Twisted pair (22 AWG), routed strictly in SELV zone (torque `1.5–1.7 N·m` on `U1.3/4`) |

---

## 4. Thermal Cut-Out (`K1`) Proof Test (Heat-Gun Bench Procedure — Before First Oven Run)

Before closing the oven and energizing mains (`P1.S2.T2` test requirement in `docs/project_plan.md` line 123):
1. With the oven **UNPLUGGED** (`J1` out of wall), connect a DMM in continuity/beep mode across `K1.1` and `K1.2` (disconnect one side from heater so you measure `K1` alone).
2. Confirm `K1` is **CLOSED** (`< 0.5 Ω`) at room temperature.
3. Apply controlled heat to `K1`'s sensing face with a **heat gun** (monitor surface temperature with K-type probe or IR thermometer):
   - Verify `K1` snaps **OPEN** (`OL` / `> 10 MΩ`) cleanly inside its rated `250–300 °C` band.
   - Let `K1` cool below reset temperature; if manual-reset type, verify it stays **OPEN** until the reset button is physically pressed, then returns to `< 0.5 Ω`. (If using a one-shot thermal fuse, test one sacrificial spare from the same batch/lot so the installed fuse remains virgin!)
4. Record the measured trip temperature and continuity readings in `hardware/safety/signoff_h3.md` §3.
