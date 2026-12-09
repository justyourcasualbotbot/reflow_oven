# procurement.md — To-Procure Parts (`reflow_oven`)

**Status:** awaiting lead selection · **Date:** 2026-11-07 · **Why:** the three parts the hazard model requires and the design assumes (`project_understanding.md` §5 "TO PROCURE" rows; `hardware_tech_spec.md` §3 fail-safe rules). Live portal search was not possible from the agent's environment (DigiKey/Mouser bot walls), so this brief gives **requirements + candidate families + search links** that open live results/prices in your browser. Selected parts become BOM rows in P1.S1.T2 and get datasheets in `$WS_ROOT/ws-docs/`.

All links are live searches — **DigiKey** and **Mouser** both ship to NZ (watch GST/duties at checkout). Local alternatives: element14 (Farnell) NZ, RS Components NZ, Jaycar (fuse holders, cards), appliance-spares shops (microwave thermal fuses).

---

## 1. Thermal cut-out — the runaway backstop (H3, fail-safe rule 6)

**Role:** physical last-stop disconnect if the heater is stuck ON (SSR shorted fault, F3/F4 software failures). Mounts on the heater block / oven chassis, wired **in series with the heater** so it opens the mains independent of all firmware.

**Requirements:**

| Spec | Target | Why |
|---|---|---|
| Trip temperature | **250–300 °C** (setpoint 10–30 °C above your max profile peak of ~250 °C, on the hottest measured point) | must never trip during normal reflow, must trip before materials/fire risk |
| Contact rating | **≥ 10 A, 250 VAC** | matches the D2410PG SSR and full heater current |
| Type | **manual reset** (preferred — reusable lab device) or **one-shot thermal fuse** (cheapest; replace after trip) | the hazard analysis names one physical backstop minimum |
| Mounting | axial/radial leads or flange, rated for the mounting surface temp | thermal contact to the heater block matters as much as the part |

**Candidates (pick one of each if you want belt-and-braces: fuse as final stop + manual reset as everyday stop):**

| Option | What to search | Trade-off |
|---|---|---|
| **A. Manual-reset bimetal cut-out** (Klixon 67T-class thermodisc / high-temp KSD-class manual-reset protectors) | [DigiKey](https://www.digikey.com/en/products?keywords=thermal+protector+manual+reset+250) · [Mouser](https://www.mouser.com/c/?q=thermal%20protector%20manual%20reset) | reusable, testable by hand (reset button) — recommended |
| **B. One-shot thermal fuse** (Microtemp/Cantherm-class, Uchihashi UFF-class, 250–300 °C, 10 A) | [DigiKey](https://www.digikey.com/en/products?keywords=thermal+fuse+250) · [Mouser](https://www.mouser.com/c/?q=thermal%20fuse%20250) | cheap, definitive — but a trip means disassembly + replacement |
| **C. Appliance spare** (microwave thermal fuse, typically 250 °C / 10 A / 250 VAC axial) | appliance spares / [Mouser](https://www.mouser.com/c/?q=thermal%20cutoff) | instantly available locally; usually one-shot |

**Recommended:** **A** (manual reset, ≥250 °C, 10 A) as the named backstop, optionally with **B** behind it. **Verify before ordering:** trip temp vs your measured hottest point, 250 VAC/10 A contact rating, reset type, lead/flange style for the mounting spot.

## 2. Mains fuse + holder — H3 single-fault rule

**Role:** overcurrent/short protection for the mains feed (oven + controller), first element of the single-fault story.

**Sizing math:** `I_heater = P_heater / 240 V`, then pick the next standard **slow-blow ("T")** rating above it (slow-blow survives heater inrush):

| Oven heater power | Running current | Fuse rating (T, 250 V) |
|---|---|---|
| 1000 W | 4.2 A | **T5 A** (or T6.3 A) |
| 1200 W | 5.0 A | **T6.3 A** |
| 1500 W | 6.3 A | **T8 A** |

*Check your oven's rating label for the real wattage before ordering.*

**Requirements:** 5 × 20 mm cartridge, **ceramic body** (breaking capacity for mains faults), slow-blow characteristic, 250 VAC, rated ≥ calculated current. Holder: 5 × 20 mm panel/chassis mount, **finger-safe (IP2X) with cover**, ≥ 250 V / 10 A, adequate creepage for 240 V.

**Candidates:**

| Part | Search | Notes |
|---|---|---|
| 5×20 ceramic slow-blow fuse (Littelfuse TE5-class, Schurter, Wickmann/Bel, Eaton/Bussmann) | [DigiKey](https://www.digikey.com/en/products?keywords=5x20+ceramic+slow+blow+6.3A+250V) · [Mouser](https://www.mouser.com/c/?q=5x20%20ceramic%20slow%20blow%20250v) | filter: T-rating per table, 250 V, ceramic |
| 5×20 panel-mount fuse holder with finger-safe cover (Schurter, Littelfuse, Keystone, Eaton) | [DigiKey](https://www.digikey.com/en/products?keywords=5x20+panel+mount+fuse+holder) · [Mouser](https://www.mouser.com/c/?q=5x20%20fuse%20holder%20panel%20mount) | check 250 V/10 A rating + IP2X cover |

**Recommended:** T6.3 A 250 V ceramic + finger-safe panel holder (adjust the T-rating to your oven's wattage). **Verify:** voltage/current/T-rating on the fuse, holder rating, cover included, panel cut-out size fits the enclosure.

## 3. microSD card — profiles + run logs

**Requirements:** FAT32 (FatFS), **8–32 GB** (1 Hz run logs are tiny — even 8 GB is years of runs), **high-endurance / industrial** preferred (continuous 1 Hz logging writes), standard 3.3 V microSD, lives outside the oven (normal temp range fine).

**Candidates:**

| Card | Search | Notes |
|---|---|---|
| **SanDisk High Endurance 32 GB** (recommended) | [DigiKey](https://www.digikey.com/en/products?keywords=microSD+high+endurance) · [Mouser](https://www.mouser.com/c/?q=microsd%20high%20endurance) | dashcam-class endurance — exactly the logging profile |
| **Samsung PRO Endurance 32 GB** | same searches | equivalent pick |
| **SanDisk Industrial / ATP / Swissbit industrial microSD** | [DigiKey](https://www.digikey.com/en/products?keywords=microSD+industrial) · [Mouser](https://www.mouser.com/c/?q=microsd%20industrial) | wider temp range; bundle it if ordering other DigiKey parts |

**Recommended:** SanDisk High Endurance 32 GB (two-pack is usually cheaper — a spare card is good bench hygiene). Format **FAT32** before first use.

---

## 4. 2026-12-09 Pivot Additions — ESP32 Wireless Bridge, Replacement DISCO & Protection Spares

Added following the 2026-12-09 strategic pivot (`NUCLEO-F767ZI` active dev board → Web UI + C++23 server → ESP32 wireless bridge → Phase 6 dedicated screen on replacement `STM32F746G-DISCO`) and `HZ-06` / bench learnings. See also unified BOM [`hardware/bom/project_master_bom.csv`](../hardware/bom/project_master_bom.csv).

| Part | Phase | Target Spec | Notes / Search |
|---|---|---|---|
| **ESP32 Wi-Fi Dev Board** | **Phase 5** | Official Espressif **`ESP32-S3-DevKitC-1`** or **`ESP32-DevKitC-32E`** (`ESP32-WROOM-32E`) with **built-in 5 V → 3.3 V LDO (≥ 500–800 mA)** | First-class **ESP-IDF** (C/C++) support. Power its `5V` pin directly from the LM2596 5 V buck rail so 350–500 mA Wi-Fi TX bursts never load the STM32's 3.3 V LDO. [DigiKey](https://www.digikey.com/en/products?keywords=ESP32-DevKitC) · [Mouser](https://www.mouser.com/c/?q=ESP32-DevKitC) |
| **Replacement `STM32F746G-DISCO`** | **Phase 6** | STMicroelectronics **`32F746GDISCOVERY`** (`MB1191`) | Replaces unit #1 (which shorted on `3.3 V` at `U9` during `P1.S2.T1` Stage 3); reuses preserved `boards/stm32f746g_disco/`. [DigiKey](https://www.digikey.com/en/products?keywords=32F746GDISCOVERY) · [Mouser](https://www.mouser.com/c/?q=32F746GDISCOVERY) |
| **Standalone 3.3 V LDO *(optional / P8)*** | **P5 / P8** | **`LD1117V33`** or **`LM1117T-3.3`** (`800 mA`, TO-220) + `10 µF` caps | Only needed if using a bare ESP32 module (or on Phase 8 custom PCB). |
| **5 V Rail Protection (`HZ-06`)** | **P1 / P8** | **`P6KE6.8A`** (THT TVS) + **`1.1 A` PTC polyfuse** (`MF-R110` / `RXEF110`) | Clamps buck overvoltage and limits accidental short current on the 5 V MCU/ESP32 bus. |
| **Passives / Upgrade Spares** | **P1–P5** | **`470 µF / 35 V` low-ESR** (`C1` upgrade for ESP32+LCD load), **`10 nF / 50 V`** ceramic (`C2` MAX31855 RF filter), `10 kΩ` / `2.2 kΩ` / `100 nF` spares | Stage 2 Alt Option C (`100 µF / 35 V`, `STM 1N5822`, `1.5k / 1.8k+1.8k+1.0k`) already passed at `5.10 V`; upgrading `C1` to `470 µF / 35 V` low-ESR gives full ripple headroom once ESP32 + LCD run. |

---

## How these land

- Selected parts + exact MPNs become rows in the generated BOM (`hardware/bom/`, P1.S1.T2) and get datasheets in `$WS_ROOT/ws-docs/` (`<part>_<document>.pdf`).
- The thermal cut-out is named in `hardware/safety/fail_safe_record.md` and proven in P1.S2.T2 (heat-gun trip test).
- The fuse rating is re-derived from the **actual** oven rating label during P1.S1.T2 — this doc's table is the method, not the final number.
