/**
 * @file rcc_fake.c
 * @brief ws-hal-stm32f7 RCC — HOST FAKE (same public API + test seams).
 *
 * Implements the exact public API of <ws/hal/stm32f7/rcc.h> on the host — no
 * registers, no hardware — plus the TEST SEAMS declared under
 * WS_HAL_STM32F7_HOST_FAKE: derived-state inspection, port-enable tracking.
 * This is what makes the RCC logic testable without hardware.
 *
 * Validation and derivation are mirrored from src/rcc.c (kept in sync) so the
 * fake accepts exactly what the target accepts.
 */

#include <string.h>

#include <ws/hal/stm32f7/rcc.h>

/* Provisional frequency limits — VERIFY against DS10912/RM0385 (mirrors src/rcc.c). */
#define WS_RCC_SYSCLK_MAX_HZ (216000000UL)
#define WS_RCC_APB1_MAX_HZ   (54000000UL)
#define WS_RCC_APB2_MAX_HZ   (108000000UL)

/* Fake backing state — the inspection surface reads this. */
static struct {
    bool inited;
    uint32_t sysclk_hz;
    uint32_t apb1_hz;
    uint32_t apb2_hz;
    uint32_t apb1_prescaler;
    uint32_t apb2_prescaler;
    bool port_enabled[WS_GPIO_PORT_COUNT];
    uint32_t port_enable_count[WS_GPIO_PORT_COUNT];
} s_rcc;

/** Mirrors src/rcc.c derive_apb_prescaler() — keep in sync. */
static uint32_t derive_apb_prescaler(uint32_t sysclk_hz, uint32_t apb_hz)
{
    static const uint32_t k_apb_divs[] = { 1u, 2u, 4u, 8u, 16u };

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

/** Mirrors src/rcc.c rcc_check_cfg() — keep in sync. */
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

    s_rcc.inited = true;
    s_rcc.sysclk_hz = cfg->sysclk_hz;
    s_rcc.apb1_hz = cfg->apb1_hz;
    s_rcc.apb2_hz = cfg->apb2_hz;
    s_rcc.apb1_prescaler = apb1_div;
    s_rcc.apb2_prescaler = apb2_div;

    return WS_RCC_OK;
}

ws_rcc_error_t ws_rcc_enable_gpio_port(ws_gpio_port_t port)
{
    if ((uint32_t)port > (uint32_t)WS_GPIO_PORT_K) {
        return WS_RCC_BAD_PORT;
    }

    /* Idempotent: only the first enable counts (mirrors target OR semantics). */
    if (!s_rcc.port_enabled[(unsigned)port]) {
        s_rcc.port_enabled[(unsigned)port] = true;
        s_rcc.port_enable_count[(unsigned)port] += 1u;
    }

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

/* ------------------------------ TEST SEAMS ------------------------------ */

void ws_rcc_fake_reset(void)
{
    (void)memset(&s_rcc, 0, sizeof(s_rcc));
}

bool ws_rcc_fake_port_enabled(ws_gpio_port_t port)
{
    if ((uint32_t)port > (uint32_t)WS_GPIO_PORT_K) {
        return false;
    }
    return s_rcc.port_enabled[(unsigned)port];
}

uint32_t ws_rcc_fake_port_enable_count(ws_gpio_port_t port)
{
    if ((uint32_t)port > (uint32_t)WS_GPIO_PORT_K) {
        return 0u;
    }
    return s_rcc.port_enable_count[(unsigned)port];
}

void ws_rcc_fake_get_state(ws_rcc_fake_state_t *out)
{
    if (out == NULL) {
        return;
    }
    out->sysclk_hz = s_rcc.sysclk_hz;
    out->apb1_hz = s_rcc.apb1_hz;
    out->apb2_hz = s_rcc.apb2_hz;
    out->apb1_prescaler = s_rcc.apb1_prescaler;
    out->apb2_prescaler = s_rcc.apb2_prescaler;
}
