# Dev-only tests of the Win32 platform; nothing here ships.

# win32_text_test: UTF-8 <-> UTF-16 conversion (win32/win32.h);
# portable.
add_executable(win32_text_test win32_text_test.cpp)
target_include_directories(win32_text_test PRIVATE ${RECOMP_ROOT}/src ../src)
target_compile_features(win32_text_test PRIVATE cxx_std_20)
add_test(NAME win32_text COMMAND win32_text_test)

# pe_test: the PE loader's bounds checks and the x64 unwinder's epilog
# decoding (recomp_pe); portable.
add_executable(pe_test pe_test.cpp)
target_link_libraries(pe_test PRIVATE recomp_pe)
add_test(NAME pe COMMAND pe_test)

if(APPLE AND TARGET recomp_d3d9)
  add_executable(d3d9_readback_test d3d9_readback_test.cpp)
  target_link_libraries(d3d9_readback_test PRIVATE recomp_d3d9)
  add_test(NAME d3d9_readback COMMAND d3d9_readback_test)
  set_tests_properties(d3d9_readback PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(TARGET recomp_win32)
  add_executable(offline_winsock_test offline_winsock_test.cpp)
  target_link_libraries(offline_winsock_test PRIVATE recomp_win32)
  add_test(NAME offline_winsock COMMAND offline_winsock_test)
endif()
