# cmake/toolchain-host.cmake
#
# Host (native) toolchain: plain host GCC, no cross flags.
#
# Usage (the `debug`/`release` presets already target the host):
#   cmake -S . -B build/host -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-host.cmake
#
# REFLOW_PLATFORM_HOST is defined for host builds by the top-level
# CMakeLists.txt; the toolchain file only pins the compiler.
#
# NOTE: deliberately not setting CMAKE_SYSTEM_NAME — doing so would flip
# CMAKE_CROSSCOMPILING on and pull in the target-only wiring.

set(CMAKE_C_COMPILER gcc CACHE FILEPATH "host C compiler")
set(CMAKE_SIZE size CACHE FILEPATH "size tool for the size-report target")
