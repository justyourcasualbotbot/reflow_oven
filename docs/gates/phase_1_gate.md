# Phase 1 Gate Guide — Hardware (Breadboard First)

**Phase:** 1 — Hardware · **Status:** **Stage S1.1 (Design) COMPLETE** · **Stage S1.2 (Build & Verify) READY FOR LEAD BENCH EXECUTION**

---

## What Stage S1.1 Built & Verified (Committed on `main`)

| Task | Deliverables | Automated Verification |
|---|---|---|
| **`P1.S1.T1` — KiCad feasibility spike** | `hardware/notes/kicad_spike.md` (`tmp/kicad_spike/` git-ignored) | `kicad/kicad:8.0` (`kicad-cli 8.0.9`) ERC 0 violations, BOM CSV, netlist, SVG, PDF — zero Python |
| **`P1.S1.T2` — Power chain design** | `hardware/schematics/power_chain.kicad_{pro,sch}`, `reflow_oven.kicad_sym`, `sym-lib-table`, `hardware/bom/power_chain_bom.csv`, `hardware/safety/hazard_analysis.md`, `hardware/safety/fail_safe_record.md` | `kicad-cli 8.0.9` ERC: **0 violations**; 13/13 nets verified; 19-row generated BOM |
| **`P1.S1.T3` — Control-side design** | `hardware/schematics/control_side.kicad_{pro,sch}`, `hardware/bom/control_side_bom.csv`, `hardware/wiring/pin_map.md` (**VERIFIED**), `hardware/wiring/breadboard_wiring.md` | `kicad-cli 8.0.9` ERC: **0 violations**; 13/13 nets verified; 14-row generated BOM; `PB4` (`NJTRST` reset pull-up) replaced with fail-safe `PI2` (`D8`) |

## What Stage S1.2 Prepared for Your Bench Execution

Physical breadboard assembly, multimeter readings, staged power-on, oven mains wiring, heat-gun cut-out testing, and H3 written sign-off cannot be performed or signed by an agent (`hardware_tech_spec.md` §5–§6). All bench procedures and verification forms are ready:

| Task | Bench Guide & Verification Record | What You Do at the Bench |
|---|---|---|
| **Desk Review (before S1.2)** | `hardware/safety/hazard_analysis.md` §5 (`tmp/schematics_check/*.pdf` for visual review) | Inspect both schematics, verify oven nameplate wattage, order/confirm `F1`, `K1`, and microSD card (`docs/procurement.md`), and sign §5. |
| **`P1.S2.T1` — Breadboard assembly + staged energising** | `hardware/wiring/breadboard_wiring.md` + `hardware/safety/verification_record_power.md` | Assemble LM2596 5 V buck + control side (MAX31855 on **3.3 V ONLY** + BC547B on **`PI2` / D8**); run unpowered checks (`U1`–`U12`); power 12 V → verify **`5.03 V ± 0.15 V` unloaded** before wiring `J4` to `JP2` (`JP1 = 5V ext`); verify SSR stays OFF during MCU RESET; record all numbers and sign. |
| **`P1.S2.T2` — Oven modification + H3 sign-off** | `hardware/wiring/oven_wiring.md` + `hardware/safety/signoff_h3.md` | Wire H3 mains (`J1` → `F1` → `U1` → `K1` → `J2`, PE bond `J3` `< 0.1 Ω`); run heat-gun trip test on `K1`; complete all unpowered H3 checks (`H3-U1`–`H3-U10`); sign `signoff_h3.md` §5; perform staged first mains connection with wall plug within reach. |

---

## Closing Phase 1 (`phase-1` Tag)

Once you have:
1. Filled in and signed `hardware/safety/hazard_analysis.md` §5, `hardware/safety/verification_record_power.md`, and `hardware/safety/signoff_h3.md` (and updated `hardware/bom/` if final selected MPNs for `F1`/`K1` land in `power_chain.kicad_sch`),
2. Recorded any breadboard/wiring deviations in `hardware/notes/` (and synced them back into the schematics),

tell the agent — it will update any schematic MPN properties, regenerate BOMs, run `kicad-cli` ERC, update `docs/worklog.md`, commit, and cut the annotated **`phase-1`** tag (unlocking **Phase 2 — Sensing & Safety**).

*(Note: you can also start **Phase 2 host-side software work** — `ws-hal-stm32f7` `spi.h`, `max31855` driver, `temp_sampling`, and `safety_monitor` against host fakes — in parallel while waiting on `F1`/`K1` delivery; only `P2.S2.T3` on-target sensor bring-up waits for `P1.S2.T1`!)*
