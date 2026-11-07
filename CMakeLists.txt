# reflow_oven — STM32F746G-DISCO reflow-oven controller
#
# Family rules (every build): C17, -Wall -Wextra -Werror.
# Host (native) build is the default; the target build selects the
# arm-none-eabi toolchain file (see README.md).

cmake_minimum_required(VERSION 3.21)

project(reflow_oven
  VERSION 0.1.0
  DESCRIPTION "STM32F746G-DISCO reflow-oven controller"
  LANGUAGES C)

# C17 everywhere.
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Strict warnings on every build (C only; ASM sources get no C warnings).
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Werror>")

# Dependency manifest: validate deps.json against schemas/deps.schema.json at
# configure time (fail fast naming the offending field), then obtain every
# entry per its type into third_party/. See cmake/Dependencies.cmake.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dependencies.cmake")

# --- core: hidden application implementation -------------------------------
add_library(reflow_core STATIC
  src/app/app_main.c)
# Include roots (flat spellings: "user_types.h", "app_cfg.h", "memory_map.h").
target_include_directories(reflow_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include/user"
  "${CMAKE_CURRENT_SOURCE_DIR}/config/firmware"
  "${CMAKE_CURRENT_SOURCE_DIR}/boards/stm32f746g_disco")

if(NOT CMAKE_CROSSCOMPILING)
  # Host build: the console is real stdout.
  target_compile_definitions(reflow_core PUBLIC REFLOW_PLATFORM_HOST=1)
endif()

# --- app: user entry -------------------------------------------------------
add_executable(reflow_app
  app/main.c)
target_link_libraries(reflow_app PRIVATE reflow_core)

# --- target-only wiring (arm-none-eabi) ------------------------------------
if(CMAKE_CROSSCOMPILING)
  enable_language(ASM)

  set(_cmsis_dev_dir "${REFLOW_LIB_cmsis_device_f7_SOURCE_DIR}")
  if(NOT _cmsis_dev_dir OR NOT EXISTS "${_cmsis_dev_dir}")
    message(FATAL_ERROR
      "cmsis_device_f7 is not populated at ${_cmsis_dev_dir} (see deps.json); "
      "the target build needs its startup/system files.")
  endif()

  # startup / system sources come from the fetched cmsis_device_f7 (never
  # copied). Layout note: startup files are per-device (e.g. gcc/startup_
  # stm32f746xx.s); some CMSIS variants ship a series-wide startup_stm32f7xx.s.
  # Preference: gcc/ toolchain variant > series-wide file > 746-specific > any.
  file(GLOB_RECURSE _all_startups LIST_DIRECTORIES false
    "${_cmsis_dev_dir}/*startup_stm32f7*.s"
    "${_cmsis_dev_dir}/*startup_stm32f7*.S")
  set(_startup_candidates "")
  foreach(_c IN LISTS _all_startups)
    if(_c MATCHES "/gcc/")
      list(APPEND _startup_candidates "${_c}")
    endif()
  endforeach()
  if(NOT _startup_candidates)
    set(_startup_candidates ${_all_startups})
  endif()
  set(_startup_src "")
  foreach(_c IN LISTS _startup_candidates)
    if(NOT _startup_src AND _c MATCHES "startup_stm32f7xx\\.s$")
      set(_startup_src "${_c}")
    endif()
  endforeach()
  if(NOT _startup_src)
    foreach(_c IN LISTS _startup_candidates)
      if(NOT _startup_src AND _c MATCHES "746")
        set(_startup_src "${_c}")
      endif()
    endforeach()
  endif()
  if(NOT _startup_src AND _startup_candidates)
    list(GET _startup_candidates 0 _startup_src)
  endif()
  if(NOT _startup_src)
    message(FATAL_ERROR
      "startup_stm32f7xx.s not found under ${_cmsis_dev_dir} — check the "
      "cmsis_device_f7 ref in deps.json.")
  endif()

  file(GLOB_RECURSE _system_candidates LIST_DIRECTORIES false
    "${_cmsis_dev_dir}/*system_stm32f7xx.c")
  if(NOT _system_candidates)
    message(FATAL_ERROR
      "system_stm32f7xx.c not found under ${_cmsis_dev_dir} — check the "
      "cmsis_device_f7 ref in deps.json.")
  endif()
  list(GET _system_candidates 0 _system_src)

  message(STATUS "reflow_oven: target startup  = ${_startup_src}")
  message(STATUS "reflow_oven: target system   = ${_system_src}")

  target_sources(reflow_app PRIVATE "${_startup_src}" "${_system_src}")
  set_source_files_properties("${_startup_src}" PROPERTIES LANGUAGE ASM)

  # CMSIS core + device headers, located by header name (layout-independent).
  file(GLOB_RECURSE _core_hdr LIST_DIRECTORIES false
    "${REFLOW_LIB_CMSIS_6_SOURCE_DIR}/*core_cm7.h")
  file(GLOB_RECURSE _dev_hdr LIST_DIRECTORIES false
    "${_cmsis_dev_dir}/*stm32f746xx.h")
  if(NOT _core_hdr)
    message(FATAL_ERROR "core_cm7.h not found under ${REFLOW_LIB_CMSIS_6_SOURCE_DIR}")
  endif()
  if(NOT _dev_hdr)
    message(FATAL_ERROR "stm32f746xx.h not found under ${_cmsis_dev_dir}")
  endif()
  list(GET _core_hdr 0 _core_hdr_one)
  list(GET _dev_hdr 0 _dev_hdr_one)
  get_filename_component(_core_inc "${_core_hdr_one}" DIRECTORY)
  get_filename_component(_dev_inc "${_dev_hdr_one}" DIRECTORY)

  target_include_directories(reflow_core PUBLIC "${_core_inc}" "${_dev_inc}")
  target_compile_definitions(reflow_core PUBLIC STM32F746xx)
  target_compile_options(reflow_core PRIVATE -ffunction-sections -fdata-sections)

  # Board linker script + link-time size/map reporting.
  target_link_options(reflow_app PRIVATE
    "-T${CMAKE_CURRENT_SOURCE_DIR}/boards/stm32f746g_disco/stm32f746xx_flash.ld"
    "LINKER:--gc-sections"
    "LINKER:--print-memory-usage"
    "LINKER:-Map=${CMAKE_BINARY_DIR}/reflow_app.map")
else()
  # --- host-only tests -----------------------------------------------------
  enable_testing()
  add_executable(smoke_test
    tests/smoke_test.c)
  target_link_libraries(smoke_test PRIVATE reflow_core)
  add_test(NAME smoke_test COMMAND smoke_test)
endif()

# --- size-report: flash/RAM usage of the target ELF -------------------------
# flash = text + data, RAM = data + bss (data is loaded from flash to RAM).
if(CMAKE_CROSSCOMPILING)
  add_custom_target(size-report
    COMMAND ${CMAKE_COMMAND} -E echo
      "size-report: flash = text + data, RAM = data + bss"
    COMMAND "${CMAKE_SIZE}" --format=berkeley "$<TARGET_FILE:reflow_app>"
    COMMAND "${CMAKE_SIZE}" --format=sysv "$<TARGET_FILE:reflow_app>"
    COMMENT "size-report: flash/RAM usage of reflow_app"
    VERBATIM)
  add_dependencies(size-report reflow_app)
else()
  add_custom_target(size-report
    COMMAND ${CMAKE_COMMAND} -E echo
      "size-report: only meaningful for the target ELF. Configure with -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-arm-none-eabi.cmake and run 'cmake --build <dir> --target size-report'."
    VERBATIM)
endif()
