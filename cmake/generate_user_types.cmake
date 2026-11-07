# cmake/generate_user_types.cmake
#
# PLACEHOLDER (task P0.S2.T1) — real generation arrives with the systems layer.
#
# Family rule (embedded_c_tech_spec §8.5): user_types.h is assembled at build
# time from the systems' *_types.h headers ("single source of truth: one line
# per system") into the generated include directory, and the app target
# depends on the generated artifact. Until those headers exist,
# include/user/user_types.h is a checked-in minimal placeholder and this
# script only verifies that it is present.
#
# Usage:
#   cmake -DREFLOW_USER_TYPES=<path> -P cmake/generate_user_types.cmake
#
# (The future wiring is a custom command calling this script with -DOUT=...
# and a list of the systems' type headers, see the spec.)

if(NOT DEFINED REFLOW_USER_TYPES OR REFLOW_USER_TYPES STREQUAL "")
  set(REFLOW_USER_TYPES "${CMAKE_CURRENT_LIST_DIR}/../include/user/user_types.h")
endif()

if(NOT EXISTS "${REFLOW_USER_TYPES}")
  message(FATAL_ERROR "generate_user_types: user_types.h missing: ${REFLOW_USER_TYPES}")
endif()

message(STATUS "generate_user_types: placeholder OK (${REFLOW_USER_TYPES}) — generation not yet wired")
