// What the client tests share: short timeouts and the engine's side of a talk.
#ifndef LAPIS_RPC_CLIENT_HARNESS_HPP
#define LAPIS_RPC_CLIENT_HARNESS_HPP

#include <chrono>
#include <string>
#include <thread>

#include "lapis/rpc/client.hpp"
#include "mock_server.hpp"
#include "nlohmann/json.hpp"
#include "test_framework.hpp"

namespace harness {

using Json = nlohmann::json;
using std::chrono::milliseconds;

inline const std::string kToken =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
inline const std::string kGameId = "6f1c2f0e-8a57-4a1c-9b55-0d8f4a2b7c11";

// Short, but with room to spare on a busy machine.
inline lapis::rpc::Options quick() {
    lapis::rpc::Options options;
    options.hello_timeout = milliseconds(3000);
    options.response_timeout = milliseconds(3000);
    options.write_timeout = milliseconds(2000);
    options.backoff_min = milliseconds(20);
    options.backoff_max = milliseconds(200);
    options.rate_limit_pause = milliseconds(200);
    options.presence_interval = milliseconds(200);
    options.stats_interval = milliseconds(200);
    options.stop_flush = milliseconds(200);
    options.stop_wait = milliseconds(3000);
    return options;
}

inline lapis::rpc::Config config_for(const mock::Server& server) {
    return lapis::rpc::Config{server.endpoint(), kToken};
}

template <class Predicate>
bool eventually(Predicate predicate, milliseconds timeout = milliseconds(5000)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(milliseconds(5));
    }
    return true;
}

template <class Work>
milliseconds time_of(Work work) {
    const auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration_cast<milliseconds>(std::chrono::steady_clock::now() - start);
}

// The next request, or null when none comes in time.
inline Json next(mock::Server& server, milliseconds timeout = milliseconds(5000)) {
    const auto line = server.read_line(timeout);
    return line ? Json::parse(*line, nullptr, false) : Json();
}

inline void answer(mock::Server& server, const Json& request, const Json& result = Json::object()) {
    server.send(Json{{"jsonrpc", "2.0"}, {"id", request.at("id")}, {"result", result}}.dump());
}

inline void refuse(mock::Server& server, const Json& request, const std::string& code) {
    const Json error = {{"code", -32000}, {"message", code}, {"data", {{"code", code}}}};
    server.send(Json{{"jsonrpc", "2.0"}, {"id", request.at("id")}, {"error", error}}.dump());
}

inline Json hello_result() {
    return Json{{"protocolVersion", 1}, {"gameId", kGameId}};
}

// Takes a client and answers its hello.
inline void greet(mock::Server& server) {
    REQUIRE(server.accept());
    const Json hello = next(server);
    REQUIRE(hello.is_object() && hello.value("method", "") == "hello");
    answer(server, hello, hello_result());
}

inline bool connected(const lapis::rpc::Client& client) {
    return eventually([&] { return client.state() == lapis::rpc::State::Connected; });
}

inline lapis::rpc::Achievement unlock(const std::string& name) {
    return lapis::rpc::Achievement{"steam", name, std::nullopt, std::nullopt};
}

}  // namespace harness

#endif
