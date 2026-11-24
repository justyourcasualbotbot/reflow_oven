# kicad_spike.md — KiCad Feasibility Spike (`P1.S1.T1`)

**Date:** 2026-11-24 · **Task:** `P1.S1.T1` · **Constraint:** Zero Python (`docs/project_understanding.md` §11) · **Spike workspace:** `tmp/kicad_spike/` (git-ignored)

---

## 1. Verdict

**GO — Native KiCad 8 S-expression authoring + headless `kicad-cli` in Docker (`kicad/kicad:8.0`, KiCad `8.0.9`).**

- **No Python anywhere:** schematics (`.kicad_sch`), project files (`.kicad_pro`), and symbol libraries (`.kicad_sym`, `sym-lib-table`) are plain-text S-expression files authored directly and diffed cleanly in git.
- **No C++ wrapper needed for Phase 1:** `kicad-cli 8.0.9` natively runs Electrical Rules Check (`erc`), BOM CSV export (`export bom`), netlist export (`export netlist`), and vector/PDF rendering (`export svg` / `export pdf`) headlessly with zero GUI and zero Python scripts. (Revisit only if Phase 9 PCB routing/placement ever benefits from a small C++ helper — if so, bind `cpp23_tech_spec.md` via delta confirmation.)
- **Environment containment:** `kicad/kicad:8.0` runs cleanly via Docker (`docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" -w /work kicad/kicad:8.0 kicad-cli ...`) with zero host-machine KiCad installation required. This aligns directly with the `ws-workspaces` org model (`ws-workspaces/kicad` can wrap this image when PCB work begins).

---

## 2. Spike Evidence (`tmp/kicad_spike/`)

Built a minimal 3.3 V resistor schematic (`spike.kicad_pro`, `spike.kicad_sch`, `spike.kicad_sym`, `sym-lib-table`) by direct S-expression authoring and ran `kicad-cli 8.0.9`:

| Command | Exit | Output / Result |
|---|---|---|
| `kicad-cli sch erc --severity-all --exit-code-violations --format json -o tmp/kicad_spike/erc.json tmp/kicad_spike/spike.kicad_sch` | `0` | **`Found 0 violations`** (`"violations": []`) |
| `kicad-cli sch export bom -o tmp/kicad_spike/bom.csv tmp/kicad_spike/spike.kicad_sch` | `0` | Generated CSV BOM (`Refs,Value,Footprint,Qty,DNP`) with `R1, 10k` |
| `kicad-cli sch export netlist -o tmp/kicad_spike/netlist.net tmp/kicad_spike/spike.kicad_sch` | `0` | Generated 2.1 KB KiCad S-expression netlist |
| `kicad-cli sch export svg -o tmp/kicad_spike/svg tmp/kicad_spike/spike.kicad_sch` | `0` | Rendered `tmp/kicad_spike/svg/spike.svg` (93 KB) |
| `kicad-cli sch export pdf -o tmp/kicad_spike/spike.pdf tmp/kicad_spike/spike.kicad_sch` | `0` | Rendered `tmp/kicad_spike/spike.pdf` (20 KB) |

---

## 3. Discovered Rules & Gotchas (Applied in `P1.S1.T2` & `P1.S1.T3`)

1. **Project-local symbol library is mandatory for zero-warning ERC:** Running `kicad-cli` in an ephemeral container with `-e HOME=/tmp` lacks host `sym-lib-table` entries, triggering `lib_symbol_issues` warnings against stock `Device:`/`power:` libs even when symbols are cached in `lib_symbols`. Shipping a project-local `hardware/schematics/sym-lib-table` pointing to `${KIPRJMOD}/reflow_oven.kicad_sym` resolves every symbol cleanly (`Found 0 violations`) across every host and CI runner.
2. **Power nets require `PWR_FLAG`:** Passive-fed or connector-fed power nets (`L`, `N`, `PE`, `+12V`, `+5V`, `+3V3`, `GND`) need a `PWR_FLAG` (or `power_out` pin) to satisfy ERC's `power_pin_not_driven` rule.
3. **Exact grid alignment (1.27 mm / 2.54 mm):** Every wire endpoint and symbol pin coordinate must land on a 1.27 mm grid to avoid `pin_not_connected` / `off_grid` ERC findings; every element and pin needs a unique UUID.
4. **BOM generation (`hardware_tech_spec.md` §5):** `kicad-cli sch export bom --fields ...` reads custom symbol properties (`MPN`, `Hazard_Class`, `Description`, `Footprint`) directly from `.kicad_sch` — ensuring the CSVs in `hardware/bom/` are strictly machine-generated and never hand-maintained.
5. **Limits:** Headless `kicad-cli` does not perform automatic schematic symbol placement or PCB autorouting. For Phase 1 breadboard schematics, deterministic coordinate authoring + `kicad-cli` ERC + visual SVG/PDF inspection by the lead is fast and reviewable; for Phase 9 PCB layout, the lead can open the exact same `.kicad_pro`/`.kicad_sch` files directly in KiCad 8 GUI.
