# Tests of lapis-emu-steam that need none of its third-party dependencies: the
# bridge, the extension manifest, and emu_smoke, which drives a built library.
cmake_minimum_required(VERSION 3.20)
project(lapis_emu_tests LANGUAGES CXX)

set(rpc ${CMAKE_CURRENT_SOURCE_DIR}/../../shared/lapis-rpc-cpp)
set(bridge ${CMAKE_CURRENT_SOURCE_DIR}/../lapis_bridge)

# The emulator links the runtime statically, so its parts are tested that way.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_subdirectory(${rpc} lapis_rpc)
enable_testing()

set(mock_server ${rpc}/tests/mock_server_posix.cpp ${rpc}/tests/mock_server_windows.cpp)

function(lapis_emu_test name)
    add_executable(${name} ${name}.cpp ${ARGN})
    target_include_directories(${name} PRIVATE ${rpc}/tests ${bridge})
    target_include_directories(${name} SYSTEM PRIVATE ${rpc}/third_party)
    target_link_libraries(${name} PRIVATE lapis::rpc ${CMAKE_DL_LIBS})
    set_target_properties(${name} PROPERTIES CXX_EXTENSIONS OFF)
    lapis_rpc_warnings(${name})
endfunction()

lapis_emu_test(test_bridge ${bridge}/lapis_bridge.cpp ${bridge}/lapis_platform.cpp ${mock_server})
lapis_emu_test(test_bridge_stats ${bridge}/lapis_bridge.cpp ${bridge}/lapis_platform.cpp ${mock_server})
lapis_emu_test(test_manifest)
target_compile_definitions(test_manifest PRIVATE "LAPIS_EMU_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/..\"")
# Not a ctest test: it needs a built library. See run.sh and scripts/verify.ps1.
lapis_emu_test(emu_smoke ${mock_server})

add_test(NAME test_bridge COMMAND test_bridge)
add_test(NAME test_bridge_stats COMMAND test_bridge_stats)
add_test(NAME test_manifest COMMAND test_manifest)
set_tests_properties(test_bridge test_bridge_stats test_manifest PROPERTIES TIMEOUT 120)
