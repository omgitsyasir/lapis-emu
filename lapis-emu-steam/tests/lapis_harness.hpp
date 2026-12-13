// What the bridge tests and the smoke test share, on top of the client tests'
// mock engine.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>

#include "client_harness.hpp"

namespace harness {

// An empty value removes the variable. Libraries loaded later see it too.
inline void set_variable(const char *name, const std::string &value)
{
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

inline void set_lapis(const std::string &endpoint, const std::string &token)
{
    set_variable("LAPIS_IPC_ENDPOINT", endpoint);
    set_variable("LAPIS_IPC_TOKEN", token);
}

// Takes the next request, which has to be `method` and must not hold the token,
// answers it and returns its params.
inline Json request(mock::Server &server, const std::string &method)
{
    const auto line = server.read_line(std::chrono::seconds(10));
    REQUIRE(line.has_value());
    CHECK(line->find(kToken) == std::string::npos);
    const Json got = Json::parse(*line, nullptr, false);
    REQUIRE(got.is_object());
    if (got.value("method", "") != method) {
        std::printf("  expected %s, got %s\n", method.c_str(), line->c_str());
        REQUIRE(!"the expected method");
    }
    answer(server, got);
    return got.value("params", Json::object());
}

}  // namespace harness
