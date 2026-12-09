/**
 * @file board_pins.h
 * @brief STM32F746G-DISCO hardware pin and peripheral mapping.
 *
 * Single source of truth mirroring hardware/wiring/pin_map.md (UM1907 Rev 8,
 * DS10916 Rev 5, RM0385). Included ONLY by targets with PRIVATE HAL access
 * (`ws_board`, `reflow_drivers`, and host HAL tests/sim) — never by reflow_core
 * or reflow_app.
 */
#ifndef WS_BOARD_PINS_H
#define WS_BOARD_PINS_H

#include <ws/hal/stm32f7/rcc.h>
#include <ws/hal/stm32f7/spi.h>
#include <ws/hal/stm32f7/uart.h>

#define WS_BOARD_NAME "STM32F746G-DISCO"

/* Clock source: UM1907 §6.6 X2 active 25 MHz oscillator on PH0/OSC_IN. */
#define WS_BOARD_HSE_HZ (25000000u)
#define WS_BOARD_HSE_BYPASS (true)

/* ST-Link VCP console: USART1 PA9 (TX) / PB7 (RX), AF7 (APB2 = 108 MHz). */
#define WS_BOARD_CONSOLE_UART WS_UART_1
#define WS_BOARD_CONSOLE_RCC_PERIPH WS_RCC_PERIPH_USART1
#define WS_BOARD_CONSOLE_TX_PORT WS_GPIO_PORT_A
#define WS_BOARD_CONSOLE_TX_PIN (9u)
#define WS_BOARD_CONSOLE_RX_PORT WS_GPIO_PORT_B
#define WS_BOARD_CONSOLE_RX_PIN (7u)
#define WS_BOARD_CONSOLE_AF (7u)
#define WS_BOARD_CONSOLE_UART_NAME "USART1"
#define WS_BOARD_CONSOLE_TX_NAME "PA9"
#define WS_BOARD_CONSOLE_RX_NAME "PB7"

/* SSR drive: PI2 (CN7.1 / Arduino D8) -> R1 2.2k -> BC547B -> D2410PG SSR. */
#define WS_BOARD_SSR_PORT WS_GPIO_PORT_I
#define WS_BOARD_SSR_PIN (2u)
#define WS_BOARD_SSR_NAME "PI2"

/* MAX31855 K-type thermocouple (3.3 V ONLY): SPI2 (APB1 = 54 MHz / 16 = 3.375 MHz). */
#define WS_BOARD_MAX31855_SPI WS_SPI_2
#define WS_BOARD_MAX31855_SCK_PORT WS_GPIO_PORT_I
#define WS_BOARD_MAX31855_SCK_PIN (1u)
#define WS_BOARD_MAX31855_MISO_PORT WS_GPIO_PORT_B
#define WS_BOARD_MAX31855_MISO_PIN (14u)
#define WS_BOARD_MAX31855_MOSI_PORT WS_GPIO_PORT_B
#define WS_BOARD_MAX31855_MOSI_PIN (15u)
#define WS_BOARD_MAX31855_SPI_AF (5u)
#define WS_BOARD_MAX31855_CS_PORT WS_GPIO_PORT_A
#define WS_BOARD_MAX31855_CS_PIN (8u)
#define WS_BOARD_MAX31855_SPI_NAME "SPI2"
#define WS_BOARD_MAX31855_CS_NAME "PA8"

/* On-board user button B1 (B_USER): PI11, active HIGH (UM1907 Table 11). */
#define WS_BOARD_ABORT_PORT WS_GPIO_PORT_I
#define WS_BOARD_ABORT_PIN (11u)
#define WS_BOARD_ABORT_ACTIVE_HIGH (true)

/* On-board LEDs: LD1 (PI1) is shared with SPI2_SCK, so do not claim as standalone LED. */
#define WS_BOARD_HAS_LED1 (0)
#define WS_BOARD_HAS_LED2 (0)
#define WS_BOARD_HAS_LED3 (0)

/* Spare / Phase 5 secondary UART: USART6 PC6 (TX) / PC7 (RX), AF8 (Arduino D1/D0). */
#define WS_BOARD_ESP32_UART WS_UART_6
#define WS_BOARD_ESP32_TX_PORT WS_GPIO_PORT_C
#define WS_BOARD_ESP32_TX_PIN (6u)
#define WS_BOARD_ESP32_RX_PORT WS_GPIO_PORT_C
#define WS_BOARD_ESP32_RX_PIN (7u)
#define WS_BOARD_ESP32_AF (8u)

#endif /* WS_BOARD_PINS_H */
