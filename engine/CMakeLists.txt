cmake_minimum_required(VERSION 3.16)
project(artillery_engine VERSION 0.1 LANGUAGES CXX)

# Release by default: the golden suite replays whole matches and takes minutes at -O0.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(ARTILLERY_BUILD_PC "Build the X11 desktop frontend" ON)
option(ARTILLERY_PC_AUDIO "Enable optional SDL3 PC audio playback" ON)
# Weapon data lives in data/arsenal.json (base -> family -> weapon); a generator emits the C++ table so the
# core keeps no file I/O.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(ARSENAL_TABLE ${CMAKE_CURRENT_BINARY_DIR}/generated/arsenal_table.inc)
set(RADIUS_TABLE ${CMAKE_CURRENT_BINARY_DIR}/generated/radius_overrides.inc)
add_custom_command(OUTPUT ${ARSENAL_TABLE} ${RADIUS_TABLE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_arsenal.py
            ${CMAKE_CURRENT_SOURCE_DIR}/data/arsenal.json ${ARSENAL_TABLE} ${RADIUS_TABLE}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/arsenal.json ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_arsenal.py
    COMMENT "Generating arsenal table")
add_library(artillery_core ${ARSENAL_TABLE} ${RADIUS_TABLE} src/world.cpp src/replay.cpp src/audio.cpp src/resources.cpp src/menu.cpp src/controls.cpp src/camera.cpp src/music.cpp src/sprites.cpp)
target_include_directories(artillery_core PUBLIC src)
target_include_directories(artillery_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_compile_features(artillery_core PUBLIC cxx_std_17)
# Fused multiply-add changes double results (seen with -march=native: replay hash
# diverges); keep the simulation bit-stable across CPUs and compilers.
target_compile_options(artillery_core PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)

if(ARTILLERY_BUILD_PC)
    find_package(X11 REQUIRED)
    add_library(artillery_pc_files src/replay_file.cpp src/resources_pc.cpp)
    target_link_libraries(artillery_pc_files PUBLIC artillery_core)
    target_compile_options(artillery_pc_files PRIVATE -Wall -Wextra -Wpedantic)
    add_executable(artillery_replay src/replay_cli.cpp)
    target_link_libraries(artillery_replay PRIVATE artillery_pc_files)
    target_compile_options(artillery_replay PRIVATE -Wall -Wextra -Wpedantic)
    add_executable(artillery_pc src/main_x11.cpp src/audio_pc.cpp)
    if(ARTILLERY_PC_AUDIO)
        find_package(SDL3 CONFIG QUIET)
        if(TARGET SDL3::SDL3)
            target_compile_definitions(artillery_pc PRIVATE ARTILLERY_HAVE_SDL3_AUDIO=1)
            target_link_libraries(artillery_pc PRIVATE SDL3::SDL3)
        endif()
    endif()
    find_package(Threads REQUIRED)
    target_link_libraries(artillery_pc PRIVATE artillery_pc_files X11::X11 Threads::Threads)
    target_compile_options(artillery_pc PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(artillery_tests tests/world_tests.cpp)
    target_link_libraries(artillery_tests PRIVATE artillery_core)
    add_test(NAME artillery_world COMMAND artillery_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_replay_tests tests/replay_tests.cpp)
    target_link_libraries(artillery_replay_tests PRIVATE artillery_core)
    add_test(NAME artillery_replay COMMAND artillery_replay_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_audio_tests tests/audio_tests.cpp)
    target_link_libraries(artillery_audio_tests PRIVATE artillery_core)
    add_test(NAME artillery_audio COMMAND artillery_audio_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_resource_tests tests/resource_tests.cpp)
    target_link_libraries(artillery_resource_tests PRIVATE artillery_core)
    add_test(NAME artillery_resources COMMAND artillery_resource_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_menu_tests tests/menu_tests.cpp)
    target_link_libraries(artillery_menu_tests PRIVATE artillery_core)
    add_test(NAME artillery_menu COMMAND artillery_menu_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_golden_tests tests/golden_tests.cpp)
    target_link_libraries(artillery_golden_tests PRIVATE artillery_core)
    target_include_directories(artillery_golden_tests PRIVATE tests)
    add_test(NAME artillery_golden COMMAND artillery_golden_tests)
endif()

option(ARTILLERY_BUILD_BENCH "Build the core benchmark" ON)
if(ARTILLERY_BUILD_BENCH)
    add_executable(artillery_calibrate tools/calibrate.cpp)
    target_link_libraries(artillery_calibrate PRIVATE artillery_core)
    foreach(rules 7 9 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38)
        add_test(NAME artillery_calibration_${rules} COMMAND ${CMAKE_COMMAND} -DRULES=${rules} -DEXE=$<TARGET_FILE:artillery_calibrate> -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/tests/calibration_rules${rules}.csv -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/compare_calibration.cmake)
    endforeach()
    add_executable(artillery_bench bench/core_bench.cpp)
    target_link_libraries(artillery_bench PRIVATE artillery_core)
endif()

if(BUILD_TESTING)
    add_executable(artillery_controls_tests tests/controls_tests.cpp)
    target_link_libraries(artillery_controls_tests PRIVATE artillery_core)
    add_test(NAME artillery_controls COMMAND artillery_controls_tests)
    add_executable(artillery_arsenal_tests tests/arsenal_tests.cpp)
    target_link_libraries(artillery_arsenal_tests PRIVATE artillery_core)
    add_test(NAME artillery_arsenal COMMAND artillery_arsenal_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_music_tests tests/music_tests.cpp)
    target_link_libraries(artillery_music_tests PRIVATE artillery_core)
    add_test(NAME artillery_music COMMAND artillery_music_tests)
endif()

if(BUILD_TESTING)
    add_executable(artillery_sprites_tests tests/sprites_tests.cpp)
    target_link_libraries(artillery_sprites_tests PRIVATE artillery_core)
    add_test(NAME artillery_sprites COMMAND artillery_sprites_tests)
endif()
