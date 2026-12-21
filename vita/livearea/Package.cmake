set(WA_VITA_APP_VERSION "02.73" CACHE STRING "Worms Armageddon Vita VPK APP_VER")

function(wa_create_livearea_vpk target self)
  # The SDK macro initializes this cache entry from the value it receives.
  # Keep generated file arguments local so they are added once per configure.
  set(VITA_PACK_VPK_FLAGS "" CACHE STRING "vita-pack-vpk flags")
  set(livearea_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(art_paths
    icon0.png
    pic0.png
    livearea/contents/bg0.png
    livearea/contents/startup.png
    livearea/contents/template.xml)
  foreach(path IN LISTS art_paths)
    set(source "${livearea_dir}/art/${path}")
    if(path STREQUAL "livearea/contents/template.xml")
      set(source "${livearea_dir}/template.xml")
    endif()
    set(staged "generated/sce_sys/${path}")
    if(path STREQUAL "livearea/contents/bg0.png")
      set(stamp "${livearea_dir}/stamp_build.py")
      set(destination "${CMAKE_CURRENT_BINARY_DIR}/${staged}")
      add_custom_command(OUTPUT "${destination}"
        COMMAND "${Python3_EXECUTABLE}" "${stamp}" "${source}" "${destination}" "${WA_VITA_APP_VERSION}"
        DEPENDS "${source}" "${stamp}"
        VERBATIM)
    else()
      configure_file("${source}" "${CMAKE_CURRENT_BINARY_DIR}/${staged}" COPYONLY)
    endif()
    list(APPEND art_dependencies "${CMAKE_CURRENT_BINARY_DIR}/${staged}")
    # VitaSDK splits FILE operands on spaces. Use paths relative to the packager's build directory.
    string(APPEND VITA_PACK_VPK_FLAGS " -a ${staged}=sce_sys/${path}")
  endforeach()

  vita_create_vpk(${target} WAVT00005 ${self} VERSION "${WA_VITA_APP_VERSION}" NAME "Worms Armageddon")
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${target}.out" APPEND DEPENDS ${art_dependencies})
endfunction()
