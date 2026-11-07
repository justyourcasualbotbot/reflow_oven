/*
 * include/user/user_types.h — MINIMAL PLACEHOLDER (task P0.S2.T1).
 *
 * Family rule (embedded_c_tech_spec §8.5): user_types.h is assembled at build
 * time from the systems' *_types.h headers and re-exports the system types.
 * Until those headers exist, this checked-in placeholder declares the minimal
 * application-wide types; cmake/generate_user_types.cmake takes over generation
 * in a later task.
 */

#ifndef USER_TYPES_H
#define USER_TYPES_H

#include <stdint.h>

/* Temperature in milli-degrees Celsius (e.g. 25000 == 25.000 °C). */
typedef int32_t user_temp_mdeg_t;

/* Milliseconds since boot. */
typedef uint32_t user_time_ms_t;

#endif /* USER_TYPES_H */
