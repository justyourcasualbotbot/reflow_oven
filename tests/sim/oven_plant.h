/**
 * @file oven_plant.h
 * @brief A simulated small oven for closed-loop tests: heating element, chamber, and room.
 *
 * The element heats first and passes its heat on, so the chamber lags behind the SSR and keeps
 * climbing for a while after it switches off, like the real thing.
 */
#ifndef WS_OVEN_PLANT_H
#define WS_OVEN_PLANT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float power_w;
    float element_j_per_k;
    float chamber_j_per_k;
    float element_to_chamber_w_per_k;
    float loss_w_per_k;
    float room_c;
    float element_c;
    float chamber_c;
} oven_plant_t;

/** 1200 W: about 2 C/s from cold, slowing to 0.7 C/s near 240 C. */
static inline oven_plant_t oven_plant_typical(void)
{
    return (oven_plant_t){
        .power_w = 1200.0f,
        .element_j_per_k = 200.0f,
        .chamber_j_per_k = 600.0f,
        .element_to_chamber_w_per_k = 20.0f,
        .loss_w_per_k = 3.0f,
        .room_c = 25.0f,
        .element_c = 25.0f,
        .chamber_c = 25.0f,
    };
}

/** Advance by @p dt_s (keep it at 0.1 s or less) with the heater at @p duty (0..1). */
static inline void oven_plant_step(oven_plant_t *p, float duty, float dt_s)
{
    const float flow_w = p->element_to_chamber_w_per_k * (p->element_c - p->chamber_c);
    const float loss_w = p->loss_w_per_k * (p->chamber_c - p->room_c);
    p->element_c += dt_s * ((p->power_w * duty) - flow_w) / p->element_j_per_k;
    p->chamber_c += dt_s * (flow_w - loss_w) / p->chamber_j_per_k;
}

/** What a MAX31855 reports: 0.25 C steps, in C * 100. */
static inline int32_t oven_plant_reading_centi_c(const oven_plant_t *p)
{
    return (int32_t)((p->chamber_c * 4.0f) + 0.5f) * 25;
}

#endif /* WS_OVEN_PLANT_H */
