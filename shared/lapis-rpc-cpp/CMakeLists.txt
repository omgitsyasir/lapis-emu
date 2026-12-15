cmake_minimum_required(VERSION 3.20)
project(lapis_rpc VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(LAPIS_RPC_TOP_LEVEL ON)
else()
    set(LAPIS_RPC_TOP_LEVEL OFF)
endif()

option(LAPIS_RPC_BUILD_TESTS "Build the lapis_rpc tests and probe" ${LAPIS_RPC_TOP_LEVEL})
# GBE links the runtime statically, so its parts must too.
option(LAPIS_RPC_STATIC_RUNTIME "Use the static MSVC runtime (/MT)" ON)

if(MSVC AND LAPIS_RPC_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

find_package(Threads REQUIRED)

add_library(lapis_rpc STATIC
    src/client.cpp
    src/codec.cpp
    src/config.cpp
    src/outbox.cpp
    src/sanitize.cpp
    src/session.cpp
    src/stats_batch.cpp
    src/transport_posix.cpp
    src/transport_windows.cpp)
add_library(lapis::rpc ALIAS lapis_rpc)

target_compile_features(lapis_rpc PUBLIC cxx_std_17)
target_include_directories(lapis_rpc PUBLIC include PRIVATE src)
target_include_directories(lapis_rpc SYSTEM PRIVATE third_party)
target_link_libraries(lapis_rpc PUBLIC Threads::Threads)
set_target_properties(lapis_rpc PROPERTIES
    CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)

function(lapis_rpc_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

lapis_rpc_warnings(lapis_rpc)

if(LAPIS_RPC_BUILD_TESTS)
    enable_testing()

    function(lapis_rpc_test name)
        add_executable(${name} tests/${name}.cpp ${ARGN})
        target_link_libraries(${name} PRIVATE lapis::rpc)
        # Tests reach into the library's internals.
        target_include_directories(${name} PRIVATE src tests)
        target_include_directories(${name} SYSTEM PRIVATE third_party)
        set_target_properties(${name} PROPERTIES CXX_EXTENSIONS OFF)
        lapis_rpc_warnings(${name})
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    endfunction()

    set(LAPIS_RPC_MOCK_SERVER tests/mock_server_posix.cpp tests/mock_server_windows.cpp)

    lapis_rpc_test(test_sanitize)
    lapis_rpc_test(test_codec)
    lapis_rpc_test(test_line_buffer)
    lapis_rpc_test(test_outbox)
    lapis_rpc_test(test_outbox_stats)
    lapis_rpc_test(test_client ${LAPIS_RPC_MOCK_SERVER})
    lapis_rpc_test(test_client_resilience ${LAPIS_RPC_MOCK_SERVER})
    lapis_rpc_test(test_client_stats ${LAPIS_RPC_MOCK_SERVER})
    lapis_rpc_test(test_fixtures ${LAPIS_RPC_MOCK_SERVER})
    target_compile_definitions(test_fixtures PRIVATE
        "LAPIS_RPC_FIXTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures\"")

    add_executable(lapis_rpc_probe examples/lapis_rpc_probe.cpp)
    target_link_libraries(lapis_rpc_probe PRIVATE lapis::rpc)
    set_target_properties(lapis_rpc_probe PROPERTIES CXX_EXTENSIONS OFF)
    lapis_rpc_warnings(lapis_rpc_probe)
endif()
