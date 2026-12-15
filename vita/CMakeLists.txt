cmake_minimum_required(VERSION 3.24)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE FILEPATH "VitaSDK")
endif()
project(WormsArmageddonVita LANGUAGES C CXX)
include("$ENV{VITASDK}/share/vita.cmake")

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(RECOMP_GAME_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(POP_ROOT "${RECOMP_GAME_DIR}/kit" CACHE PATH "Pinned recomp-kit directory")
set(POP_BUILD_ROOT "${RECOMP_GAME_DIR}/build" CACHE PATH "Directory containing recomp/gen")
set(POP_ARCHIVE_DIR "${CMAKE_BINARY_DIR}/lib")
set(POP_TRANSLATE ON CACHE STRING "ON for local game code, STUB for SDK and runtime smoke")
set_property(CACHE POP_TRANSLATE PROPERTY STRINGS ON STUB)
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
include("${POP_ROOT}/cmake/Warnings.cmake")

set(config_dir "${CMAKE_BINARY_DIR}/generated")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${RECOMP_GAME_DIR}/game.toml" "${RECOMP_GAME_DIR}/globals.toml"
  "${POP_ROOT}/tools/gen_game_config.py" "${POP_ROOT}/tools/game_config.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${POP_ROOT}/tools/gen_game_config.py"
  --game-dir "${RECOMP_GAME_DIR}" --header "${config_dir}/game_config.h"
  --cmake "${config_dir}/game_config.cmake" COMMAND_ERROR_IS_FATAL ANY)
include("${config_dir}/game_config.cmake")
include_directories("${config_dir}")
add_compile_definitions(GUEST_IMAGE_BASE=${RECOMP_IMAGE_BASE} GUEST_HEAP_BASE=${RECOMP_HEAP_BASE}
  GUEST_LAYOUT_END=${RECOMP_LAYOUT_END} GUEST_SIZE=${RECOMP_GUEST_SIZE}
  RECOMP_DEV_LOADERS=0)
# Keep section addresses and unwind tables under control on the large static ARM link.
add_compile_options(-ffunction-sections -fdata-sections)
include("${POP_ROOT}/cmake/Translate.cmake")

add_custom_target(check_binaries)
# The first entry-point harness excludes FFmpeg.
function(pop_link_video target)
endfunction()

# VitaSDK uses a GNU-compatible linker with an embedded CMake platform.
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE "LINKER:--whole-archive" "<LINK_ITEM>" "LINKER:--no-whole-archive")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)

add_library(recomp_platform OBJECT os_vita.cpp "${POP_ROOT}/platform/env.cpp")
target_include_directories(recomp_platform PUBLIC "${POP_ROOT}")
# GCC checks pthread_cancel through a weak reference before starting a
# std::thread. Weak references alone do not extract members of libpthread.a.
target_link_libraries(recomp_platform PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,pthread>"
  SceLibKernel_stub SceSysmem_stub
  SceIofilemgr_stub SceKernelThreadMgr_stub)

add_subdirectory("${POP_ROOT}/runtime" "${CMAKE_BINARY_DIR}/runtime" EXCLUDE_FROM_ALL)
set_property(TARGET recomp_miniz PROPERTY POSITION_INDEPENDENT_CODE OFF)
set_property(SOURCE "${POP_ROOT}/runtime/user32.cpp" TARGET_DIRECTORY recomp_runtime
  APPEND PROPERTY COMPILE_OPTIONS -include cstring)
add_subdirectory("${POP_ROOT}/dx" "${CMAKE_BINARY_DIR}/dx" EXCLUDE_FROM_ALL)
# GCC needs the external linkage spelled on the weak const definitions.
# Apply the compatibility change to a generated copy of the pinned unit.
set(loader_original "${POP_ROOT}/runtime/loader.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${loader_original}")
file(READ "${loader_original}" loader_source)
string(REPLACE "__attribute__((weak)) const" "__attribute__((weak)) extern const"
  loader_source "${loader_source}")
file(CONFIGURE OUTPUT "${config_dir}/vita_loader.cpp" CONTENT "${loader_source}" @ONLY)
get_target_property(runtime_sources recomp_runtime SOURCES)
# Use the game-owned coroutine bridge for the Vita turn handoff.
list(REMOVE_ITEM runtime_sources loader.cpp seh.cpp profile.cpp wa_coro.cpp)
set_property(TARGET recomp_runtime PROPERTY SOURCES "${runtime_sources}")
set(seh_original "${POP_ROOT}/runtime/seh.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${seh_original}")
file(READ "${seh_original}" seh_source)
string(REPLACE "!defined(__wasm__) && !defined(_WIN32)"
  "__has_include(<execinfo.h>) && !defined(__wasm__) && !defined(_WIN32)" seh_source "${seh_source}")
file(CONFIGURE OUTPUT "${config_dir}/vita_seh.cpp" CONTENT "${seh_source}" @ONLY)
set(profile_original "${POP_ROOT}/runtime/profile.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${profile_original}")
file(READ "${profile_original}" profile_source)
string(REPLACE "extern \"C\" const int recomp_profile_enabled = [] {"
  "extern \"C\" { const int recomp_profile_enabled = [] {" profile_source "${profile_source}")
string(REPLACE "}();
// Generated table" "}(); }
// Generated table" profile_source "${profile_source}")
file(CONFIGURE OUTPUT "${config_dir}/vita_profile.cpp" CONTENT "${profile_source}" @ONLY)
target_sources(recomp_runtime PRIVATE "${config_dir}/vita_loader.cpp"
  "${config_dir}/vita_seh.cpp" "${config_dir}/vita_profile.cpp")
file(GLOB wa_compat CONFIGURE_DEPENDS "${RECOMP_GAME_DIR}/native/compat/*.cpp")
# This target uses an unpacked GOG installation as a read-only data source.
target_sources(recomp_runtime PRIVATE ${wa_compat} "${POP_ROOT}/mods/overlay.cpp"
  "${RECOMP_GAME_DIR}/native/wa_coro.cpp")

add_executable(wa-vita-startup.elf startup.cpp)
target_include_directories(wa-vita-startup.elf PRIVATE "${POP_ROOT}")
target_link_libraries(wa-vita-startup.elf PRIVATE recomp_platform recomp_runtime SceAppMgr_stub)
target_link_options(wa-vita-startup.elf PRIVATE -Wl,--gc-sections)
pop_link_gen(wa-vita-startup.elf)
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")
target_sources(wa-vita-startup.elf PRIVATE present.cpp audio_sink.cpp controls.cpp
  "${POP_ROOT}/host/input.cpp" "${POP_ROOT}/host/audio/mixer.cpp"
  "${POP_ROOT}/host/audio_math.cpp" "${POP_ROOT}/host/audio_capture.cpp")
target_link_libraries(wa-vita-startup.elf PRIVATE recomp_dx SceDisplay_stub SceAudio_stub SceCtrl_stub)
vita_create_self(eboot.bin wa-vita-startup.elf)
if(POP_TRANSLATE STREQUAL "STUB")
  target_compile_definitions(wa-vita-startup.elf PRIVATE WA_VITA_STUB)
  vita_create_vpk(wa-vita-startup.vpk WAVT00004 eboot.bin VERSION "00.01" NAME "WA Vita Startup")
else()
  include(livearea/Package.cmake)
  wa_create_livearea_vpk(wa-vita-startup.vpk eboot.bin)
endif()
