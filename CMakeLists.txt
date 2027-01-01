# reflow_oven — STM32F7 reflow-oven controller (NUCLEO-F767ZI active + STM32F746G-DISCO preserved)
#
# Family rules (embedded_c_tech_spec.md):
#   - C17, -Wall -Wextra -Werror on every target of ours (not on third-party code)
#   - Dependencies linked from $WS_ROOT/ws-libs/ via deps.json (never copied)
#   - Enforced include boundaries:
#       * reflow_app (app/main.c) sees ONLY include/user/, the generated user_types.h + ws-error
#       * reflow_core (src/app/app_api.c) sees include/system/ + ws_board (HAL-free)
#       * ws_board (boards/<board>/board_init.c) keeps HAL includes PRIVATE
#       * reflow_drivers (src/drivers/*) uses no HAL or board headers at all

cmake_minimum_required(VERSION 3.21)

project(reflow_oven
    VERSION 0.1.0
    DESCRIPTION "STM32F7 reflow-oven controller (NUCLEO-F767ZI / STM32F746G-DISCO)"
    LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# --- Board selection (resolved BEFORE Dependencies.cmake so HAL gets the right MCU macro) ---
set(REFLOW_BOARD "nucleo_f767zi" CACHE STRING
    "Target board support package (nucleo_f767zi or stm32f746g_disco)")
set_property(CACHE REFLOW_BOARD PROPERTY STRINGS nucleo_f767zi stm32f746g_disco)

if(REFLOW_BOARD STREQUAL "nucleo_f767zi")
    set(REFLOW_STM32_DEVICE "STM32F767xx")
    set(REFLOW_STARTUP_FILE "startup_stm32f767xx.s")
    set(REFLOW_LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/boards/nucleo_f767zi/stm32f767xx_flash.ld")
elseif(REFLOW_BOARD STREQUAL "stm32f746g_disco")
    set(REFLOW_STM32_DEVICE "STM32F746xx")
    set(REFLOW_STARTUP_FILE "startup_stm32f746xx.s")
    set(REFLOW_LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/boards/stm32f746g_disco/stm32f746xx_flash.ld")
else()
    message(FATAL_ERROR
        "reflow_oven: unsupported REFLOW_BOARD='${REFLOW_BOARD}' "
        "(expected nucleo_f767zi or stm32f746g_disco)")
endif()

# Bench-only drill that hangs and faults the MCU with the SSR driven ON (preset target-drill).
option(REFLOW_FAULT_DRILL "Build the SELV-bench watchdog / CPU fault drill" OFF)

set(REFLOW_BOARD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/boards/${REFLOW_BOARD}")
set(WS_HAL_STM32F7_DEVICE "${REFLOW_STM32_DEVICE}" CACHE STRING
    "Target STM32F7 CMSIS device macro" FORCE)

# Validate deps.json and link dependencies from $WS_ROOT/ws-libs/ (or CI build/_deps/).
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dependencies.cmake")

# Our warning flags. Link this PRIVATE to every target of ours and to nothing third-party, so a new
# compiler warning in someone else's code cannot break the build (embedded_c_tech_spec.md §3.1).
add_library(reflow_warnings INTERFACE)
target_compile_options(reflow_warnings INTERFACE
    "$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Werror>")

# user_types.h is assembled in the build tree from the headers listed there.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/generate_user_types.cmake")

# --- ws_board: isolated boot-only board startup target (PRIVATE HAL) ---------
add_library(ws_board STATIC
    "${REFLOW_BOARD_DIR}/board_init.c"
    boards/common/board_safety.c
    boards/common/board_thermocouple.c
    boards/common/board_link.c)
target_include_directories(ws_board PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/boards/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
    "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
    "${REFLOW_BOARD_DIR}")
target_link_libraries(ws_board
    PUBLIC ws-error-embedded-c ws-io-embedded-c
    PRIVATE reflow_warnings ws-hal-stm32f7-embedded-c ws-hal-stm32f7-io)
if(NOT CMAKE_CROSSCOMPILING)
    target_compile_definitions(ws_board PRIVATE REFLOW_PLATFORM_HOST=1)
endif()

# --- reflow_drivers: drivers still inside the project (no HAL, board, or project headers).
# Component drivers come from ws-drivers-embedded-c; see CATALOG.md there before adding one.
add_library(reflow_drivers STATIC
    src/drivers/heater_output/heater_output.c)
target_include_directories(reflow_drivers PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/drivers/heater_output")
target_link_libraries(reflow_drivers
    PUBLIC ws-error-embedded-c
    PRIVATE reflow_warnings)

# --- reflow_proto: the messages and their wire format. Plain C17, shared with the ESP32 and the
# computer, so it may depend on nothing else in this project except the units in reflow_types.h.
add_library(reflow_proto STATIC
    src/protocol/reflow_proto/reflow_proto.c)
target_include_directories(reflow_proto PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/protocol/reflow_proto"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/system")
target_link_libraries(reflow_proto PRIVATE reflow_warnings)

# --- reflow_core: hidden app implementation (HAL-free, PRIVATE internals) ----
add_library(reflow_core STATIC
    src/app/app_api.c
    src/systems/temp_sampling/temp_sampling.c
    src/systems/safety_monitor/safety_monitor.c
    src/systems/oven_control/pid.c
    src/systems/oven_control/profile_engine.c
    src/systems/oven_control/oven_control.c
    src/systems/host_link/host_link.c)
target_include_directories(reflow_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include/user"
        "${REFLOW_USER_TYPES_DIR}"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/temp_sampling"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/oven_control"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/host_link")
target_link_libraries(reflow_core
    PUBLIC ws-error-embedded-c
    PRIVATE reflow_warnings reflow_proto ws_board reflow_drivers ws-driver-max31855 ws-bus-embedded-c)
add_dependencies(reflow_core user_types)
if(NOT CMAKE_CROSSCOMPILING)
    target_compile_definitions(reflow_core PRIVATE REFLOW_PLATFORM_HOST=1)
endif()

if(REFLOW_FAULT_DRILL)
    if(NOT CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "REFLOW_FAULT_DRILL is a target-only bench build")
    endif()
    target_compile_definitions(ws_board PRIVATE REFLOW_FAULT_DRILL=1)
    target_compile_definitions(reflow_core PRIVATE REFLOW_FAULT_DRILL=1)
endif()

# --- reflow_app: user entry point (sees ONLY include/user/ + ws-error) -------
add_executable(reflow_app
    app/main.c)
target_link_libraries(reflow_app PRIVATE reflow_warnings reflow_core)
add_dependencies(reflow_app user_types)

# --- target-only wiring (arm-none-eabi, STM32F767ZI / STM32F746NG) -----------
if(CMAKE_CROSSCOMPILING)
    enable_language(ASM)

    set(_cmsis_dev_dir "${REFLOW_LIB_cmsis_device_f7_SOURCE_DIR}")
    set(_cmsis_core_dir "${REFLOW_LIB_CMSIS_6_SOURCE_DIR}")
    if(NOT _cmsis_dev_dir OR NOT EXISTS "${_cmsis_dev_dir}")
        message(FATAL_ERROR "cmsis_device_f7 not available at '${_cmsis_dev_dir}'")
    endif()

    set(_startup_src "${_cmsis_dev_dir}/Source/Templates/gcc/${REFLOW_STARTUP_FILE}")
    set(_system_src "${_cmsis_dev_dir}/Source/Templates/system_stm32f7xx.c")
    if(NOT EXISTS "${_startup_src}" OR NOT EXISTS "${_system_src}")
        message(FATAL_ERROR "Expected CMSIS startup/system files missing under ${_cmsis_dev_dir}")
    endif()

    # Silicon startup target keeps CMSIS includes strictly PRIVATE to itself.
    add_library(ws_stm32f7_startup OBJECT "${_startup_src}" "${_system_src}")
    set_source_files_properties("${_startup_src}" PROPERTIES LANGUAGE ASM)
    target_include_directories(ws_stm32f7_startup PRIVATE
        "${_cmsis_core_dir}/CMSIS/Core/Include"
        "${_cmsis_dev_dir}/Include")

    # SystemCoreClockUpdate() needs the board's real crystal; ST's default is 25 MHz. Read it from
    # board_pins.h so there is only one place to change it.
    set(_board_pins "${REFLOW_BOARD_DIR}/board_pins.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_board_pins}")
    file(STRINGS "${_board_pins}" _hse_line REGEX "^#define WS_BOARD_HSE_HZ ")
    if(NOT _hse_line MATCHES "\\(([0-9]+)u\\)")
        message(FATAL_ERROR "WS_BOARD_HSE_HZ not found in ${_board_pins}")
    endif()
    target_compile_definitions(ws_stm32f7_startup PRIVATE
        ${REFLOW_STM32_DEVICE} "HSE_VALUE=${CMAKE_MATCH_1}U")

    target_link_libraries(reflow_app PRIVATE ws_stm32f7_startup)
    target_link_options(reflow_app PRIVATE
        "-T${REFLOW_LINKER_SCRIPT}"
        "LINKER:--gc-sections"
        "LINKER:--print-memory-usage"
        "LINKER:-Map=${CMAKE_BINARY_DIR}/reflow_app.map")

    add_custom_target(size-report
        COMMAND "${CMAKE_SIZE}" --format=berkeley "$<TARGET_FILE:reflow_app>"
        COMMAND "${CMAKE_SIZE}" --format=sysv "$<TARGET_FILE:reflow_app>"
        COMMENT "size-report (${REFLOW_BOARD}): flash = text + data, RAM = data + bss"
        VERBATIM)
    add_dependencies(size-report reflow_app)
else()
    # --- host-only Unity tests & interactive simulation harness --------------
    enable_testing()
    add_executable(smoke_test
        tests/smoke_test.c)
    target_link_libraries(smoke_test PRIVATE reflow_warnings reflow_core unity)
    add_test(NAME smoke_test COMMAND smoke_test)
    set_tests_properties(smoke_test PROPERTIES TIMEOUT 10)
    add_dependencies(smoke_test user_types)

    add_executable(board_thermocouple_test
        tests/board_thermocouple_test.c)
    target_include_directories(board_thermocouple_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${REFLOW_BOARD_DIR}")
    target_link_libraries(board_thermocouple_test PRIVATE reflow_warnings
        ws_board ws-driver-max31855 ws-hal-stm32f7-embedded-c unity)
    add_test(NAME board_thermocouple_test COMMAND board_thermocouple_test)
    set_tests_properties(board_thermocouple_test PROPERTIES TIMEOUT 10)

    add_executable(heater_output_test
        tests/heater_output_test.c)
    target_link_libraries(heater_output_test PRIVATE reflow_warnings reflow_drivers unity)
    add_test(NAME heater_output_test COMMAND heater_output_test)
    set_tests_properties(heater_output_test PROPERTIES TIMEOUT 10)

    add_executable(temp_sampling_test
        tests/temp_sampling_test.c)
    target_include_directories(temp_sampling_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/temp_sampling")
    target_link_libraries(temp_sampling_test PRIVATE reflow_warnings
        reflow_core
        reflow_proto
        ws-driver-max31855
        reflow_drivers
        ws-bus-embedded-c
        unity)
    add_test(NAME temp_sampling_test COMMAND temp_sampling_test)
    set_tests_properties(temp_sampling_test PROPERTIES TIMEOUT 10)

    add_executable(safety_monitor_test
        tests/safety_monitor_test.c)
    target_include_directories(safety_monitor_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor")
    target_link_libraries(safety_monitor_test PRIVATE reflow_warnings
        reflow_core
        reflow_proto
        ws-bus-embedded-c
        unity)
    add_test(NAME safety_monitor_test COMMAND safety_monitor_test)
    set_tests_properties(safety_monitor_test PROPERTIES TIMEOUT 10)

    add_executable(reflow_proto_test
        tests/reflow_proto_test.c)
    target_link_libraries(reflow_proto_test PRIVATE reflow_warnings reflow_proto unity)
    add_test(NAME reflow_proto_test COMMAND reflow_proto_test)
    set_tests_properties(reflow_proto_test PROPERTIES TIMEOUT 10)

    foreach(_t pid_test profile_engine_test oven_control_test host_link_test)
        add_executable(${_t} tests/${_t}.c)
        target_include_directories(${_t} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
            "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/oven_control"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/host_link")
        target_link_libraries(${_t} PRIVATE reflow_warnings
            reflow_core
            reflow_proto
            ws-bus-embedded-c
            unity)
        add_test(NAME ${_t} COMMAND ${_t})
        set_tests_properties(${_t} PROPERTIES TIMEOUT 10)
    endforeach()

    add_executable(sensing_safety_integration_test
        tests/sensing_safety_integration_test.c)
    target_include_directories(sensing_safety_integration_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
        "${REFLOW_BOARD_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/temp_sampling"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor")
    target_link_libraries(sensing_safety_integration_test PRIVATE reflow_warnings
        reflow_core
        reflow_proto
        ws-driver-max31855
        reflow_drivers
        ws_board
        ws-bus-embedded-c
        ws-hal-stm32f7-embedded-c
        unity)
    add_test(NAME sensing_safety_integration_test COMMAND sensing_safety_integration_test)
    set_tests_properties(sensing_safety_integration_test PROPERTIES TIMEOUT 10)

    add_executable(heater_safety_integration_test
        tests/heater_safety_integration_test.c)
    target_include_directories(heater_safety_integration_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
        "${REFLOW_BOARD_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor")
    target_link_libraries(heater_safety_integration_test PRIVATE reflow_warnings
        reflow_core
        reflow_proto
        reflow_drivers
        ws_board
        ws-bus-embedded-c
        ws-hal-stm32f7-embedded-c
        unity)
    add_test(NAME heater_safety_integration_test COMMAND heater_safety_integration_test)
    set_tests_properties(heater_safety_integration_test PROPERTIES TIMEOUT 10)

    add_executable(app_wiring_test
        tests/app_wiring_test.c)
    target_include_directories(app_wiring_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${REFLOW_BOARD_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware")
    target_link_libraries(app_wiring_test PRIVATE reflow_warnings
        reflow_core
        reflow_proto
        ws_board
        ws-hal-stm32f7-embedded-c
        unity)
    add_test(NAME app_wiring_test COMMAND app_wiring_test)
    set_tests_properties(app_wiring_test PROPERTIES TIMEOUT 10)
    add_dependencies(app_wiring_test user_types)

    # The whole application on a simulated oven, as a test and as a program to watch. Both use the
    # host-only hooks in app_test_hooks.h.
    foreach(_t control_loop_test link_loop_test)
        add_executable(${_t} tests/${_t}.c)
        target_link_libraries(${_t} PRIVATE unity)
    endforeach()
    add_executable(reflow_run_sim tests/sim/run_sim.c)
    add_executable(reflow_ui_sim tests/sim/ui_sim.c tests/sim/ui_front.c)
    add_executable(reflow_board_sim tests/sim/board_sim.c)
    target_compile_definitions(reflow_board_sim PRIVATE _GNU_SOURCE=1)
    foreach(_t control_loop_test link_loop_test reflow_run_sim reflow_ui_sim reflow_board_sim)
        target_include_directories(${_t} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
            "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
            "${REFLOW_BOARD_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/temp_sampling"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/oven_control"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/host_link")
        target_link_libraries(${_t} PRIVATE reflow_warnings
            reflow_core
            reflow_proto
            ws-driver-max31855
            ws_board
            ws-bus-embedded-c
            ws-hal-stm32f7-embedded-c)
        target_compile_definitions(${_t} PRIVATE REFLOW_PLATFORM_HOST=1)
        add_dependencies(${_t} user_types)
    endforeach()
    foreach(_t control_loop_test link_loop_test)
        add_test(NAME ${_t} COMMAND ${_t})
        set_tests_properties(${_t} PROPERTIES TIMEOUT 10)
    endforeach()

    # The browser simulator without the browser: reflow_ui_sim and the web bridge.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME ui_sim_test
        COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/sim/ui/bridge_test.py"
            "$<TARGET_FILE:reflow_ui_sim>")
    set_tests_properties(ui_sim_test PROPERTIES TIMEOUT 60)

    add_executable(reflow_sim
        tests/sim/phase0_sim.c)
    target_include_directories(reflow_sim PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include/system"
        "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
        "${REFLOW_BOARD_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/temp_sampling"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/systems/safety_monitor")
    target_link_libraries(reflow_sim PRIVATE reflow_warnings
        reflow_core
        reflow_proto
        ws-driver-max31855
        reflow_drivers
        ws_board
        ws-bus-embedded-c
        ws-hal-stm32f7-embedded-c)
    target_compile_definitions(reflow_sim PRIVATE REFLOW_PLATFORM_HOST=1)
    add_dependencies(reflow_sim user_types)

    # The computer's end of the link to a real board. It needs nothing from the application.
    add_executable(reflow_link tests/sim/link_tool.c tests/sim/ui_front.c)
    target_include_directories(reflow_link PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware")
    target_link_libraries(reflow_link PRIVATE reflow_warnings reflow_proto ws-error-embedded-c)
    target_compile_definitions(reflow_link PRIVATE _GNU_SOURCE=1)

    add_custom_target(size-report
        COMMAND ${CMAKE_COMMAND} -E echo
            "size-report: target-only. Run 'scripts/build.sh target-debug' or 'scripts/build.sh target-release'."
        VERBATIM)
endif()
