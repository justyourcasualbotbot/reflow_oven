/**
 * @file user_types.h
 * @brief Minimal placeholder until systems layer wires cmake/generate_user_types.cmake (§8.5).
 */
#ifndef WS_USER_TYPES_H
#define WS_USER_TYPES_H

#include <stdint.h>

/** @brief Temperature in hundredths of a degree Celsius (e.g. 2500 == 25.00 °C). */
typedef int32_t ws_temp_centi_c_t;

/** @brief Milliseconds since boot. */
typedef uint32_t ws_time_ms_t;

#endif /* WS_USER_TYPES_H */
