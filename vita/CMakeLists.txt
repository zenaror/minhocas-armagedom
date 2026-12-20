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
option(VITA_PROJECTION_RASTER_PROBE "Include the offline projection raster timing boundaries" OFF)
option(VITA_ASPECT_PROBE "Use the 720x408 fullscreen Vita gameplay viewport" ON)
set_property(CACHE POP_TRANSLATE PROPERTY STRINGS ON STUB)
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
include("${POP_ROOT}/cmake/Warnings.cmake")

set(config_dir "${CMAKE_BINARY_DIR}/generated")
configure_file(display_config.h.in "${config_dir}/vita_display_config.h" @ONLY)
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

if(POP_REAL_GEN)
  set(raster_generator "${CMAKE_CURRENT_SOURCE_DIR}/specialize_raster.py")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${raster_generator}")
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${raster_generator}" "${POP_GEN_DIR}" "${config_dir}"
    OUTPUT_VARIABLE raster_units OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  string(REPLACE "\n" ";" raster_units "${raster_units}")
  get_target_property(translated_sources recomp_gen SOURCES)
  foreach(unit IN LISTS raster_units)
    string(REPLACE "|" ";" names "${unit}")
    list(GET names 0 original)
    list(GET names 1 specialized)
    if(VITA_PROJECTION_RASTER_PROBE AND specialized MATCHES "/vita_chunk_028[.]c$")
      set_property(SOURCE "${specialized}" APPEND PROPERTY COMPILE_DEFINITIONS VITA_PROJECTION_RASTER_PROBE)
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
    list(REMOVE_ITEM translated_sources "${original}")
    list(APPEND translated_sources "${specialized}")
  endforeach()
  set_property(TARGET recomp_gen PROPERTY SOURCES "${translated_sources}")
  target_sources(recomp_gen PRIVATE native_fire_motion.c native_fire_motion_consumer.c)
endif()

if(VITA_PROJECTION_RASTER_PROBE)
  set_property(SOURCE performance.cpp APPEND PROPERTY COMPILE_DEFINITIONS VITA_PROJECTION_RASTER_PROBE)
endif()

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
# Time a few existing shim boundaries without changing the pinned kit checkout.
function(vita_probe_shims target original)
  cmake_parse_arguments(PROBE "" "" "SCOPES" ${ARGN})
  get_filename_component(unit "${original}" NAME)
  get_filename_component(original_dir "${original}" DIRECTORY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
  file(READ "${original}" source)
  set(source "#include <performance.h>\n${source}")
  foreach(scope IN LISTS PROBE_SCOPES)
    string(REPLACE "|" ";" fields "${scope}")
    list(GET fields 0 signature)
    list(GET fields 1 phase)
    string(FIND "${source}" "${signature} {" signature_at)
    if(signature_at LESS 0)
      message(FATAL_ERROR "Vita measurement signature missing: ${signature}")
    endif()
    string(REPLACE "${signature} {" "${signature} {\n    VitaPerfScope measurement(VitaPerfPhase::${phase});"
      source "${source}")
  endforeach()
  if(unit STREQUAL "ddraw.cpp")
    include("${CMAKE_CURRENT_SOURCE_DIR}/direct_surface.cmake")
  elseif(unit STREQUAL "kernel32.cpp")
    set(handoff "void record_handoff_locked(size_t from, size_t to, const char *why) {")
    string(FIND "${source}" "${handoff}" handoff_at)
    if(handoff_at LESS 0)
      message(FATAL_ERROR "Vita guest handoff marker missing")
    endif()
    string(REPLACE "${handoff}" "${handoff}\n    vita_p8_handoff();" source "${source}")
    set(source "#include <indexed_present.h>\n#include <ansi_profile.h>\n${source}")
    # Vita newlib does not consume size_t arguments written as %zu. In the
    # scheduler dump this shifts the following %s and faults while reporting a wait.
    set(scheduler_dump "void dump_scheduler_locked(const char *what, size_t me) {")
    string(FIND "${source}" "${scheduler_dump}" dump_begin)
    if(dump_begin LESS 0)
      message(FATAL_ERROR "Vita scheduler dump signature missing")
    endif()
    string(SUBSTRING "${source}" ${dump_begin} -1 dump_remainder)
    string(FIND "${dump_remainder}" "\n}" dump_end)
    if(dump_end LESS 0)
      message(FATAL_ERROR "Vita scheduler dump implementation missing")
    endif()
    string(SUBSTRING "${dump_remainder}" 0 ${dump_end} dump_original)
    string(REPLACE "%zu" "%lu" dump "${dump_original}")
    string(REPLACE "what, me, g_baton," "what, static_cast<unsigned long>(me), static_cast<unsigned long>(g_baton),"
      dump "${dump}")
    string(REPLACE "threads().size());" "static_cast<unsigned long>(threads().size()));" dump "${dump}")
    string(REPLACE "t->index, t->handle" "static_cast<unsigned long>(t->index), t->handle" dump "${dump}")
    string(REPLACE "h.from, h.to, h.why" "static_cast<unsigned long>(h.from), static_cast<unsigned long>(h.to), h.why"
      dump "${dump}")
    set(wait_detail [=[
    for (const GuestThread *t : threads()) {
        if (!t->blocked || t->wait_kind != W_OBJECTS)
            continue;
        const X86 *ctx = t->is_main ? loader_context() : &t->ctx;
        const uint32_t sp = ctx->r[R_ESP];
        const uint32_t caller = gm_valid(sp, 4) ? rd32(sp) : 0;
        for (uint32_t i = 0; i < t->wait_n; ++i) {
            const uint32_t handle = t->wait_h[i];
            const HObj *object = handle_any(handle);
            fprintf(stderr, "[sched] wait id=%u eip=%08x caller=%08x handle=%08x kind=%d signalled=%d count=%d owner=%u\n",
                    t->id, ctx->eip, caller, handle, object ? int(object->kind) : -1,
                    object && object->signalled, object ? object->count : 0, object ? object->owner_tid : 0);
        }
    }
]=])
    string(REPLACE "    uint32_t n = g_handoff_count" "${wait_detail}    uint32_t n = g_handoff_count" dump "${dump}")
    string(REPLACE "${dump_original}" "${dump}" source "${source}")
    foreach(kind IN ITEMS Int String)
      set(signature "void k_GetPrivateProfile${kind}A(X86 *c) {")
      string(FIND "${source}" "${signature}" begin)
      if(begin LESS 0)
        message(FATAL_ERROR "Vita ANSI profile signature missing")
      endif()
      string(SUBSTRING "${source}" ${begin} -1 remainder)
      string(FIND "${remainder}" "\n}" end)
      if(end LESS 0)
        message(FATAL_ERROR "Vita ANSI profile implementation missing")
      endif()
      string(SUBSTRING "${remainder}" 0 ${end} stub)
      string(TOLOWER "${kind}" operation)
      string(REPLACE "${stub}" "${signature}\n    vita_get_private_profile_${operation}(c);" source "${source}")
    endforeach()
  elseif(unit STREQUAL "kernel32_wide.cpp")
    string(APPEND source "\n#include <ansi_profile.inc>\n")
  elseif(unit STREQUAL "misc.cpp")
    set(source "#include <display_mode.h>\n${source}")
    set(registry_value [=[            values[val.first] = rv;]=])
    string(FIND "${source}" "${registry_value}" registry_value_at)
    if(registry_value_at LESS 0)
      message(FATAL_ERROR "Vita registry load marker missing")
    endif()
    set(vita_game_resolution [=[
            // Honor old profiles while selecting the port's sole gameplay resolution.
            if (key.first.ends_with(R"(\Software\Team17SoftwareLTD\WormsArmageddon\Options)")) {
                if (val.first == "DisplayXSize" || val.first == "DisplayYSize") {
                    rv.type = 4;
                    rv.dword = val.first == "DisplayXSize" ? VITA_GAME_WIDTH : VITA_GAME_HEIGHT;
                }
            }
            values[val.first] = rv;]=])
    string(REPLACE "${registry_value}" "${vita_game_resolution}" source "${source}")
    set(registry_reset [=[    g_registry_dirty = false;

    std::string path = registry_path();]=])
    string(FIND "${source}" "${registry_reset}" registry_reset_at)
    if(registry_reset_at LESS 0)
      message(FATAL_ERROR "Vita registry reset marker missing")
    endif()
    set(vita_registry_defaults [=[    g_registry_dirty = false;
    regstore().try_emplace(R"(HKEY_CURRENT_USER\Software)");
    regstore().try_emplace(R"(HKEY_CURRENT_USER\Software\Team17SoftwareLTD)");
    regstore().try_emplace(R"(HKEY_LOCAL_MACHINE\Software)");
    regstore().try_emplace(R"(HKEY_LOCAL_MACHINE\Software\Team17SoftwareLTD)");
    regstore().try_emplace(R"(HKEY_LOCAL_MACHINE\Software\Team17SoftwareLTD\WormsArmageddon)");
    auto &installation = regstore()[R"(HKEY_CURRENT_USER\Software\Team17SoftwareLTD\WormsArmageddon)"];
    installation.try_emplace("PATH", RegValue{1, R"(C:\WormsArmageddon)", 0, {}});
    auto &setup = regstore()[R"(HKEY_CURRENT_USER\Software\Team17SoftwareLTD\WormsArmageddon\Data)"];
    setup.try_emplace("FirstRun", RegValue{4, {}, 1, {}});
    for (const char *key : {
            R"(HKEY_CURRENT_USER\Software\Team17SoftwareLTD\WormsArmageddon\Options)",
            R"(HKEY_LOCAL_MACHINE\Software\Team17SoftwareLTD\WormsArmageddon\Options)"}) {
        auto &options = regstore()[key];
        options.try_emplace("DisplayXSize", RegValue{4, {}, VITA_GAME_WIDTH, {}});
        options.try_emplace("DisplayYSize", RegValue{4, {}, VITA_GAME_HEIGHT, {}});
    }
    auto &options = regstore()[R"(HKEY_CURRENT_USER\Software\Team17SoftwareLTD\WormsArmageddon\Options)"];
    options.try_emplace("Renderer", RegValue{4, {}, 1, {}});
    options.try_emplace("HardwareRendering", RegValue{4, {}, 0, {}});
    options.try_emplace("WindowedMode", RegValue{4, {}, 0, {}});
    options.try_emplace("UseVRAM", RegValue{4, {}, 1, {}});
    options.try_emplace("AssistedVsync", RegValue{4, {}, 0, {}});
    options.try_emplace("FrontendPaletteFix", RegValue{4, {}, 15, {}});
    options.try_emplace("SlowFrontendWorkaround", RegValue{4, {}, 2, {}});
    options.try_emplace("UseHardwareCursors", RegValue{4, {}, 1, {}});
    options.try_emplace("Vsync", RegValue{4, {}, 0, {}});

    std::string path = registry_path();]=])
    string(REPLACE "${registry_reset}" "${vita_registry_defaults}" source "${source}")
    set(mmio_open_record "    mmios()[h] = MmioFile{fp, host, write || readwrite || create};")
    string(FIND "${source}" "${mmio_open_record}" mmio_open_at)
    if(mmio_open_at LESS 0)
      message(FATAL_ERROR "Vita MMIO stream open marker missing")
    endif()
    string(REPLACE "${mmio_open_record}"
      "    if (!write && !readwrite && !create)\n        vita_configure_mmio_buffer(fp, host.c_str());\n${mmio_open_record}"
      source "${source}")
  endif()
  # Copy C++ text verbatim. CMake substitution would alter decorated guest
  # import names such as ?SendData@MLDPlay@@QAE..., even with @ONLY.
  set(generated "${config_dir}/vita_${unit}")
  set(previous "")
  if(EXISTS "${generated}")
    file(READ "${generated}" previous)
  endif()
  if(NOT "${previous}" STREQUAL "${source}")
    file(WRITE "${generated}" "${source}")
  endif()
  get_target_property(sources "${target}" SOURCES)
  list(REMOVE_ITEM sources "${unit}")
  set_property(TARGET "${target}" PROPERTY SOURCES "${sources}")
  target_sources("${target}" PRIVATE "${config_dir}/vita_${unit}")
  set_property(SOURCE "${config_dir}/vita_${unit}" TARGET_DIRECTORY "${target}"
    PROPERTY INCLUDE_DIRECTORIES "${original_dir}" "${CMAKE_CURRENT_SOURCE_DIR}")
endfunction()

vita_probe_shims(recomp_dx "${POP_ROOT}/dx/ddraw.cpp" SCOPES
  "void Surface_Blt(X86 *c)|blit"
  "void Surface_BltFast(X86 *c)|blit"
  "void Surface_Lock(X86 *c)|lock"
  "void Surface_Unlock(X86 *c)|unlock"
  "bool lock_shadow_record(ComObj *s, const int32_t *unlock_rect, uint32_t unlock_ptr)|surface_diff"
  "void baseline_resync(const ComObj *s)|surface_baseline"
  "void Surface_Flip(X86 *c)|flip"
  "void host_frame_release(HostFrameHandle f)|recorder"
  "void ddraw_frame_pump(X86 *)|probe_timer_display")
vita_probe_shims(recomp_dx "${POP_ROOT}/dx/dx.cpp" SCOPES
  "static void file_audio_frame_pump(X86 *c)|probe_timer_file_audio")
vita_probe_shims(recomp_dx "${POP_ROOT}/dx/dsound.cpp" SCOPES
  "void Buffer_GetCurrentPosition(X86 *c)|probe_dsound_stream"
  "void Buffer_Lock(X86 *c)|probe_dsound_stream"
  "void Buffer_Unlock(X86 *c)|probe_dsound_stream")
vita_probe_shims(recomp_dx "${POP_ROOT}/dx/qmixer.cpp" SCOPES
  "void qmixer_frame_pump(X86 *c)|probe_timer_mixer")
vita_probe_shims(recomp_runtime "${POP_ROOT}/runtime/kernel32.cpp" SCOPES
  "void k_Sleep(X86 *c)|sleep"
  "void k_SleepEx(X86 *c)|sleep"
  "void k_WaitForSingleObject(X86 *c)|wait"
  "void k_WaitForMultipleObjects(X86 *c)|wait"
  "void sched_wait_locked(size_t me, double until, double max_slice)|scheduler"
  "int64_t file_read_on(const HObj *o, uint8_t *dst, uint32_t n)|file_read")
vita_probe_shims(recomp_runtime "${POP_ROOT}/runtime/kernel32_wide.cpp")
vita_probe_shims(recomp_runtime "${POP_ROOT}/runtime/user32.cpp" SCOPES
  "void peek_message(X86 *c)|probe_peek"
  "void dispatch_message(X86 *c)|probe_dispatch")
set_property(SOURCE "${config_dir}/vita_user32.cpp" TARGET_DIRECTORY recomp_runtime
  APPEND PROPERTY COMPILE_OPTIONS -include cstring)
vita_probe_shims(recomp_runtime "${POP_ROOT}/runtime/user32_vcl.cpp" SCOPES
  "void pump_mouse_input(X86 *c)|probe_input"
  "void pump_window_timers()|probe_window_timers")
vita_probe_shims(recomp_runtime "${POP_ROOT}/runtime/misc.cpp" SCOPES
  "void host_pump_timers(X86 *c)|probe_host_timers"
  "void mm_fire_due(X86 *c, bool worker, uint32_t generation)|probe_timer_winmm"
  "void m_mmioRead(X86 *c)|probe_mmio_read"
  "void m_mmioSeek(X86 *c)|probe_mmio_seek")
vita_probe_shims(recomp_runtime "${POP_ROOT}/runtime/gdi32.cpp" SCOPES
  "void gdi_present_windows(bool refresh)|probe_gdi")
file(GLOB wa_compat CONFIGURE_DEPENDS "${RECOMP_GAME_DIR}/native/compat/*.cpp")
# This target uses an unpacked GOG installation as a read-only data source.
target_sources(recomp_runtime PRIVATE ${wa_compat} "${POP_ROOT}/mods/overlay.cpp"
  "${RECOMP_GAME_DIR}/native/wa_coro.cpp")

add_executable(wa-vita-startup.elf startup.cpp)
target_include_directories(wa-vita-startup.elf PRIVATE "${POP_ROOT}")
target_link_libraries(wa-vita-startup.elf PRIVATE recomp_platform recomp_runtime SceAppMgr_stub)
target_link_options(wa-vita-startup.elf PRIVATE -Wl,--gc-sections "LINKER:--wrap=host_audio_set_volume")
pop_link_gen(wa-vita-startup.elf)
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")
# Keep the shared mixer unchanged in the kit. Only the Vita build may
# reuse Lanczos coefficients when the performance option is enabled.
set(mixer_dir "${POP_ROOT}/host/audio")
set(mixer_original "${mixer_dir}/mixer.cpp")
set(mixer_generator "${CMAKE_CURRENT_SOURCE_DIR}/specialize_audio_mixer.py")
set(mixer_vita "${config_dir}/vita_mixer.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${mixer_original}" "${mixer_generator}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${mixer_generator}" "${mixer_original}" "${mixer_vita}"
  COMMAND_ERROR_IS_FATAL ANY)
set_source_files_properties("${mixer_vita}" PROPERTIES COMPILE_OPTIONS "-iquote${mixer_dir}")
target_sources(wa-vita-startup.elf PRIVATE present.cpp present_gxm.cpp audio_sink.cpp hang_watch.cpp controls.cpp menu_keyboard.cpp performance.cpp perf_log_export.cpp replay_probe.cpp
  "${POP_ROOT}/host/input.cpp" "${mixer_vita}"
  "${POP_ROOT}/host/audio_math.cpp" "${POP_ROOT}/host/audio_capture.cpp")
target_link_libraries(wa-vita-startup.elf PRIVATE recomp_dx SceDisplay_stub SceAudio_stub SceCtrl_stub ScePower_stub SceTouch_stub SceGxm_stub)
# vita-elf-create appends the SCE module records to the executable segment.
# Reserve a page before the first writable section for those records.
set(vita_segment_gap "${config_dir}/vita_segment_gap.ld")
file(CONFIGURE OUTPUT "${vita_segment_gap}"
  CONTENT "SECTIONS { . = ALIGN(0x1000) + 0x1000; } INSERT BEFORE .init_array;
")
target_link_options(wa-vita-startup.elf PRIVATE "LINKER:-T,${vita_segment_gap}")
set_property(TARGET wa-vita-startup.elf APPEND PROPERTY LINK_DEPENDS "${vita_segment_gap}")

vita_create_self(eboot.bin wa-vita-startup.elf)
set(shader_license "generated/LICENSE.libvita2d")
configure_file(gxm_shaders/LICENSE.libvita2d "${CMAKE_CURRENT_BINARY_DIR}/${shader_license}" COPYONLY)
# Relative paths avoid the VitaSDK packager splitting a workspace path on spaces.
set(VITA_PACK_VPK_FLAGS "" CACHE STRING "vita-pack-vpk flags")
string(FIND " ${VITA_PACK_VPK_FLAGS} " " -a ${shader_license}=LICENSE.libvita2d " shader_license_flag)
if(shader_license_flag EQUAL -1)
  string(APPEND VITA_PACK_VPK_FLAGS " -a ${shader_license}=LICENSE.libvita2d")
endif()

if(POP_TRANSLATE STREQUAL "STUB")
  target_compile_definitions(wa-vita-startup.elf PRIVATE WA_VITA_STUB)
  vita_create_vpk(wa-vita-startup.vpk WAVT00004 eboot.bin VERSION "00.01" NAME "WA Vita Startup")
else()
  include(livearea/Package.cmake)
  wa_create_livearea_vpk(wa-vita-startup.vpk eboot.bin)
endif()

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/wa-vita-startup.vpk.out"
  APPEND DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${shader_license}")
