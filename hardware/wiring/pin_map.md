# pin_map.md — Reflow Oven Controller (`reflow_oven`) · STM32F746G-DISCO

**Status:** DRAFT — every row's Verify must be cleared against **UM1907 (board user manual)** + **STM32F746NG datasheet** before the schematic is frozen (`embedded_system_spec.md` §4). On-board facts below are grounded in the Zephyr board devicetree and cross-check against UM1907 during P1.S1.T3. **A pin not on this map is not allocated; an unverified pin is not routed.**

## A. On-board fixed connections (not allocatable)

| Function | MCU pins | Peripheral | Notes |
|---|---|---|---|
| ST-Link VCP console | PA9 (TX), PB7 (RX) | USART1, 115200 | console/monitor — `scripts/monitor.sh` |
| User LED LD1 (green) | PI1 | GPIO | ⚠ **shared with Arduino D13 / SPI2_SCK** |
| User button | PI11 | GPIO in | candidate fault-ack / abort input |
| Touch panel (FT5336 @0x38) | PH7 (SCL), PH8 (SDA), PI13 (INT) | I2C3 | GUI/touch |
| Display 480×272 RGB888 | PI9/PI10/PI14/PI15, PJ0–PJ15, PK0–PK7 (full list UM1907) | LTDC + DMA2D | DISP_ON PI12, backlight PK3; framebuffers in SDRAM |
| SDRAM (8 MB usable) | 32 FMC pins (UM1907) | FMC | LVGL framebuffers |
| microSD slot | PC8–PC12 (D0–D3, CK), PD2 (CMD), PC13 (CD, active low) | SDMMC1 | profiles + run logs |
| QSPI NOR (N25Q128A1, 16 MB) | PB2, PB6, PD11–PD13, PE2 | QUADSPI | **reserve** — unused in v1 |
| Ethernet RMII + RJ45 | PA1, PA2, PA7, PC1, PC4, PC5, PG11, PG13, PG14 | ETH MAC+PHY | **reserve for Phase 8 remote access** |
| USB OTG FS | PA11, PA12 | USB | reserve |
| Arduino D0/D1 | PC7, PC6 | USART6 | spare serial |

## B. Project allocations (draft)

| Component signal | Header | MCU pin | Peripheral / AF | Level | Dir | Owning system | Feeds config | Verify |
|---|---|---|---|---|---|---|---|---|
| MAX31855 SCK | D13 | **PI1** | SPI2_SCK (AF5) | 3.3 V | out | `temp_sampling` | `k_spi2_cfg` | ⚠ shared with LED1 — verify in UM1907; fallback: bit-banged SPI on free GPIOs |
| MAX31855 SO (data out) | D12 | **PB14** | SPI2_MISO (AF5) | 3.3 V | in | `temp_sampling` | `k_spi2_cfg` | verify |
| MAX31855 SI (unused by chip) | D11 | PB15 | SPI2_MOSI (AF5) | 3.3 V | out | `temp_sampling` | `k_spi2_cfg` | may stay unconnected |
| MAX31855 CS | D10 | **PA8** | GPIO out | 3.3 V | out | `temp_sampling` | `k_gpio_cfg` | verify |
| MAX31855 VCC / GND | power header | 3V3 / GND | — | 3.3 V | power | — | — | MAX31855 is 3.3 V logic ✓ |
| SSR drive (BC547B base via R) | D3 | **PB4** | GPIO out (TIM3_CH1/AF2 spare — hardware-PWM escape hatch) | 3.3 V | out | `oven_control` | `k_gpio_cfg` (+`k_tim3_cfg` if PWM ever needed) | verify — PB4 = NJTRST; free under SWD-only debug |
| SSR drive fallback | D8 | PI2 | GPIO out | 3.3 V | out | `oven_control` | `k_gpio_cfg` | use if PB4 conflicts |
| Thermocouple | screw terminals → MAX31855 | — | — | mV | in | — | — | no MCU pins |
| Abort/ack input (optional) | user button | PI11 | GPIO in | 3.3 V | in | `safety_monitor` | `k_gpio_cfg` | shared with user button — decide in P1 |

## C. Allocation rules (embedded_system_spec §4)

- This map feeds the HAL config tables (`k_<periph>_cfg`) directly — the same rows, no re-derivation.
- Header column targets the **Arduino Uno R3 header** (breadboard stage); the P9 PCB frees the design from header pin choices.
- The Verify column is cleared by P1.S1.T3 (control-side design). Schematic freeze requires all rows verified.
- Power chain (PMT → LM2596 → 5 V) carries no signal pins; its design lives in `hardware/schematics/power_chain.*`.
