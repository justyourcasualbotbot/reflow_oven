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

## How these land

- Selected parts + exact MPNs become rows in the generated BOM (`hardware/bom/`, P1.S1.T2) and get datasheets in `$WS_ROOT/ws-docs/` (`<part>_<document>.pdf`).
- The thermal cut-out is named in `hardware/safety/fail_safe_record.md` and proven in P1.S2.T2 (heat-gun trip test).
- The fuse rating is re-derived from the **actual** oven rating label during P1.S1.T2 — this doc's table is the method, not the final number.
