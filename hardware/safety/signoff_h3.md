# signoff_h3.md — H3 Mains Verification & Written Lead Sign-Off (`P1.S2.T2`)

**Status:** **PENDING LEAD EXECUTION & WRITTEN SIGN-OFF (unsigned sign-offs do not exist per `hardware_tech_spec.md` §5)** · **Task:** `P1.S2.T2` · **Authority:** `docs/hardware_tech_spec.md` §2, §3, §5, §6 · **Companion Docs:** `hardware/safety/hazard_analysis.md`, `hardware/safety/fail_safe_record.md`, `hardware/wiring/oven_wiring.md`

> **Hard Gate Rule (`hardware_tech_spec.md` §6):**
> Do **NOT** plug `J1` into 240 VAC mains until **Sections 1, 2, and 3** below are completely filled in with real measured values, every item passes, and Section 5 is signed and dated by the project lead. An agent never signs H3 records.

---

## 1. Prerequisite Gates & Oven Nameplate Record

| Prerequisite | Required State | Confirmed |
|---|---|---|
| `hardware/safety/hazard_analysis.md` §5 (Desk Review) | Signed & approved by lead | `[ ]` |
| `hardware/safety/verification_record_power.md` (`P1.S2.T1`) | Passed & signed by lead | `[ ]` |
| Oven nameplate wattage (read directly from appliance label) | `P_oven = ________ W` at `240 VAC` (`I_run = ________ A`) | `[ ]` |
| Installed `F1` ceramic slow-blow fuse rating + MPN | Rating: `T________ A / 250 VAC Ceramic` · MPN: `__________________` | `[ ]` |
| Installed `K1` thermal cut-out spec + MPN | Trip: `________ °C`, `______ A / 250 VAC`, `[ ] Manual-reset / [ ] One-shot` · MPN: `__________________` | `[ ]` |
| `F1` and `K1` datasheets saved in `$WS_ROOT/ws-docs/` | Verified present | `[ ]` |

---

## 2. Unpowered Mains-Side Verification (`J1` UNPLUGGED!)

| # | Check | Probe Points | Pass Criteria | Measured Value | Pass |
|---|---|---|---|---|---|
| H3-U1 | **PE bond to oven metal chassis** | `J1` Earth pin ↔ bare metal oven exterior (2+ spots) | **`< 0.1 Ω`** (subtract DMM lead resistance) | `________ Ω` | `[ ]` |
| H3-U2 | **PE bond to `PS1` FG & control enclosure** | `J1` Earth pin ↔ `PS1.3 (FG)` & any exposed metal | **`< 0.1 Ω`** | `________ Ω` | `[ ]` |
| H3-U3 | **Live-to-Neutral resistance (SSR OFF)** | `J1` Live pin ↔ `J1` Neutral pin | High / capacitive (`PS1` EMI cap + open SSR; NO dead short `< 100 Ω`) | `________ kΩ` | `[ ]` |
| H3-U4 | **Heater element cold resistance** | `J2.1` ↔ `J2.2` (expected `R ≈ 240² / P_oven`, e.g. `48 Ω` @ 1200 W) | Matches `240² / P_oven ± 15%` | `________ Ω` | `[ ]` |
| H3-U5 | **Primary-to-PE insulation** | `J1` Live ↔ PE, `J1` Neutral ↔ PE | `OL` / **`> 20 MΩ`** (DMM highest Ω range or insulation tester) | `L-PE=_____ / N-PE=_____` | `[ ]` |
| H3-U6 | **Primary-to-Secondary galvanic isolation** | `J1` Live/Neutral ↔ Secondary `GND`, `+12V`, `+5V`, `+3V3` | `OL` / **`> 20 MΩ`** (zero continuity across barrier!) | `________ MΩ` | `[ ]` |
| H3-U7 | **Fuse in Live path (not Neutral)** | `J1` Live pin ↔ `F1.1`, `F1.2` ↔ `U1.1` & `PS1.1` | `< 0.5 Ω` with fuse inserted; `OL` with fuse removed | `[ ] Verified` | `[ ]` |
| H3-U8 | **Physical creepage / clearance** | Visual & ruler check across H3 ↔ H1/H2 separation | **≥ 10 mm** everywhere (exceeds 6.4 mm AS/NZS 62368-1 reinforced) | `min = ____ mm` | `[ ]` |
| H3-U9 | **Mechanical strain relief & touch-safe covers** | Firm hand tug on `J1` cord; inspect `F1` IP2X cover, `PS1` cover, `U1` AC cover | Zero wire pull movement; zero exposed live metal | `[ ] Verified` | `[ ]` |
| H3-U10 | **High-temp wire & crimp-only chamber joints** | Visual inspection of `U1.2 → K1 → J2` path | Zero PVC wire and zero soldered joints inside oven cavity | `[ ] Verified` | `[ ]` |

---

## 3. Thermal Cut-Out (`K1`) Functional Proof (Heat-Gun Test)

*Procedure: `hardware/wiring/oven_wiring.md` §4 (oven unplugged; if one-shot fuse, record sacrificial lot-mate test).*

| Field | Measured Result | Pass |
|---|---|---|
| Room-temperature continuity (`K1.1` ↔ `K1.2`) | `________ Ω` (expected `< 0.5 Ω`) | `[ ]` |
| Observed trip temperature (heat gun + thermocouple/IR) | `________ °C` (expected `250–300 °C`) | `[ ]` |
| Resistance after trip (open state) | `________ MΩ` / `OL` | `[ ]` |
| Reset behavior verified (stays open until manual reset, or batch spare confirmed) | `[ ] Manual reset confirmed` / `[ ] One-shot batch spare confirmed` | `[ ]` |

---

## 4. Staged First Mains Connection (With Tool-Free Disconnect Within Arm's Reach!)

*Prerequisite: Sections 1–3 ALL PASS AND Section 5 signed below. Prefer RCD-protected outlet (and isolation transformer / series incandescent bulb if available in bench inventory).*

| # | Step | Expected Outcome | Observed Value | Pass |
|---|---|---|---|---|
| M1 | Confirm mains plug `J1` unobstructed within arm's reach, fire extinguisher / heat-safe surface ready, SSR pin LOW (`PF12` on NUCLEO-F767ZI, `PI2` on DISCO), **no debugger or OpenOCD session attached**, `target-drill` build NOT flashed | Workspace safe; `D1` & SSR LED OFF | `[ ] Confirmed` | `[ ]` |
| M2 | Plug in `J1` (controller idle — **heater commanded OFF**) | `PS1` green DC OK LED ON; `+12V = 12.0 ± 0.3 V`; `+5V = 5.03 ± 0.15 V`; controller board boots (`reflow_oven: hello world`); **oven elements remain completely COLD** (zero heat, `U1` green LED OFF) | `+12V=___ V, +5V=___ V, Heater=COLD` | `[ ]` |
| M3 | Dummy-load / brief pulse check (optional before full element run, or brief 5 s controlled SSR pulse) | Heater warms only while `D1` & `U1` LED are ON; immediately de-energizes when drive removed; no arcing, odor, or breaker/RCD trip | `[ ] Observed` | `[ ]` |
| M4 | Unplug `J1` immediately after check | All rails decay cleanly to 0 V; SSR OFF | `[ ] Confirmed` | `[ ]` |

---

## 5. Written H3 Pre-Energising Sign-Off (`hardware_tech_spec.md` §2 & §6)

I have personally inspected the assembled H3 mains wiring, verified every unpowered safety measurement in Sections 1–3 above, confirmed PE bonding, strain relief, fuse rating, isolation spacing, and thermal cut-out trip behavior, and approve staged first mains energising.

- **Signed (Project Lead):** `__________________________`
- **Date:** `____-__-__`
- **Decision:** `[ ] APPROVED FOR MAINS ENERGISING` / `[ ] REJECTED (SEE NOTES)`
- **Notes / As-Built Deviations:** `___________________________________________________________`
