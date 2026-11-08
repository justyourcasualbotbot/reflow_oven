# ws-hal-stm32f7-embedded-c — standalone build (workshop copy)
#
# Host build (default):   fake/ implementation + standalone ctest tests.
# Optional cross-check:   compile src/*.c (CMSIS register implementation) for
#                         Cortex-M7 when arm-none-eabi-gcc and CMSIS headers
#                         are available; skipped with a clear status otherwise.

cmake_minimum_required(VERSION 3.21)

project(ws-hal-stm32f7-embedded-c
        VERSION 0.1.0
        DESCRIPTION "ws HAL base library for STM32F7: rcc + gpio + timebase + uart"
        LANGUAGES C)

# C17 + strict warnings everywhere (host library, tests, cross-check alike).
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -Werror)

option(WS_HAL_STM32F7_USE_FAKE
       "Build the host fake implementation instead of the CMSIS register implementation"
       ON)
set(CMSIS_INCLUDE_DIRS "" CACHE STRING
    "Semicolon-separated CMSIS include dirs (cmsis_device_f7/Include + CMSIS_6/CMSIS/Core/Include); auto-located from ../../../third_party when empty")

# --- CMSIS dependency material (never vendored; consumed as headers only) ---
set(_ws_cmsis_dirs ${CMSIS_INCLUDE_DIRS})
if(NOT _ws_cmsis_dirs)
    set(_ws_third_party "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party")
    foreach(_probe
            "${_ws_third_party}/cmsis_device_f7/Include"
            "${_ws_third_party}/CMSIS_6/CMSIS/Core/Include")
        if(EXISTS "${_probe}")
            list(APPEND _ws_cmsis_dirs "${_probe}")
        endif()
    endforeach()
endif()

# --- the library: one compulsory target name, two interchangeable backends ---
if(WS_HAL_STM32F7_USE_FAKE)
    add_library(ws-hal-stm32f7-embedded-c
                fake/rcc_fake.c
                fake/gpio_fake.c
                fake/timebase_fake.c
                fake/uart_fake.c)
    # Test seams in the public headers compile only for the fake build.
    target_compile_definitions(ws-hal-stm32f7-embedded-c
                               PUBLIC WS_HAL_STM32F7_HOST_FAKE)
else()
    if(NOT _ws_cmsis_dirs)
        message(FATAL_ERROR
                "ws-hal-stm32f7: WS_HAL_STM32F7_USE_FAKE=OFF needs CMSIS headers; "
                "pass -DCMSIS_INCLUDE_DIRS=\"<cmsis_device_f7/Include>;<CMSIS_6/CMSIS/Core/Include>\"")
    endif()
    add_library(ws-hal-stm32f7-embedded-c
                src/rcc.c
                src/gpio.c
                src/timebase.c
                src/uart.c)
    target_compile_definitions(ws-hal-stm32f7-embedded-c PRIVATE STM32F746xx)
    target_include_directories(ws-hal-stm32f7-embedded-c PRIVATE ${_ws_cmsis_dirs})
endif()

target_include_directories(ws-hal-stm32f7-embedded-c PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)

# --- standalone host tests via ctest (fake build only; zero external deps) ---
if(WS_HAL_STM32F7_USE_FAKE)
    enable_testing()
    foreach(_unit gpio rcc timebase uart)
        add_executable(${_unit}_test tests/${_unit}_test.c)
        target_link_libraries(${_unit}_test PRIVATE ws-hal-stm32f7-embedded-c)
        add_test(NAME ${_unit}_test COMMAND ${_unit}_test)
    endforeach()
endif()

# --- OPTIONAL target cross-check: compile src/*.c for Cortex-M7 -------------
find_program(WS_ARM_NONE_EABI_GCC NAMES arm-none-eabi-gcc)

if(WS_ARM_NONE_EABI_GCC AND _ws_cmsis_dirs)
    set(_ws_cross_out "${CMAKE_CURRENT_BINARY_DIR}/cross-check")
    set(_ws_cross_incs)
    foreach(_dir IN LISTS _ws_cmsis_dirs)
        list(APPEND _ws_cross_incs "-I${_dir}")
    endforeach()
    set(_ws_cross_objs)
    foreach(_src rcc gpio timebase uart)
        set(_obj "${_ws_cross_out}/${_src}.o")
        add_custom_command(
            OUTPUT "${_obj}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_ws_cross_out}"
            COMMAND ${WS_ARM_NONE_EABI_GCC}
                    -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
                    -std=c17 -Wall -Wextra -Werror -DSTM32F746xx
                    ${_ws_cross_incs}
                    -I"${CMAKE_CURRENT_SOURCE_DIR}/include"
                    -c "${CMAKE_CURRENT_SOURCE_DIR}/src/${_src}.c"
                    -o "${_obj}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/${_src}.c"
                    "${CMAKE_CURRENT_SOURCE_DIR}/include/ws/hal/stm32f7/rcc.h"
                    "${CMAKE_CURRENT_SOURCE_DIR}/include/ws/hal/stm32f7/gpio.h"
                    "${CMAKE_CURRENT_SOURCE_DIR}/include/ws/hal/stm32f7/timebase.h"
                    "${CMAKE_CURRENT_SOURCE_DIR}/include/ws/hal/stm32f7/uart.h"
            COMMENT "ws-hal-stm32f7 cross-check: src/${_src}.c for Cortex-M7"
            VERBATIM)
        list(APPEND _ws_cross_objs "${_obj}")
    endforeach()
    add_custom_target(ws-hal-stm32f7-cross-check ALL DEPENDS ${_ws_cross_objs})
    message(STATUS
            "ws-hal-stm32f7: target cross-check ENABLED (${WS_ARM_NONE_EABI_GCC}; "
            "CMSIS: ${_ws_cmsis_dirs})")
else()
    message(STATUS
            "ws-hal-stm32f7: target cross-check SKIPPED (arm-none-eabi-gcc found: "
            "${WS_ARM_NONE_EABI_GCC}; CMSIS include dirs: '${_ws_cmsis_dirs}'). "
            "Install arm-none-eabi-gcc and/or pass -DCMSIS_INCLUDE_DIRS=... to enable; "
            "host build + tests are unaffected.")
endif()
