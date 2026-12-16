# lapis-emu-prepare: the program lapis-core runs with the overlay `prepare` sidecar call before
# each launch. It writes the emulator's steam_settings/ into the staging folder it is given.
# Standard library and the vendored nlohmann json only; it never links lapis_rpc.
cmake_minimum_required(VERSION 3.20)
project(lapis_emu_prepare VERSION 0.3.0 LANGUAGES CXX)

option(LAPIS_PREPARE_BUILD_TESTS "Build and register the tests of the prepare program" ON)
# Static C++ runtime so the program runs on any host without a redistributable.
option(LAPIS_PREPARE_STATIC_RUNTIME "Link the C++ runtime statically" ON)

if(MSVC AND LAPIS_PREPARE_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(rpc ${CMAKE_CURRENT_SOURCE_DIR}/../../shared/lapis-rpc-cpp)

function(lapis_prepare_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Werror)
    endif()
endfunction()

add_library(lapis_emu_prepare_core STATIC
    src/language.cpp
    src/paths.cpp
    src/prepare.cpp
    src/request.cpp
    src/rpc.cpp
    src/stage.cpp
    src/steam_settings.cpp)
target_compile_features(lapis_emu_prepare_core PUBLIC cxx_std_17)
# Every target is exactly C++17: the code relies on u8path()/u8string() taking and giving std::string.
target_include_directories(lapis_emu_prepare_core PUBLIC src)
target_include_directories(lapis_emu_prepare_core SYSTEM PUBLIC ${rpc}/third_party)
set_target_properties(lapis_emu_prepare_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON
                      CXX_EXTENSIONS OFF)
lapis_prepare_warnings(lapis_emu_prepare_core)

add_executable(lapis-emu-prepare src/main.cpp)
target_link_libraries(lapis-emu-prepare PRIVATE lapis_emu_prepare_core)
set_target_properties(lapis-emu-prepare PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON
                      CXX_EXTENSIONS OFF)
lapis_prepare_warnings(lapis-emu-prepare)
if(NOT MSVC AND LAPIS_PREPARE_STATIC_RUNTIME)
    target_link_options(lapis-emu-prepare PRIVATE -static-libstdc++ -static-libgcc)
endif()

if(LAPIS_PREPARE_BUILD_TESTS)
    enable_testing()
    set(fixtures "${rpc}/tests/fixtures/sidecar/prepare")

    function(lapis_prepare_test name)
        add_executable(${name} tests/${name}.cpp)
        target_include_directories(${name} PRIVATE ${rpc}/tests tests)
        target_link_libraries(${name} PRIVATE lapis_emu_prepare_core)
        set_target_properties(${name} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON
                              CXX_EXTENSIONS OFF)
        lapis_prepare_warnings(${name})
        target_compile_definitions(${name} PRIVATE "LAPIS_PREPARE_FIXTURES_DIR=\"${fixtures}\"")
    endfunction()

    foreach(name test_steam_settings test_language test_paths test_request test_stage
                 test_stage_icons)
        lapis_prepare_test(${name})
        add_test(NAME ${name} COMMAND ${name})
    endforeach()

    lapis_prepare_test(test_end_to_end)
    add_dependencies(test_end_to_end lapis-emu-prepare)
    add_test(NAME test_end_to_end COMMAND test_end_to_end $<TARGET_FILE:lapis-emu-prepare>)

    set_tests_properties(test_steam_settings test_language test_paths test_request test_stage
                         test_stage_icons test_end_to_end PROPERTIES TIMEOUT 120)
endif()
