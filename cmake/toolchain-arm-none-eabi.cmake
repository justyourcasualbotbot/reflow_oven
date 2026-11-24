# cmake/toolchain-arm-none-eabi.cmake
#
# Target toolchain: arm-none-eabi-gcc for STM32F746G-DISCO.
# Verified against DS10916 Rev 5: Cortex-M7 @ 216 MHz with SINGLE-PRECISION FPU
# (-mfpu=fpv5-sp-d16; never fpv5-d16 which is double-precision for F76x/F77x).

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR ARM)

find_program(REFLOW_ARM_NONE_EABI_GCC arm-none-eabi-gcc)
if(NOT REFLOW_ARM_NONE_EABI_GCC)
    message(FATAL_ERROR
        "arm-none-eabi-gcc not found on PATH. Run inside the stm32 workspace container.")
endif()

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_SIZE arm-none-eabi-size CACHE FILEPATH "size tool for size-report")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(REFLOW_MCU_FLAGS -mcpu=cortex-m7 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard)
string(REPLACE ";" " " REFLOW_MCU_FLAGS_STR "${REFLOW_MCU_FLAGS}")

set(CMAKE_C_FLAGS_INIT "${REFLOW_MCU_FLAGS_STR} -ffunction-sections -fdata-sections")
set(CMAKE_ASM_FLAGS_INIT "${REFLOW_MCU_FLAGS_STR}")

# newlib-nano (project_understanding D9) + link-time ban on dynamic allocation
# (--wrap=malloc/calloc/realloc/free and newlib reentrant _*_r equivalents with
# no wrapper definitions -> undefined symbol error if any TU or libc call uses the heap).
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "--specs=nano.specs --specs=nosys.specs -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free -Wl,--wrap=_malloc_r -Wl,--wrap=_calloc_r -Wl,--wrap=_realloc_r -Wl,--wrap=_free_r")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
