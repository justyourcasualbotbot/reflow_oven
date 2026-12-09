/**
 * @file board_pins.h
 * @brief NUCLEO-F767ZI (MB1137) hardware pin and peripheral mapping.
 *
 * Single source of truth mirroring hardware/wiring/pin_map_nucleo_f767zi.md
 * (UM1974 Rev 11, DS11532, RM0410 Rev 5). Included ONLY by targets with PRIVATE
 * HAL access (`ws_board`, `reflow_drivers`, and host HAL tests/sim) — never by
 * reflow_core or reflow_app.
 */
#ifndef WS_BOARD_PINS_H
#define WS_BOARD_PINS_H

#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/uart.h>

#define WS_BOARD_NAME "NUCLEO-F767ZI"

/* Clock source: UM1974 §7.8.1 ST-Link 8 MHz MCO on PH0/OSC_IN (SB112/SB149 ON). */
#define WS_BOARD_HSE_HZ (8000000u)
#define WS_BOARD_HSE_BYPASS (true)

/* ST-Link VCP console: USART3 PD8 (TX) / PD9 (RX), AF7 (APB1 = 54 MHz, SB5/SB6 ON). */
#define WS_BOARD_CONSOLE_UART WS_UART_3
#define WS_BOARD_CONSOLE_RCC_PERIPH WS_RCC_PERIPH_USART3
#define WS_BOARD_CONSOLE_TX_PORT WS_GPIO_PORT_D
#define WS_BOARD_CONSOLE_TX_PIN (8u)
#define WS_BOARD_CONSOLE_RX_PORT WS_GPIO_PORT_D
#define WS_BOARD_CONSOLE_RX_PIN (9u)
#define WS_BOARD_CONSOLE_AF (7u)
#define WS_BOARD_CONSOLE_UART_NAME "USART3"
#define WS_BOARD_CONSOLE_TX_NAME "PD8"
#define WS_BOARD_CONSOLE_RX_NAME "PD9"

/* SSR drive: PF12 (CN7.20 / Arduino D8, Hi-Z at reset) -> R1 2.2k -> BC547B -> D2410PG SSR. */
#define WS_BOARD_SSR_PORT WS_GPIO_PORT_F
#define WS_BOARD_SSR_PIN (12u)
#define WS_BOARD_SSR_NAME "PF12"

/* MAX31855 K-type thermocouple (3.3 V ONLY): SPI1 (APB2 = 108 MHz / 32 = 3.375 MHz).
 * PA5 (CN7.10 / D13, TTa 3.3 V only, zero LED load with default SB119 OFF / SB120 ON),
 * PA6 (CN7.12 / D12), PD14 CS (CN7.16 / D10 + external 10k pull-up R3).
 * MOSI (PA7 / D11) is intentionally left unused (read-only chip; avoids JP6 RMII_DV). */
#define WS_BOARD_MAX31855_SPI WS_SPI_1
#define WS_BOARD_MAX31855_SCK_PORT WS_GPIO_PORT_A
#define WS_BOARD_MAX31855_SCK_PIN (5u)
#define WS_BOARD_MAX31855_MISO_PORT WS_GPIO_PORT_A
#define WS_BOARD_MAX31855_MISO_PIN (6u)
#define WS_BOARD_MAX31855_MOSI_PORT WS_GPIO_PORT_A
#define WS_BOARD_MAX31855_MOSI_PIN (7u)
#define WS_BOARD_MAX31855_SPI_AF (5u)
#define WS_BOARD_MAX31855_CS_PORT WS_GPIO_PORT_D
#define WS_BOARD_MAX31855_CS_PIN (14u)
#define WS_BOARD_MAX31855_SPI_NAME "SPI1"
#define WS_BOARD_MAX31855_CS_NAME "PD14"

/* Physical abort button B1 (blue): PC13, active HIGH with pull-down (UM1974 §7.6, MB1137). */
#define WS_BOARD_ABORT_PORT WS_GPIO_PORT_C
#define WS_BOARD_ABORT_PIN (13u)
#define WS_BOARD_ABORT_ACTIVE_HIGH (true)

/* On-board user LEDs (active HIGH, UM1974 §7.5 & Table 12): LD1=PB0, LD2=PB7, LD3=PB14. */
#define WS_BOARD_HAS_LED1 (1)
#define WS_BOARD_LED1_PORT WS_GPIO_PORT_B
#define WS_BOARD_LED1_PIN (0u)
#define WS_BOARD_HAS_LED2 (1)
#define WS_BOARD_LED2_PORT WS_GPIO_PORT_B
#define WS_BOARD_LED2_PIN (7u)
#define WS_BOARD_HAS_LED3 (1)
#define WS_BOARD_LED3_PORT WS_GPIO_PORT_B
#define WS_BOARD_LED3_PIN (14u)

/* Reserved Phase 5 ESP32 bridge UART: USART6 PG14 (TX) / PG9 (RX), AF8 (CN10.14/16, D1/D0). */
#define WS_BOARD_ESP32_UART WS_UART_6
#define WS_BOARD_ESP32_TX_PORT WS_GPIO_PORT_G
#define WS_BOARD_ESP32_TX_PIN (14u)
#define WS_BOARD_ESP32_RX_PORT WS_GPIO_PORT_G
#define WS_BOARD_ESP32_RX_PIN (9u)
#define WS_BOARD_ESP32_AF (8u)

#endif /* WS_BOARD_PINS_H */
