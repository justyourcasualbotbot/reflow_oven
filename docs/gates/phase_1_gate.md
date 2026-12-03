# Phase 1 Gate Guide — Hardware (Breadboard First)

**Phase:** 1 — Hardware · **Status:** **Stage S1.1 (Design) COMPLETE** · **Desk Review (`hazard_analysis.md` §5) SIGNED (2026-11-25)** · **Stage S1.2 (`P1.S2.T1` Breadboard) IN PROGRESS BY LEAD**

---

## 1. What Stage S1.1 Built & Verified (Committed on `main`)

| Task | Deliverables | Automated Verification |
|---|---|---|
| **`P1.S1.T1` — KiCad feasibility spike** | `hardware/notes/kicad_spike.md` (`tmp/kicad_spike/` git-ignored) | `kicad/kicad:8.0` (`kicad-cli 8.0.9`) ERC 0 violations, BOM CSV, netlist, SVG, PDF — zero Python |
| **`P1.S1.T2` — Power chain design** | `hardware/schematics/power_chain.kicad_{pro,sch}`, `reflow_oven.kicad_sym`, `sym-lib-table`, `hardware/bom/power_chain_bom.csv`, `hardware/safety/hazard_analysis.md` (**desk review signed 2026-11-25**), `hardware/safety/fail_safe_record.md` | `kicad-cli 8.0.9` ERC: **0 violations**; 13/13 nets verified; 19-row generated BOM |
| **`P1.S1.T3` — Control-side design** | `hardware/schematics/control_side.kicad_{pro,sch}`, `hardware/bom/control_side_bom.csv`, `hardware/wiring/pin_map.md` (**VERIFIED**), `hardware/wiring/breadboard_wiring.md` | `kicad-cli 8.0.9` ERC: **0 violations**; 13/13 nets verified; 14-row generated BOM; `PB4` (`NJTRST` reset pull-up) replaced with fail-safe `PI2` (`D8`) |

---

## 2. Your Current Task: `P1.S2.T1` — Staged Breadboard Build & Verification Runbook

> [!TIP]
> **Single-Workbook Bench Flow (Recommended — Zero File Switching):**
> Open the all-in-one workbook **[`hardware/safety/bench_bringup_workbook.md`](../../hardware/safety/bench_bringup_workbook.md)** alongside the printable schematic for your current stage below. It combines every wiring table, component pinout, unpowered check, powered check, expected output, measurement fill-in box, and sign-off block for **Stages 1–4 (`P1.S2.T1`)**, optional **Stage 4B (`P2.S2.T3`)**, and **Stage 5 (`P1.S2.T2` H3 mains)** in one file:
> - **Stage 1 (12 V rail only):** [`stage1_12v_rail.pdf`](../../hardware/schematics/bringup/render/stage1_12v_rail.pdf) · [`stage1_12v_rail.svg`](../../hardware/schematics/bringup/render/stage1_12v_rail.svg) · [`stage1_12v_rail.kicad_sch`](../../hardware/schematics/bringup/stage1_12v_rail.kicad_sch)
> - **Stage 2 (LM2596 5.03 V buck unloaded):** [`stage2_5v_buck.pdf`](../../hardware/schematics/bringup/render/stage2_5v_buck.pdf) · [`stage2_5v_buck.svg`](../../hardware/schematics/bringup/render/stage2_5v_buck.svg) · [`stage2_5v_buck.kicad_sch`](../../hardware/schematics/bringup/stage2_5v_buck.kicad_sch)
>   - *Alternative Option C (`1.5k` / `1.8k+1.8k+1.0k`, `C1=100µF/35V`, `C4` omitted → `5.00 V`):* [`stage2_5v_buck_alt_option_c.pdf`](../../hardware/schematics/bringup/render/stage2_5v_buck_alt_option_c.pdf) · [`stage2_5v_buck_alt_option_c.svg`](../../hardware/schematics/bringup/render/stage2_5v_buck_alt_option_c.svg) · [`stage2_5v_buck_alt_option_c.kicad_sch`](../../hardware/schematics/bringup/stage2_5v_buck_alt_option_c.kicad_sch)
> - **Stage 3 (DISCO + BC547B SSR driver):** [`stage3_disco_ssr.pdf`](../../hardware/schematics/bringup/render/stage3_disco_ssr.pdf) · [`stage3_disco_ssr.svg`](../../hardware/schematics/bringup/render/stage3_disco_ssr.svg) · [`stage3_disco_ssr.kicad_sch`](../../hardware/schematics/bringup/stage3_disco_ssr.kicad_sch)
> - **Stage 4 / 4B (MAX31855K 3.3 V + Phase 2 live test):** [`stage4_max31855.pdf`](../../hardware/schematics/bringup/render/stage4_max31855.pdf) · [`stage4_max31855.svg`](../../hardware/schematics/bringup/render/stage4_max31855.svg) · [`stage4_max31855.kicad_sch`](../../hardware/schematics/bringup/stage4_max31855.kicad_sch)
> - **Stage 5 (`P1.S2.T2` H3 240 VAC oven mains):** [`stage5_h3_oven.pdf`](../../hardware/schematics/bringup/render/stage5_h3_oven.pdf) · [`stage5_h3_oven.svg`](../../hardware/schematics/bringup/render/stage5_h3_oven.svg) · [`stage5_h3_oven.kicad_sch`](../../hardware/schematics/bringup/stage5_h3_oven.kicad_sch)

> [!IMPORTANT]
> **Do NOT wire everything up first before testing.** Build and verify in the **4 explicit stages** below — power rails before loads (`hardware_tech_spec.md` §6). That guarantees a wiring mistake on the 12 V → 5 V buck cannot damage the STM32F746G-DISCO, and a 5 V vs 3.3 V mistake cannot destroy the MAX31855.
>
> **Do NOT connect H3 mains or the oven during `P1.S2.T1`.** Leave `breadboard_wiring.md` **§2 (Part A — H3 Mains)** and `D2410PG` AC terminals `1` and `2` completely unconnected.

*(Legacy split files remain intact if preferred: `hardware/wiring/breadboard_wiring.md` + `hardware/safety/verification_record_power.md`.)*

---

### Stage 1 — 12 V Supply Rail Only (Buck Disconnected)

**Goal:** Prove clean `12.0 V` polarity before anything else touches it.

1. **Wire (power OFF):**
   - Connect a **current-limited bench supply** set to **`12.0 V`, `0.5 A` limit** (preferred) — or isolated `PS1` secondary `+V`/`-V` if already tested — to a dedicated `+12V` and `GND` rail on the breadboard.
   - Leave **everything else disconnected** (no `U2` LM2596, no DISCO, no `Q1`, no MAX31855).
2. **Test (power ON):**
   - Run checks **`P1` and `P2`** in `verification_record_power.md` (**§2 Stage 2A**): confirm `12.00 V ± 0.30 V` (`11.70–12.30 V`) with correct polarity and `< 20 mA` idle draw.
3. **Power OFF** the 12 V supply before moving to Stage 2.

---

### Stage 2 — LM2596 5 V Buck (UNLOADED — DISCO Still Disconnected!)

**Goal:** Prove the buck regulates to **`5.03 V ± 0.15 V`** before ever connecting it to the STM32F746G-DISCO.

1. **Wire (12 V power OFF):**
   - Follow `breadboard_wiring.md` **§1 (`U2 — LM2596TV-ADJG`)** and **§3 (`Part B — H2 12 V → 5 V LM2596 Buck Wiring`)**:
     - Place `U2` (`LM2596TV-ADJG`), `C1 (470 µF / 25 V)`, `D1 (1N5824` — banded cathode to `U2` pin 2 `OUT`, anode to `GND`), `L1 (47 µH / 3 A)`, `C2 (220 µF)`, `C3 (100 nF)`, `R1 (1.00 kΩ 1%)`, `R2 (3.09 kΩ 1%)`, and `C4 (10 nF)`.
     - Strap `U2` pin 5 (`ON/OFF`) directly to `GND` (pin 3).
     - Terminate the buck output on an **open, unconnected `+5V` / `GND` test point (`J4`)** — do **NOT** wire `J4` to the STM32F746G-DISCO yet.
     - Keep `Q1` (BC547B) and `U2` (MAX31855) off the breadboard for now.
2. **Unpowered Tests FIRST (12 V power OFF, DMM on Ω / diode mode):**
   - Run checks **`U1`, `U2`, `U5`, `U6`, `U7`, `U8`** in `verification_record_power.md` (**§1**):
     - `U1` (`+12V ↔ GND > 1 kΩ`), `U2` (`+5V ↔ GND > 1 kΩ`), `U5` (`R1 = 1.00 kΩ`, `R2 = 3.09 kΩ`), `U6` (`ON/OFF` strapped to `GND < 1 Ω`), `U7` (`1N5824` cathode on `SW_NODE`), `U8` (`C1`/`C2` negative stripes on `GND`).
   - Do **not** apply power until all six checks pass.
3. **Powered Tests (12 V @ `0.5 A` limit ON, `J4` STILL UNCONNECTED):**
   - Run checks **`P3`, `P4`, `P5`, `P6`** in `verification_record_power.md` (**§2 Stage 2B**):
     - **`P3` (HARD GATE):** `J4.1 (+5V)` to `J4.2 (GND)` **must read `4.88–5.18 V`** (`5.03 V ± 0.15 V`). If it is outside that window, **STOP** and fix `R1`/`R2`/`FB` wiring — never connect the DISCO to an out-of-spec 5 V rail.
     - `P4` (`< 100 mV` AC ripple), `P5` (`< 30 mA` unloaded input current), `P6` (`U2`/`L1`/`D1` cool `< 40 °C` after 2 min).
4. **Power OFF** the 12 V supply before moving to Stage 3.

---

### Stage 3 — STM32F746G-DISCO Power + BC547B Low-Side SSR Driver (MAX31855 Still Out!)

**Goal:** Prove the STM32F746G-DISCO boots cleanly on your 5 V buck, generates a healthy `3.30 V` rail, and holds the SSR **fail-safe OFF** across reset, idle, and disconnected-wire faults before touching the MAX31855.

1. **Wire (12 V power OFF, ST-Link USB unplugged):**
   - **Board power (`breadboard_wiring.md` §4 → C1 `Board Power & Jumper Setup`):**
     - Move **`JP1`** jumper on the STM32F746G-DISCO to **`5V ext`** (per UM1907 §6.4).
     - Wire buck `J4.1 (+5V)` → DISCO `JP2 (+5V)` and `J4.2 (GND)` → DISCO `JP2 (GND)` (shared with breadboard star `GND`).
   - **SSR low-side driver (`breadboard_wiring.md` §1 `Q1` & `U1` pinouts + §4 → C3 `Low-Side NPN SSR Driver`):**
     - Wire `Q1` (`BC547B`, flat face toward you, left→right = `1:C, 2:B, 3:E`), `R1 (2.2 kΩ)` from `CN7.1 (D8 / PI2)` to `Q1.B`, `R2 (10 kΩ)` from `Q1.B` to `GND`, `Q1.E` to `GND`, `R4 (1.0 kΩ)` + amber LED `D1` from `+12V` to `Q1.C`.
     - Wire `D2410PG` **DC control terminals `3 (+)` → `+12V` and `4 (-)` → `Q1.C` ONLY**. Leave AC terminals `1` and `2` completely bare and disconnected!
   - **Keep the MAX31855 eval board disconnected** until `P8` proves `CN6.4` is `3.30 V`.
2. **Unpowered Tests FIRST (12 V power OFF, USB unplugged):**
   - Run checks **`U3`, `U9`, `U10`, `U12`** in `verification_record_power.md` (**§1**):
     - `U3` (`CN6.4 +3V3 ↔ CN6.6 GND > 500 Ω`), `U9` (`Q1` pinout + `R2 = 10.0 kΩ` Base-to-GND + Emitter `< 1 Ω` to GND), `U10` (`R1 = 2.20 kΩ` `CN7.1` to `Q1.B`), `U12` (`JP1` physically on `5V ext`).
3. **Powered Board & Rail Tests (raise 12 V limit to `1.0 A`):**
   - Turn **12 V power ON FIRST** (confirm red `LD2` lights on DISCO — UM1907 §6.5), **THEN** plug ST-Link USB into PC if checking serial output.
   - Run checks **`P7`, `P8`, `P9`, `P10`** in `verification_record_power.md` (**§2 Stage 2C**):
     - `P7` (loaded `+5V` = `4.85–5.20 V`), **`P8` (`CN6.4 +3V3` = `3.20–3.40 V` — gates Stage 4!)**, `P9` (`12 V` current `< 500 mA`), `P10` (`scripts/monitor.sh` + RESET prints `reflow_oven: hello world`).
4. **Powered Fail-Safe & SSR Driver Tests (AC terminals `1`–`2` still empty!):**
   - Run checks **`F1` through `F5`** in `verification_record_power.md` (**§3**):
     - `F1`: Hold DISCO **RESET** → amber `D1` **OFF**, `D2410PG` green LED **OFF**, `V(J2.1 − J2.2) < 0.2 V`.
     - `F2`: Release **RESET** (firmware idle) → `D1` & SSR LED remain **OFF**, `< 0.2 V`.
     - `F3`: Unplug `PI2` jumper at `CN7.1` → `Q1` Base measures `0.00 V`, `D1` & SSR stay **OFF**.
     - `F4`: Briefly touch the disconnected `R1.1` jumper to `CN6.4 (+3V3)` → `D1` **ON**, `D2410PG` green LED **ON**, `Vce < 0.25 V`, `V_ssr ≈ 11.7–12.0 V`.
     - `F5`: Release `R1.1` from `+3V3` → `D1` & SSR LED extinguish **immediately** (`< 0.2 V`). Reconnect `R1.1` to `CN7.1 (PI2)`.
5. **Unplug USB, then Power OFF** the 12 V supply before moving to Stage 4.

---

### Stage 4 — MAX31855K Breakout (`3.3 V ONLY`) + `P1.S2.T1` Sign-Off

**Goal:** Wire the thermocouple amplifier strictly onto the verified `3.3 V` rail and close `P1.S2.T1`.

1. **Wire (12 V power OFF, USB unplugged):**
   - Follow `breadboard_wiring.md` **§4 → C2 (`MAX31855K Eval Board ↔ STM32F746G-DISCO`)**:
     - `CN6.4 (+3V3)` → `VCC` + `C1 (100 nF)` to `GND`
     - `CN6.6 (GND)` → `GND`
     - `CN7.6 (D13 / PI1)` → `SCK`
     - `CN7.5 (D12 / PB14)` → `SO` (`MISO`)
     - `CN7.3 (D10 / PA8)` → `CS` + `R3 (10 kΩ)` pull-up to `CN6.4 (+3V3)`
     - K-type thermocouple (`T+` yellow / `T-` red) + `C2 (10 nF)` across `T+`/`T-`
2. **Unpowered Tests FIRST (12 V power OFF, USB unplugged):**
   - Run checks **`U4` and `U11`** in `verification_record_power.md` (**§1**):
     - **`U4` (CRITICAL):** DMM confirms MAX31855 `VCC` has **open circuit (`> 100 kΩ`)** to both `+5V` and `+12V` (5 V permanently destroys the MAX31855!).
     - `U11`: `R3 = 10.0 kΩ` measured between `CN7.3 (PA8)` and `CN6.4 (+3V3)`.
3. **Powered Test (12 V ON first, then USB):**
   - Run check **`F6`** in `verification_record_power.md` (**§3**): confirm `VCC` at MAX31855 = `3.30 V ± 0.10 V`, chip stays cool, and `CS` (`PA8`) idles at `~3.3 V`.
4. **Sign Off `P1.S2.T1`:**
   - Record any wiring/part tweaks in `verification_record_power.md` **§4**, and sign **§5** (`PASS — READY FOR P1.S2.T2`).
5. **Optional — Immediate Phase 2 Bench Bring-Up (`P2.S2.T3`, H1 3.3 V only, zero mains!):**
   - Since the MAX31855 and `PI2` are now wired and verified, you can immediately flash Phase 2 firmware (`scripts/build.sh target-debug && scripts/flash.sh target-debug && scripts/monitor.sh`) and run checks `B1`–`B6` in `hardware/notes/bringup_sensing.md` to verify live thermocouple readings and open-probe SSR hold-off right away!

---

## 3. Next After Breadboard Passes: `P1.S2.T2` — Oven Modification & H3 Sign-Off

Wait until:
1. `verification_record_power.md` (`P1.S2.T1`) is signed **PASS**, AND
2. Your ordered safety parts (`F1` overcurrent protection + `K1` 250–300 °C ≥ 10 A thermal cut-out) arrive and are recorded in `hazard_analysis.md` §5.

Then follow **`hardware/wiring/oven_wiring.md`** and complete every check in **`hardware/safety/signoff_h3.md`**:
1. Run the **heat-gun trip test** on `K1` (`oven_wiring.md` §4 → `signoff_h3.md` §3).
2. Wire H3 mains with the plug **UNPLUGGED** (`oven_wiring.md` §1–§3: PE bond `J3` `< 0.1 Ω`, `J1` → `F1` → `U1` → `K1` → `J2`, ≥ 10 mm separation from SELV).
3. Complete unpowered H3 checks `H3-U1`–`H3-U10` (`signoff_h3.md` §1–§2), sign `signoff_h3.md` §5, and run the staged first mains check with the wall plug within reach.

---

## 4. Closing Phase 1 (`phase-1` Tag)

Once `verification_record_power.md`, `signoff_h3.md`, and final `F1`/`K1` MPNs in `hazard_analysis.md` §5 are filled in and signed, tell the agent — it will update schematic MPNs, regenerate BOMs, run `kicad-cli` ERC, update `docs/worklog.md`, commit, and cut the annotated **`phase-1`** tag.
