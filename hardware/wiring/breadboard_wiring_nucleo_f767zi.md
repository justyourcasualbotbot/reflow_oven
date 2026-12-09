# breadboard_wiring_nucleo_f767zi.md — Pin-to-Pin Wiring Guide (`NUCLEO-F767ZI`)

**Date:** 2026-12-09 · **Task:** `P2.S4.T3` · **Board:** `NUCLEO-F767ZI` (`MB1137`, `STM32F767ZIT6`) · **Pin authority:** [pin_map_nucleo_f767zi.md](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/wiring/pin_map_nucleo_f767zi.md) (VERIFIED against `UM1974 Rev 11`, `DS11532`, `RM0410 Rev 5`)

**Stage Schematics (0 ERC violations):**
- **Stage 3 (Nucleo + SSR Driver):** [stage3_nucleo_ssr.pdf](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage3_nucleo_ssr.pdf) · [stage3_nucleo_ssr.svg](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage3_nucleo_ssr.svg)
- **Stage 4 (Nucleo + MAX31855K):** [stage4_nucleo_max31855.pdf](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage4_nucleo_max31855.pdf) · [stage4_nucleo_max31855.svg](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage4_nucleo_max31855.svg)

> [!IMPORTANT]
> **Reuse your already-passed breadboard hardware!**
> Your Stage 1 (`12.0 V` rail), Stage 2 Alt Option C LM2596 buck (`5.10 V` verified, `R1=1.5 kΩ`, `R2=1.8+1.8+1.0 kΩ`, `C1=100 µF/35 V`, `D1=1N5822`), and Stage 3 BC547B + `D2410PG` SSR driver (`F1–F5` verified) do **NOT** need to be rebuilt. Simply disconnect the failed DISCO and connect the `NUCLEO-F767ZI` per the staged tables below.

---

## 0. Step 0 — Quick USB-Only Sanity Flash (Before Wiring to Breadboard)

Before attaching **any** breadboard wires to the `NUCLEO-F767ZI`, verify the brand-new board standalone over USB:
1. Check factory jumpers on `NUCLEO-F767ZI` (`UM1974` §7.4 & Table 8):
   - **`JP3`** on **`U5V`** (pins **3–4**, middle position)
   - **`JP1`** **OFF**
   - **`JP5`** (`IDD`) **ON**
   - **`CN4`** (both ST-Link SWD jumpers) **ON**
2. Plug USB Micro-B into **`CN1`** (ST-Link USB at top edge — **NOT** `CN13` user USB at bottom edge!).
3. Confirm green **`LD6` (PWR)** lights up and **`LD4` (COM)** settles steady.
4. Flash and monitor the new Nucleo firmware:
   ```bash
   scripts/build.sh target-debug
   scripts/flash.sh target-debug
   scripts/monitor.sh
   ```
5. Press the **black `B2` (RESET)** button:
   - Console prints `reflow_oven: hello world`, then 1 Hz `sensing: ... state=NOISE faults=0x0010 ssr=OFF` (normal because MAX31855 isn't wired yet!).
   - Green **`LD1` (`PB0`)** turns ON (firmware running) and Red **`LD3` (`PB14`)** turns ON (sensor fault flagged because MAX31855 is disconnected).
6. **Unplug USB `CN1`** before moving to Stage 3 wiring.

---

## 1. Stage 3 (Nucleo) — External 5 V Power & SSR Driver Connection

**Open Schematic:** [stage3_nucleo_ssr.pdf](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage3_nucleo_ssr.pdf)

> [!CAUTION]
> **Power-Up Order (`UM1974` §7.4.2):** When `JP3` is on **`E5V` (pins 1–2)** and `JP1` is **OFF**, you **MUST turn ON the 12 V / 5.10 V external supply FIRST** (verify green `LD6` PWR turns ON) and **THEN plug USB `CN1`**! Never plug USB `CN1` first while `JP3` is on `E5V`.
>
> **Leave the MAX31855 breakout DISCONNECTED during Stage 3** until `P8` (`CN8.7 = 3.30 V ± 0.10 V`) passes!

### 1.1 Jumper & Pin-to-Pin Wiring (12 V OFF, USB Unplugged)

| Block | Net | NUCLEO-F767ZI Header / Pin | MCU Pin / Silkscreen | To (Breadboard) | Notes |
|---|---|---|---|---|---|
| **Power Jumper** | `JP3` | **`JP3` pins 1–2** (`E5V` silkscreen) | — | Move jumper from `U5V` (3–4) to **`E5V` (1–2)** | `UM1974` Table 8; keep **`JP1` OFF**, **`JP5` ON** |
| **External 5 V** | `+5V` | **`CN11` pin 6** *(left morpho outer/even column, 3rd pin down from top)* | **`E5V`** (`4.75–5.25 V`) | Stage 2 Alt C Buck **`+5V` (`5.10 V`)** | **Double-check `CN11.6` against `UM1974` Table 21 (`2=PC11, 4=PD2, 6=E5V, 8=GND`)!** |
| **Common GND** | `GND` | **`CN11` pin 8** *(directly below `CN11.6`)* **or** `CN8` pin 11 | `GND` | Breadboard Star **`GND`** | Verify `< 1 Ω` to buck `GND` and `Q1` Emitter |
| **SSR Drive** | `SSR_DRV_GPIO` | **`CN7` pin 20** *(Arduino **`D8`** silkscreen)* | **`PF12`** (Hi-Z at reset) | Existing **`R1.1` (`2.2 kΩ`)** → `Q1` BC547B Base | Same Arduino `D8` label as DISCO! Existing `R2 = 10 kΩ` pull-down stays on `Q1` Base → `GND` |
| **3.3 V Probe** | `+3V3` / `GND` | **`CN8` pin 7** (`+3.3 V`) & **`CN8` pin 11** (`GND`) | `3.3 V` out (`U6`) | **DMM probes ONLY in Stage 3** | Leave MAX31855 out until `P8` reads `3.20–3.40 V` |

### 1.2 Stage 3 Checks (Record in `bench_bringup_workbook.md` §Nucleo Addendum)
1. **Unpowered FIRST (12 V OFF, USB Unplugged):**
   - `N-U3`: Measure `CN8.7 (+3.3 V)` ↔ `CN8.11 (GND)` → must be **`> 500 Ω`** (verify healthy board before power!).
   - `N-U9`: Confirm `Q1` Base ↔ `GND` = `10.0 kΩ ± 2%` and `Q1` Emitter ↔ `GND` `< 1 Ω`.
   - `N-U10`: Confirm `CN7.20 (D8 / PF12)` ↔ `Q1` Base = `2.20 kΩ ± 2%`.
   - `N-U12`: Visual check **`JP3` on `E5V` (1–2)**, **`JP1` OFF**, **`JP5` ON**, **`CN11.6` = `+5V`**, **`CN11.8` = `GND`**.
2. **Powered (12 V bench supply @ `1.0 A` limit ON FIRST → check green `LD6` ON → THEN plug USB `CN1`):**
   - `N-P7`: Loaded `+5V` at `CN11.6` ↔ `CN11.8` = **`4.85–5.20 V`**.
   - `N-P8`: Board `+3.3 V` at `CN8.7` ↔ `CN8.11` = **`3.20–3.40 V`** *(GATES STAGE 4!)*.
   - `N-P9`: 12 V supply current `< 500 mA` (typically `60–180 mA` on Nucleo, much lower than DISCO!).
   - `N-P10`: `scripts/monitor.sh` + press black **`B2` (RESET)** → prints `reflow_oven: hello world`.
   - `N-F1`–`N-F5`: Hold `B2` RESET → `D1` & `D2410PG` LED **OFF** (`V_ssr < 0.2 V`); release RESET → **OFF**; unplug `D8` (`PF12`) → `Q1` Base `0.00 V`, **OFF**; briefly touch `R1.1` to `CN8.7 (+3.3 V)` → `D1` & SSR LED **ON** (`V_ce < 0.25 V`, `V_ssr ≈ 11.8 V`); release → instant **OFF**; reconnect `R1.1` to `CN7.20 (D8 / PF12)`.
3. **Unplug USB `CN1`, then turn 12 V power OFF** before wiring Stage 4.

---

## 2. Stage 4 (Nucleo) — MAX31855K Breakout (`SPI1`, **3.3 V ONLY**)

**Open Schematic:** [stage4_nucleo_max31855.pdf](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/schematics/bringup/render/stage4_nucleo_max31855.pdf)

> [!CAUTION]
> **MAX31855 ABSOLUTE MAXIMUM `VCC` = `4.0 V`!**
> Wire `VCC` strictly to **`CN8` pin 7 (`+3.3 V`)** — **NEVER** to `+5V` (`CN8.9` / `CN11.6`) or `+12V`! Also note `PA5` (`D13`) is a `TTa` (3.3 V only) MCU pin.

### 2.1 Pin-to-Pin Wiring (12 V OFF, USB Unplugged — Keep Stage 3 SSR Driver Wired!)

| Net Name | NUCLEO-F767ZI Header / Pin | MCU Pin | MAX31855 Breakout (`U2`) | Extra Component | Wire Color |
|---|---|---|---|---|---|
| `+3V3` | **`CN8` pin 7** (`+3.3 V`) | 3.3 V rail | **`VCC`** (Pin 1) | `C1 = 100 nF` to `GND`; `R3 = 10 kΩ` top | Red (3.3 V) |
| `GND` | **`CN8` pin 11** (`GND`) | GND | **`GND`** (Pin 2) | `C1` bottom | Black |
| `SPI1_SCK` | **`CN7` pin 10** (Arduino **`D13`**) | **`PA5`** (AF5) | **`SCK`** (Pin 3) | *(zero LED load — `LD1` is on `PB0`)* | Yellow |
| `SPI1_MISO` | **`CN7` pin 12** (Arduino **`D12`**) | **`PA6`** (AF5) | **`SO`** (Pin 5) | — | Green |
| `MAX_CS_N` | **`CN7` pin 16** (Arduino **`D10`**) | **`PD14`** (GPIO) | **`CS`** (Pin 4) | **`R3 = 10 kΩ`** pull-up to `CN8.7 (+3.3 V)` | Blue |
| `TC_POS` | — | — | **`T+`** (Pin 6) | `C2 = 10 nF` across `T+`/`T-` | Yellow (K-type Chromel `+`) |
| `TC_NEG` | — | — | **`T-`** (Pin 7) | `C2 = 10 nF` across `T+`/`T-` | Red (K-type Alumel `-`) |

*(Leave `CN7` pin 14 / `D11` / `PA7` unconnected — MAX31855 is read-only and leaving `PA7` free avoids Ethernet `JP6`.)*

### 2.2 Stage 4 Unpowered Checks FIRST (12 V OFF, USB Unplugged)
- **`N-U4` (CRITICAL):** DMM Ω between MAX31855 `VCC` ↔ `+5V` AND MAX31855 `VCC` ↔ `+12V` → **both MUST read open circuit (`> 100 kΩ`)**!
- **`N-U11`:** DMM Ω between `CN7.16 (D10 / PD14)` ↔ `CN8.7 (+3.3 V)` → **`10.0 kΩ ± 2%`** (`R3` pull-up).

### 2.3 Stage 4 Powered Check & Stage 4B Live Phase 2 Sensing (`B1–B6`)
1. Turn **12 V ON FIRST** (check `LD6` green PWR ON) → **THEN** plug USB `CN1`.
2. **`N-F6`:** Probe MAX31855 `VCC` = **`3.30 V ± 0.10 V`**, `CS` (`PD14`) ≈ **`3.3 V`**, IC stays **cool**.
3. Run `scripts/monitor.sh` and press **`B2` (RESET)** — complete `B1–B6` in [bench_bringup_workbook.md](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/safety/bench_bringup_workbook.md) & [bringup_sensing.md](file:///srv/ai/projects/embedded_core/reflow_oven/hardware/notes/bringup_sensing.md):
   - **`LD1` (green)** stays ON while running.
   - **`LD3` (red)** turns **OFF** when `state=VALID` and `faults=0x0000`, and snaps **ON** immediately when you disconnect a thermocouple lead (`B4`: `state=OPEN`, `faults=0x0002`/`0x0022`, `ssr=OFF`, `V(PF12)=0.0 V`)!
   - Reconnecting the thermocouple (`B5`) restores `state=VALID` while **`LD3` red stays ON** and `faults=` stays latched until reset/clear!
