/**
 * @file reflow_types.h
 * @brief Units shared by every system and by user code.
 *
 * Copied into the generated user_types.h (cmake/generate_user_types.cmake), so it may include only
 * C standard headers, <ws/error/error.h> and <ws/time/time.h>.
 */
#ifndef WS_REFLOW_TYPES_H
#define WS_REFLOW_TYPES_H

#include <stdint.h>

/** @brief Temperature in hundredths of a degree Celsius (e.g. 2500 == 25.00 °C). */
typedef int32_t ws_temp_centi_c_t;

/** @brief Milliseconds since boot. */
typedef uint32_t ws_time_ms_t;

#endif /* WS_REFLOW_TYPES_H */
