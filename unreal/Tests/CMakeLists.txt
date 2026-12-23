# SPDX-License-Identifier: GPL-3.0-or-later
# Checks the Unreal port's engine-neutral code against recordings of the Godot
# game. Needs neither engine:
#
#   cmake -S unreal/Tests -B build/port-tests -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/port-tests && ctest --test-dir build/port-tests --output-on-failure
cmake_minimum_required(VERSION 3.25)
project(demo_hill_port_tests CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../Source/DemolitionHill/Core)
file(GLOB PORT_SOURCES CONFIGURE_DEPENDS ${CORE}/src/*.cpp)
add_executable(port_tests test_port.cpp ${PORT_SOURCES})
target_include_directories(port_tests PRIVATE ${CORE} ${ROOT}/native/core/include)
target_compile_definitions(port_tests PRIVATE REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/reference")
if(MSVC)
    target_compile_options(port_tests PRIVATE /W4 /utf-8)
else()
    target_compile_options(port_tests PRIVATE -Wall -Wextra)
endif()
enable_testing()
add_test(NAME port COMMAND port_tests)
