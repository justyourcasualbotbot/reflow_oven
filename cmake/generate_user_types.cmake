# cmake/generate_user_types.cmake
#
# Assembles <build>/generated/include/user/user_types.h (embedded_c_tech_spec.md §8.5), so user code
# gets the types it needs without being able to see include/system/.
#
# To expose a header, list it here. It may include only the C standard headers, <ws/error/error.h>
# and <ws/time/time.h>, and it needs a named include guard; the build stops if it breaks a rule.
set(WS_USER_TYPE_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/system/reflow_types.h")

set(REFLOW_USER_TYPES_DIR "${CMAKE_BINARY_DIR}/generated/include/user")
set(_user_types_out "${REFLOW_USER_TYPES_DIR}/user_types.h")
set(_user_types_script "${CMAKE_CURRENT_LIST_DIR}/assemble_user_types.cmake")
file(MAKE_DIRECTORY "${REFLOW_USER_TYPES_DIR}")

add_custom_command(
    OUTPUT "${_user_types_out}"
    COMMAND "${CMAKE_COMMAND}"
        "-DOUT=${_user_types_out}"
        "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DHEADERS=${WS_USER_TYPE_HEADERS}"
        -P "${_user_types_script}"
    DEPENDS ${WS_USER_TYPE_HEADERS} "${_user_types_script}" "${CMAKE_CURRENT_LIST_FILE}"
    COMMENT "Generating user_types.h"
    VERBATIM)

# Every target that includes user_api.h must depend on this.
add_custom_target(user_types DEPENDS "${_user_types_out}")
