// The errors the prepare program answers with. Every `emulator.*` data code lives here, so
// scripts/docs_check.py finds them all; docs/reference/prepare.md documents each one.
#ifndef LAPIS_PREPARE_ERRORS_HPP
#define LAPIS_PREPARE_ERRORS_HPP

#include <functional>
#include <string>
#include <utility>

namespace lapis_prepare {

// One stderr line, without the program's prefix or the newline.
using Log = std::function<void(const std::string &)>;

struct PrepareError {
    int rpc_code;
    std::string code;  // data.code: lowercase, ^[a-z0-9][a-z0-9._-]{0,63}$
    std::string message;
    bool retryable;
};

inline constexpr int kRpcParseError = -32700;
inline constexpr int kRpcMethodNotFound = -32601;
inline constexpr int kRpcInvalidParams = -32602;
inline constexpr int kRpcServerError = -32000;

inline PrepareError parse_error(std::string message) {
    return {kRpcParseError, "emulator.parse_error", std::move(message), false};
}

inline PrepareError unknown_method(std::string message) {
    return {kRpcMethodNotFound, "emulator.unknown_method", std::move(message), false};
}

inline PrepareError invalid_params(std::string message) {
    return {kRpcInvalidParams, "emulator.invalid_params", std::move(message), false};
}

inline PrepareError invalid_app_id(std::string message) {
    return {kRpcServerError, "emulator.invalid_app_id", std::move(message), false};
}

inline PrepareError unsafe_path(std::string message) {
    return {kRpcServerError, "emulator.unsafe_path", std::move(message), false};
}

inline PrepareError write_failed(std::string message) {
    return {kRpcServerError, "emulator.write_failed", std::move(message), true};
}

inline PrepareError result_too_large(std::string message) {
    return {kRpcServerError, "emulator.result_too_large", std::move(message), false};
}

}  // namespace lapis_prepare

#endif
