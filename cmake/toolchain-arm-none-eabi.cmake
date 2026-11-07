# cmake/toolchain-arm-none-eabi.cmake
#
# Target toolchain: arm-none-eabi-gcc, Cortex-M7 with hardware FPU
# (STM32F746G-DISCO: Cortex-M7 @ up to 216 MHz, FPv5-D16 double-precision FPU).
#
# Usage:
#   cmake -S . -B build/target -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-arm-none-eabi.cmake
#
# The startup/system files (startup_stm32f7xx.s, system_stm32f7xx.c) come from
# the fetched cmsis_device_f7 dependency (see deps.json) and are never copied
# into this tree.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR ARM)

find_program(REFLOW_ARM_NONE_EABI_GCC arm-none-eabi-gcc)
if(NOT REFLOW_ARM_NONE_EABI_GCC)
  message(FATAL_ERROR
    "arm-none-eabi-gcc not found on PATH (target toolchain unavailable). "
    "Install the GNU Arm Embedded toolchain to build the firmware target.")
endif()

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_SIZE arm-none-eabi-size CACHE FILEPATH "size tool for the size-report target")

# Compiling for bare metal: do not require a linked executable during
# compiler checks (there is no default linker script / startup code yet).
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# Cortex-M7 + FPU flags (FPv5-D16, hard float ABI) for compile and assemble.
set(REFLOW_MCU_FLAGS -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)
string(REPLACE ";" " " REFLOW_MCU_FLAGS_STR "${REFLOW_MCU_FLAGS}")

set(CMAKE_C_FLAGS_INIT "${REFLOW_MCU_FLAGS_STR}")
set(CMAKE_ASM_FLAGS_INIT "${REFLOW_MCU_FLAGS_STR}")

# Bare-metal link baseline; the board linker script is attached by the
# top-level CMakeLists.txt (it needs the source-tree path).
set(CMAKE_EXE_LINKER_FLAGS_INIT "--specs=nosys.specs")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
