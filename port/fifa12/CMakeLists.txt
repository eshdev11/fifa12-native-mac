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
enable_testing()
add_subdirectory("${SWARC_DIR}" swarc)

# generated/ is filled by tools/lift.sh from the user's own game files.
recomp_add_lifted(fifa12_lifted "${CMAKE_CURRENT_SOURCE_DIR}/generated")

if(TARGET fifa12_lifted)
  add_executable(fifa12 src/main.cpp $<TARGET_OBJECTS:fifa12_lifted>)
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
