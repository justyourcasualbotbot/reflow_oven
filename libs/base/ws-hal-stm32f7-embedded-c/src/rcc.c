/**
 * @file rcc.c
 * @brief ws-hal-stm32f7 RCC — TARGET implementation over CMSIS registers.
 *
 * REGISTER ACCESS LIVES ONLY HERE (and in gpio.c). This file includes the
 * CMSIS device header and reaches RCC registers directly; no other file in
 * the library (or in any consuming project) may do so.
 *
 * Clock derivation (documented assumptions — see README "Quirks"):
 *   - HCLK = SYSCLK (AHB prescaler /1).
 *   - APB1/APB2 prescalers in {1,2,4,8,16}; each requested frequency must be
 *     an exact quotient of sysclk_hz by one of them.
 *   - Frequency limits (provisional): sysclk <= 216 MHz, apb1 <= 54 MHz,
 *     apb2 <= 108 MHz.
 *
 * @note VERIFY: the register/clock values are written against STM32F746 CMSIS
 *       headers; the memory map and clock-tree specifics get checked against
 *       the datasheet (in the shared docs store) during the pin-map
 *       verification task.
 */

#if !defined(STM32F746xx)
#error "ws-hal-stm32f7 target build requires the device macro STM32F746xx"
#endif

#include "stm32f746xx.h"

#include <stddef.h>

#include <ws/hal/stm32f7/rcc.h>

/* Provisional frequency limits — VERIFY against DS10912/RM0385. */
#define WS_RCC_SYSCLK_MAX_HZ (216000000UL)
#define WS_RCC_APB1_MAX_HZ   (54000000UL)
#define WS_RCC_APB2_MAX_HZ   (108000000UL)

/* Legal APB prescaler dividers (PPREx encoding: 1,2,4,8,16). */
static const uint32_t k_apb_divs[] = { 1u, 2u, 4u, 8u, 16u };

/* RCC_CFGR PPREx encodings matching k_apb_divs order. */
static const uint32_t k_apb1_cfgr[] = {
    RCC_CFGR_PPRE1_DIV1, RCC_CFGR_PPRE1_DIV2, RCC_CFGR_PPRE1_DIV4,
    RCC_CFGR_PPRE1_DIV8, RCC_CFGR_PPRE1_DIV16,
};
static const uint32_t k_apb2_cfgr[] = {
    RCC_CFGR_PPRE2_DIV1, RCC_CFGR_PPRE2_DIV2, RCC_CFGR_PPRE2_DIV4,
    RCC_CFGR_PPRE2_DIV8, RCC_CFGR_PPRE2_DIV16,
};

/**
 * Derive one APB divider: exact quotient of @p sysclk_hz by @p apb_hz using a
 * legal prescaler. Returns 0 when underivable. Mirrored in fake/rcc_fake.c.
 */
static uint32_t derive_apb_prescaler(uint32_t sysclk_hz, uint32_t apb_hz)
{
    if (apb_hz == 0u || apb_hz > sysclk_hz) {
        return 0u;
    }
    for (uint32_t i = 0u; i < (sizeof(k_apb_divs) / sizeof(k_apb_divs[0])); ++i) {
        if ((apb_hz * k_apb_divs[i]) == sysclk_hz) {
            return k_apb_divs[i];
        }
    }
    return 0u;
}

/**
 * Validate a config and derive both APB prescalers. Nothing is written on
 * failure. Mirrored in fake/rcc_fake.c (keep in sync).
 */
static ws_rcc_error_t rcc_check_cfg(const ws_rcc_cfg_t *cfg,
                                    uint32_t *apb1_div, uint32_t *apb2_div)
{
    if (cfg == NULL) {
        return WS_RCC_BAD_FREQ;
    }
    if (cfg->sysclk_hz == 0u || cfg->sysclk_hz > WS_RCC_SYSCLK_MAX_HZ) {
        return WS_RCC_BAD_FREQ;
    }
    if (cfg->apb1_hz == 0u || cfg->apb1_hz > WS_RCC_APB1_MAX_HZ) {
        return WS_RCC_BAD_FREQ;
    }
    if (cfg->apb2_hz == 0u || cfg->apb2_hz > WS_RCC_APB2_MAX_HZ) {
        return WS_RCC_BAD_FREQ;
    }

    uint32_t d1 = derive_apb_prescaler(cfg->sysclk_hz, cfg->apb1_hz);
    uint32_t d2 = derive_apb_prescaler(cfg->sysclk_hz, cfg->apb2_hz);
    if (d1 == 0u || d2 == 0u) {
        return WS_RCC_BAD_FREQ;
    }

    *apb1_div = d1;
    *apb2_div = d2;
    return WS_RCC_OK;
}

ws_rcc_error_t ws_rcc_init(const ws_rcc_cfg_t *cfg)
{
    uint32_t apb1_div = 0u;
    uint32_t apb2_div = 0u;
    ws_rcc_error_t err = rcc_check_cfg(cfg, &apb1_div, &apb2_div);
    if (err != WS_RCC_OK) {
        return err; /* rejected loudly, nothing half-configured */
    }

    /* Locate the CFGR encoding for each derived divider. */
    uint32_t ppre1 = k_apb1_cfgr[0];
    uint32_t ppre2 = k_apb2_cfgr[0];
    for (uint32_t i = 0u; i < (sizeof(k_apb_divs) / sizeof(k_apb_divs[0])); ++i) {
        if (k_apb_divs[i] == apb1_div) {
            ppre1 = k_apb1_cfgr[i];
        }
        if (k_apb_divs[i] == apb2_div) {
            ppre2 = k_apb2_cfgr[i];
        }
    }

    /* Program the bus prescalers: AHB /1 (HCLK = SYSCLK), APB1, APB2. */
    uint32_t cfgr = RCC->CFGR;
    cfgr &= ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2);
    cfgr |= RCC_CFGR_HPRE_DIV1 | ppre1 | ppre2;
    RCC->CFGR = cfgr;

    return WS_RCC_OK;
}

ws_rcc_error_t ws_rcc_enable_gpio_port(ws_gpio_port_t port)
{
    if ((uint32_t)port > (uint32_t)WS_GPIO_PORT_K) {
        return WS_RCC_BAD_PORT;
    }

    /*
     * GPIOAEN..GPIOKEN are AHB1ENR bits 0..10 (contiguous), so the enable bit
     * for @p port is GPIOAEN shifted by the port index. Idempotent: OR-ing an
     * already-set bit has no side effect. Read-back lets the clock take effect
     * before the caller touches the GPIO registers.
     */
    RCC->AHB1ENR |= (RCC_AHB1ENR_GPIOAEN << (uint32_t)port);
    volatile uint32_t unused = RCC->AHB1ENR;
    (void)unused;

    return WS_RCC_OK;
}

const char *ws_rcc_error_message(ws_rcc_error_t err)
{
    switch (err) {
    case WS_RCC_OK:
        return "rcc: ok";
    case WS_RCC_BAD_FREQ:
        return "rcc: bad frequency (zero, over-limit, or underivable prescaler)";
    case WS_RCC_BAD_PORT:
        return "rcc: bad gpio port";
    default:
        return "rcc: unknown error";
    }
}
