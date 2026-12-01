cmake_minimum_required(VERSION 3.25)
project(fifa12_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_LINK_DEPENDS_NO_SHARED ON)  # no relink when only a library changes

# Our fork of x86recomp (static-import DLL support for msvcr90/msvcp90).
set(SWARC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../x86recomp" CACHE PATH "x86recomp source tree")
# ThinLTO of the lifted code (as the GTA IV port; measured there 58-69 -> 71-83 fps).
set(RECOMP_LTO ON CACHE BOOL "ThinLTO of lifted code")
# apple-m1: runs on every Apple Silicon Mac (shared with friends on M1 Max).
set(RECOMP_HOST_CPU "apple-m1" CACHE STRING "-mcpu for lifted code" FORCE)
# SDL_GPU has no depth/stencil resolve attachment. Build a project-local
# SDL with a narrow Metal encoder extension on the same GPU command buffer.
if(APPLE)
  include(FetchContent)
  find_package(Git REQUIRED)
  FetchContent_Declare(sdl3
    URL https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-3.4.20
    URL_HASH SHA256=5cb56d4223a41283f3c2baf6f1263fba171692409ae405a50417a7c8e7e28deb
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PATCH_COMMAND "${GIT_EXECUTABLE}" apply -- "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sdl-metal-depth-resolve.patch")
  FetchContent_MakeAvailable(sdl3)
  # Use the same driver with a small native resource bridge for the dev renderer.
  foreach(target SDL3-shared SDL3-static)
    if(TARGET ${target})
      set_source_files_properties("${sdl3_SOURCE_DIR}/src/gpu/metal/SDL_gpu_metal.m"
        TARGET_DIRECTORY ${target} PROPERTIES HEADER_FILE_ONLY TRUE)
      set(interop "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sdl_metal_interop.m")
      target_sources(${target} PRIVATE "${interop}")
      set_source_files_properties("${interop}" TARGET_DIRECTORY ${target}
        PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    endif()
  endforeach()
  set(RECOMP_SDL_METAL_DEPTH_RESOLVE ON)
endif()
enable_testing()
add_subdirectory("${SWARC_DIR}" swarc)

# The regression oracle is the developer's own PC executable.
set(fifa_exe "${CMAKE_CURRENT_SOURCE_DIR}/../../game/FIFA 12/Game/fifa.exe")
if(TARGET recomp_lift AND EXISTS "${fifa_exe}")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(switch_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/jump_tables.py")
  set(switch_check "${Python3_EXECUTABLE}" "${switch_test}" --lifter "$<TARGET_FILE:recomp_lift>"
                   --compiler "${CMAKE_CXX_COMPILER}")
  add_test(NAME fifa_jump_tables COMMAND ${switch_check})
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/table.cpp")
    add_test(NAME fifa_switch_audit COMMAND "${Python3_EXECUTABLE}" "${switch_test}"
             --audit "${CMAKE_CURRENT_SOURCE_DIR}/generated")
  endif()
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/jump_tables.passed"
    COMMAND ${switch_check}
    COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/jump_tables.passed"
    DEPENDS recomp_lift "${switch_test}" "${fifa_exe}" manifest/fifa.manifest
            symbols/fifa/functions.tsv symbols/fifa/jumptables.tsv symbols/fifa/exports.tsv
            "${SWARC_DIR}/src/x86/lifted.h" "${SWARC_DIR}/src/x86/ctx.h"
    VERBATIM)
  add_custom_target(check_fifa_switches DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/jump_tables.passed")
endif()

# generated/ is filled by tools/lift.sh from the user's own game files.
recomp_add_lifted(fifa12_lifted "${CMAKE_CURRENT_SOURCE_DIR}/generated")

if(TARGET fifa12_lifted)
  add_executable(fifa12 src/main.cpp $<TARGET_OBJECTS:fifa12_lifted>)
  if(TARGET check_fifa_switches)
    add_dependencies(fifa12 check_fifa_switches)
  endif()
  target_include_directories(fifa12 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/generated")
  target_link_libraries(fifa12 PRIVATE
    recomp_win32 recomp_d3d9 recomp_dsound recomp_dinput8 recomp_xinput
    recomp_dbghelp recomp_gfx
    recomp_d3d7)  # DirectDraw: FIFA asks it for the video memory
  set_target_properties(fifa12 PROPERTIES ENABLE_EXPORTS ON)  # names in fault backtraces
  if(RECOMP_LTO)
    target_link_options(fifa12 PRIVATE -flto=thin
                        "LINKER:-cache_path_lto,${CMAKE_BINARY_DIR}/lto-cache")
  endif()
else()
  message(STATUS "fifa12: no lifted code in generated/ yet; run tools/lift.sh first")
endif()
