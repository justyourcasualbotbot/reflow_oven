# hazard_analysis.md — Reflow Oven Controller (`reflow_oven`)

**Date:** 2026-11-24 · **Task:** `P1.S1.T2` · **Authority:** `docs/hardware_tech_spec.md` §2–§3, §6 · **Schematics:** `hardware/schematics/power_chain.kicad_sch`, `hardware/schematics/control_side.kicad_sch` · **Standards reference:** AS/NZS 62368-1 / IEC 62368-1 (NZ 240 VAC 50 Hz mains)


> **Amended 2026-12-26 (`P3.S1.T2`), re-reviewed and approved by the Project Lead 2026-12-26 (recorded per explicit chat approval).** Changed: firmware mitigations in `HZ-01`, `HZ-08`, `HZ-09`. Active board: `NUCLEO-F767ZI`, SSR pin **`PF12`** (CN7.20 / D8), MAX31855 `CS` **`PD14`**. `PI2` / `PA8` below are the same signals on the `STM32F746G-DISCO`.
---

## 1. Per-Block Hazard Classification (`hardware_tech_spec.md` §2)

| Functional Block | Schematic Refs | Max Voltage / Energy | Hazard Class | Rationale |
|---|---|---|---|---|
| **Mains Input & Distribution** | `J1`, `F1`, `J3` | 240 VAC rms (340 Vpk), utility mains | **H3** | Utility mains (> 50 VAC); shock and fire hazard |
| **Heater Switching & Runaway Path** | `U1` (AC pins 1–2), `K1`, `J2` | 240 VAC, ≤ 10 A (~1000–1500 W), > 250 °C | **H3** | Utility mains + high thermal energy appliance modification |
| **AC/DC Power Supply Primary** | `PS1` (PMT-12V35W2BA, pins 1–3) | 240 VAC primary, 45 A inrush | **H3** | Primary side connected directly to mains; 4.0 kVAC galvanic isolation to secondary |
| **12 V Rail & LM2596 5 V Buck** | `PS1` (pins 4–5), `C1`, `U2`, `D1`, `L1`, `C2`, `R1`, `R2`, `J6` | 12 VDC / 2.9 A (35 W), 5 VDC / 3 A capable | **H2** | Isolated SELV voltage, but high current & stored cap/inductor energy capable of localized overheating or board damage on short |
| **MCU, Sensor & SSR Control Logic** | `U1` (STM32F746G-DISCO), `U2` (MAX31855), `Q1` (BC547B), `R1`–`R4`, `D1`, `C1`–`C2`, `J1`–`J3` | 5 V / 3.3 V SELV, < 25 mA on control/sensor lines | **H1** | Isolated extra-low voltage, negligible stored energy |

---

## 2. H3 Escalation Artifact Status (`hardware_tech_spec.md` §2)

| Required H3 Artifact / Gate | Location | Status |
|---|---|---|
| Schematic sources (text-mergeable, ERC clean) | `hardware/schematics/{power_chain,control_side}.kicad_sch` | **Complete** (`kicad-cli 8.0.9` ERC: 0 violations) |
| Generated BOM (never hand-edited) | `hardware/bom/{power_chain,control_side}_bom.csv` | **Complete** (generated via `kicad-cli sch export bom`) |
| Hazard analysis (incl. single-fault & misuse) | `hardware/safety/hazard_analysis.md` (this doc) | **Approved by Project Lead (2026-11-25)** |
| Fail-safe design record | `hardware/safety/fail_safe_record.md` | **Approved by Project Lead (2026-11-25)** |
| Isolation / creepage-clearance review | §4 below + verified physically in `P1.S2.T2` | **Design approved (2026-11-25)** (physical check in S1.2) |
| Unpowered verification (continuity, PE, insulation) | `hardware/safety/verification_record_power.md` + `hardware/safety/signoff_h3.md` | **Templates ready** (awaiting lead bench measurements in `P1.S2.T1` / `P1.S2.T2`) |
| Staged power-on plan | `hardware/wiring/breadboard_wiring.md` §5 + `hardware/wiring/oven_wiring.md` | **Complete** (executed in `P1.S2.T1` / `P1.S2.T2`) |
| Load & thermal verification | `hardware/safety/signoff_h3.md` §3 (cut-out heat-gun test) + `P7` soak | **Procedure ready** (executed in `P1.S2.T2` / `P7`) |
| Written H3 desk-review & pre-energising sign-offs | §5 below (**desk review signed 2026-11-25**); `hardware/safety/signoff_h3.md` §5 (**pending `P1.S2.T2`**) | **Desk review approved; H3 pre-energising pending S1.2** |

---

## 3. Hazard Register (Normal Use, Single-Fault, and Foreseeable Misuse)

| ID | Class | Hazardous State | Causes (Normal / Single-Fault / Misuse) | Mitigations | Owners (HW / FW / Proc) | Residual Risk & Verification |
|---|---|---|---|---|---|---|
| **HZ-01** | **H3** | **Thermal runaway / fire** — oven heater stuck ON indefinitely | Single-fault: `U1` (D2410PG SSR) fails shorted (most common SCR/TRIAC failure mode); `Q1` fails C-E shorted; firmware hangs with `PI2` HIGH; corrupted PID gains | 1. **Physical backstop:** `K1` thermal cut-out (250–300 °C, ≥ 10 A 250 VAC, manual reset preferred) wired **in series with heater** (`J2`) opens mains independent of SSR and firmware.<br>2. **Firmware watchdog:** `safety_monitor` enforces max-temp (`F4`), runaway slope (`F3`), output timeout (`F5`), no temperature rise (`F15`), heating while commanded OFF (`F16`), and sensor faults (`F1`/`F2`), driving the SSR pin LOW and latching the heater driver. A hung or crashed MCU is reset by the hardware watchdog or the CPU fault handlers.<br>3. **Procedure:** never leave oven unattended during bring-up or reflow runs; wall plug `J1` within arm's reach. | **HW:** `K1`, `F1`, `J1`<br>**FW:** `safety_monitor`, `oven_control`<br>**Proc:** lead attendance | Low once `K1` trip is proven with heat gun in `P1.S2.T2` and firmware F1–F5 pass in `P2`. |
| **HZ-02** | **H3** | **Mains short-circuit / fire** — high fault current in primary wiring | Insulation chafe against oven metal chassis, loose crimp lug, failed `PS1` primary or heater element short | 1. `F1` **5×20 mm ceramic slow-blow (T) 250 VAC fuse** in series with Live immediately at inlet `J1` (sized to oven wattage label: T6.3 A @ 1200 W / T8 A @ 1500 W; ceramic body for mains breaking capacity).<br>2. High-temperature fiberglass/silicone wire on heater side.<br>3. Mechanical strain relief on mains cordset (`J1`). | **HW:** `F1`, `J1`, high-temp wire<br>**FW:** n/a<br>**Proc:** unpowered short & fuse-rating check (`P1.S2.T2`) | Low; backed by NZ household circuit breaker / RCD. |
| **HZ-03** | **H3** | **Electric shock from energized metal enclosure / oven body** | Single-fault: loose Live wire contacts metal oven chassis or PMT enclosure | 1. **Continuous Protective Earth (PE) bond (`J3`):** M4 ring lugs with star lock-washers bonding mains inlet PE directly to both oven metal chassis and `PS1` FG/PE terminal.<br>2. IP2X finger-safe fuse holder cover (`F1`), `PS1` plastic terminal block cover, SSR safety cover over `U1` terminals 1–2. | **HW:** `J3` PE bond, covers<br>**FW:** n/a<br>**Proc:** PE continuity < 0.1 Ω verified before first mains connection (`P1.S2.T2`) | Low; NZ mains supply RCD trips on earth fault. |
| **HZ-04** | **H3** | **Mains voltage bridges onto low-voltage controller / USB PC** | Insulation breakdown across power supply or SSR, or accidental wiring contact between primary and secondary bundles | 1. `PS1` (Delta PMT-12V35W2BA) carries **4.0 kVAC** reinforced input-to-output galvanic isolation (EN/IEC 62368-1).<br>2. `U1` (Crydom D2410PG) carries **4000 Vrms** input-to-output optical isolation.<br>3. Physical layout maintains **≥ 6.4 mm creepage / clearance** between H3 mains wiring and H2/H1 low-voltage wiring (separate wire bundles, cable ties, no overlapping runs). | **HW:** `PS1`, `U1`, physical separation<br>**FW:** n/a<br>**Proc:** visual spacing & insulation check before energising (`P1.S2.T2`) | Low; never cross H3 and H1/H2 harnesses. |
| **HZ-05** | **H3** | **Live contact during bench work / debugging** | Misuse: probing breadboard or oven wiring while mains plug is connected | 1. Tool-free physical disconnect: mains wall plug (`J1`) unplugged before touching any H3 wiring.<br>2. All Phase 1–3 control bring-up runs on **isolated low-voltage or dummy load**; mains oven connected only after `P1.S2.T2` H3 sign-off. | **HW:** `J1` plug<br>**FW:** n/a<br>**Proc:** strict de-energised work rule (`hardware_tech_spec.md` §3 rule 4) | Low when procedure is followed. |
| **HZ-06** | **H2** | **5 V over-voltage destroys STM32F746G-DISCO (and connected PC USB)** | Single-fault: `R2` open or `R1` shorted on LM2596 feedback (`U2`), or wiring error sending 12 V to `JP2` | 1. Staged energising (`P1.S2.T1`): bring up `PS1` (verify 12.0 V) → bring up `U2` **unloaded** (verify **5.03 V ± 0.15 V** by DMM) BEFORE connecting `J4` to `JP2`.<br>2. 1% metal-film fixed resistors (`R1 = 1.00 kΩ`, `R2 = 3.09 kΩ`, no fragile trimmer pot) + `C4 = 10 nF` stability cap.<br>3. `PS1` built-in OCP/OVP/OTP. | **HW:** `U2`, `R1`/`R2`, `C4`, `PS1`<br>**FW:** n/a<br>**Proc:** unloaded voltage verification before board attachment | Low; add 5.6 V SMBJ TVS diode + polyfuse on P9 PCB. |
| **HZ-07** | **H2** | **USB / external 5 V power contention on STM32F746G-DISCO** | Misuse: leaving `JP1` on `5V link` while feeding 5 V to `JP2`, or plugging ST-Link USB before external 5 V | 1. Follow **UM1907 Rev 8 §6.4–§6.5**: set `JP1` strictly to **`5V ext`** when powered from `JP2`.<br>2. Power sequence: energize external 5 V first (verify red `LD2` ON), then connect ST-Link USB cable. | **HW:** `JP1`, `JP2`<br>**FW:** n/a<br>**Proc:** documented in `breadboard_wiring.md` §4–§5 | Low; verified visually before powering on. |
| **HZ-08** | **H1→H3** | **Heater spuriously energized during MCU reset, boot, SWD halt, or crash** | Default GPIO state after reset drives NPN `Q1` ON (specifically: draft pin `PB4` is `NJTRST` with **internal pull-up enabled at reset** per RM0385 §7.4.4!) | 1. **Pin change (design fix):** moved SSR drive to **`PI2` (Arduino D8, CN7 pin 1)**, which resets to floating Hi-Z input (`MODER=0, PUPDR=0`).<br>2. **Hardware pull-down:** `R2 = 10 kΩ` from `Q1` Base to `GND` holds `V_base = 0.00 V` (SSR OFF) during reset, boot, or a broken jumper wire. **It does not cover a crash or debug halt while the pin is driven HIGH**, because a push-pull output overrides 10 kΩ.<br>3. Active-HIGH drive requires deliberate firmware `PI2 = 1` + `D1` amber LED shows whenever SSR control is energized.<br>4. **Crash / hang:** CPU fault handlers drive the pin LOW and reset; the IWDG resets a hung MCU within 0.68–1.89 s.<br>5. **Debug halt is NOT mitigated:** OpenOCD freezes the IWDG while the core is halted. | **HW:** `PI2`, `R2 (10 kΩ)`, `Q1`, `D1`<br>**FW:** `oven_control`, `safety_monitor`<br>**Proc:** verify `D1` stays OFF across MCU RESET button presses; run the `target-drill` build on the SELV bench; **never attach a debugger with mains connected** | Low: reset and boot are covered by hardware, crash and hang by the watchdog, debug halt by procedure only. |
| **HZ-09** | **H1→H3** | **False low temperature reading causes controller to drive 100% heat** | Thermocouple open circuit, short to GND/VCC, reversed polarity, or grounded probe touching mains-referenced chassis | 1. Use **ungrounded** K-type thermocouple (required by MAX31855; grounded probe triggers `SCG` fault or ground-loop error).<br>2. `C2 = 10 nF` RF filter across `T+`/`T-` (MAX31855 datasheet).<br>3. Firmware `temp_sampling` decodes MAX31855 `OC`/`SCG`/`SCV` fault bits + staleness → `safety_monitor` trips output OFF (`F1`/`F2`); `F15` `NO_TEMP_RISE` catches a probe that fell out (valid but flat reading for 60 s at ≥ 80 % duty). Limits use the uncalibrated reading when it is hotter, so a calibration offset cannot raise a trip point. | **HW:** ungrounded K-type probe, `C2`<br>**FW:** `temp_sampling`, `safety_monitor`<br>**Proc:** verify polarity (touch probe → temp rises) and open-probe disconnect drill (`P2`) | Low; covered by the F1/F2/F15 fault matrix and the `K1` hardware backstop. `F15` limits are provisional until tuned on the dummy load and in the oven. |
| **HZ-10** | **H1** | **MAX31855 permanent damage from 5 V supply/logic** | Misuse: wiring MAX31855 `VCC` to `+5V` instead of `+3V3` (MAX31855 Abs Max `VCC = +4.0 V`) | Wire `U2` strictly to STM32F746G-DISCO `CN6` pin 4 (`+3V3`) and verify 3.30 V by DMM before inserting MAX31855 module. | **HW:** `CN6` pin 4 (`+3V3`)<br>**FW:** n/a<br>**Proc:** polarity & rail check before inserting module | Very low. |

---

## 4. Isolation & Spacing Review (H3 Primary vs H2/H1 Secondary)

- **Galvanic barriers:**
  - `PS1` (**Delta PMT-12V35W2BA**, `pmt-35w_spec.pdf`): Input-to-Output **4.0 kVAC**, Input-to-FG **2.0 kVAC**, Output-to-FG **1.25 kVAC**; built-in plastic terminal cover (`2BA` variant).
  - `U1` (**Sensata/Crydom D2410PG**, `d2410pg_datasheet.pdf`): Dielectric strength Input/Output/Base **4000 Vrms**, insulation resistance ≥ 10⁹ Ω @ 500 VDC; UL/CSA/TÜV/CE EN60950-1.
- **Physical spacing target (AS/NZS 62368-1 / IEC 62368-1, 240 VAC rms, Pollution Degree 2, Overvoltage Category II):**
  - Reinforced insulation minimum: **≥ 6.4 mm creepage / ≥ 4.0 mm clearance** (design target: **≥ 10 mm physical separation** between any exposed H3 primary terminal/conductor and any H2/H1 wire or conductive low-voltage part).
  - Mains wire bundle (`J1`, `F1`, `U1` pins 1–2, `K1`, `J2`, `PS1` pins 1–3) routed strictly on the H3 side of the chassis; low-voltage bundle (`PS1` pins 4–5, LM2596 buck, STM32F746G-DISCO, MAX31855, `U1` pins 3–4) routed separately on the H2/H1 side.

---

## 5. H3 Design Desk-Review Checklist & Lead Sign-Off (`hardware_tech_spec.md` §2, §6)

> **Rule:** An agent never signs off its own H3 output. For this solo project, the **project lead** completes and signs this checklist before any H3 wiring is assembled or energized in Stage S1.2.

- [x] Both schematics (`power_chain.kicad_sch`, `control_side.kicad_sch`) visually reviewed by the Project Lead (2026-11-25) and ERC clean (0 violations).
- [ ] Oven rating label checked and `F1` overcurrent protection selected per `docs/procurement.md` §2 (recorded wattage: `______ W`, device/MPN: `__________________`) — *required before `P1.S2.T2` H3 oven wiring*.
- [ ] `K1` thermal cut-out selected (`250–300 °C` **opening** temp, ≥ 10 A / 250 VAC, manual-reset or one-shot TCO preferred) and physical mounting point on oven heater block identified — *required before `P1.S2.T2` H3 oven wiring*.
- [x] PE bonding points (`J3`), mains strain relief (`J1`), and ≥ 10 mm H3-to-H1/H2 physical wire separation plan confirmed.
- [ ] All to-procure items ordered/on-hand (`F1`, `K1`, 32 GB FAT32 microSD card) — *ordering in progress (2026-11-25)*.

**Reviewer (Project Lead):** `Project Lead (recorded per explicit chat approval)` · **Date:** `2026-11-25` · **Outcome:** `[x] APPROVED FOR S1.2 (BREADBOARD H1/H2)` / `[ ] H3 OVEN ENERGIZING` *(H3 oven mains sign-off remains gated on `hardware/safety/signoff_h3.md` §5 and final `F1`/`K1` selection)*
