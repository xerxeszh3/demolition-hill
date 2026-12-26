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
target_compile_definitions(port_tests PRIVATE REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/reference")
add_executable(hill_tests test_hill.cpp ${PORT_SOURCES})
add_executable(derby_tests test_derby.cpp ${PORT_SOURCES})
add_executable(crash_tests test_crash.cpp ${PORT_SOURCES})
add_executable(sound_tests test_sound.cpp ${PORT_SOURCES})
add_executable(career_tests test_career.cpp ${PORT_SOURCES})
add_executable(tyre_tests test_tyres.cpp ${PORT_SOURCES})
add_executable(pad_tests test_pads.cpp ${PORT_SOURCES})
add_executable(net_tests test_net.cpp ${PORT_SOURCES})
add_executable(handling_tests test_handling.cpp ${PORT_SOURCES})
add_executable(land_tests test_land.cpp ${PORT_SOURCES})
target_compile_definitions(sound_tests PRIVATE SOUND_DIR="${ROOT}/game/assets/audio")
enable_testing()
foreach(name port hill derby crash sound net career tyre pad land handling)
    target_include_directories(${name}_tests PRIVATE ${CORE} ${ROOT}/native/core/include)
    if(MSVC)
        target_compile_options(${name}_tests PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${name}_tests PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${name} COMMAND ${name}_tests)
endforeach()
# It measures how fast the engines are computed, so nothing else runs beside it.
set_tests_properties(sound PROPERTIES RUN_SERIAL TRUE)
