# hardware/bom — Generated Bills of Materials

**Rule (`hardware_tech_spec.md` §5):** Every CSV in this directory is **generated directly from `hardware/schematics/*.kicad_sch`** via `kicad-cli 8.0.9`. **Never edit these CSV files by hand** — edit the schematic properties and regenerate.

## Generated Files

- `power_chain_bom.csv` — generated from `hardware/schematics/power_chain.kicad_sch` (H3 mains/SSR/cut-out/PMT + H2 LM2596 buck)
- `control_side_bom.csv` — generated from `hardware/schematics/control_side.kicad_sch` (H1 STM32F746G-DISCO interface, MAX31855K eval, BC547B low-side SSR driver)

*(Note: the microSD card for Phase 4 plugs directly into the STM32F746G-DISCO's on-board `CN3` slot and is tracked in `docs/procurement.md` §3.)*

## Regeneration Command (Zero Python — Containerized `kicad/kicad:8.0`)

```sh
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" -w /work kicad/kicad:8.0 bash -c '
set -e
for sch in power_chain control_side; do
  kicad-cli sch erc --severity-all --exit-code-violations --format json \
    -o "tmp/schematics_check/${sch}_erc.json" \
    "hardware/schematics/${sch}.kicad_sch"
  kicad-cli sch export bom \
    --fields "Reference,Value,MPN,Hazard_Class,Description,Footprint,\${QUANTITY}" \
    --labels "Refs,Value,MPN,Hazard_Class,Description,Footprint,Qty" \
    -o "hardware/bom/${sch}_bom.csv" \
    "hardware/schematics/${sch}.kicad_sch"
done
'
```
