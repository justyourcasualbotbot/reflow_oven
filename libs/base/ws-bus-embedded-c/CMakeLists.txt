cmake_minimum_required(VERSION 3.21)

# ws-bus-embedded-c — pub/sub message bus for embedded C (standalone workshop copy).
# Zero dependencies. Builds standalone; not consumed by the project build.
project(ws-bus-embedded-c
    VERSION 0.1.0
    DESCRIPTION "Static-allocation pub/sub message bus for embedded C firmware (ws-bus)"
    LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(WS_BUS_WARNING_FLAGS -Wall -Wextra -Werror)
else()
    set(WS_BUS_WARNING_FLAGS "")
endif()

add_library(ws-bus-embedded-c src/bus.c)
add_library(ws-bus::ws-bus-embedded-c ALIAS ws-bus-embedded-c)

target_include_directories(ws-bus-embedded-c
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>)
target_compile_options(ws-bus-embedded-c PRIVATE ${WS_BUS_WARNING_FLAGS})

include(CTest)
if(BUILD_TESTING)
    add_executable(bus_test tests/bus_test.c)
    target_link_libraries(bus_test PRIVATE ws-bus-embedded-c)
    target_compile_options(bus_test PRIVATE ${WS_BUS_WARNING_FLAGS})
    add_test(NAME bus_test COMMAND bus_test)
endif()

include(GNUInstallDirs)
install(TARGETS ws-bus-embedded-c
    EXPORT ws-bus-embedded-c-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT ws-bus-embedded-c-targets
    NAMESPACE ws-bus::
    FILE ws-bus-embedded-c-config.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ws-bus-embedded-c)
