// The messages of protocol v1: request lines out, what a line from the engine is.
#ifndef LAPIS_RPC_CODEC_HPP
#define LAPIS_RPC_CODEC_HPP

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "lapis/rpc/types.hpp"

namespace lapis::rpc::detail {

struct SaveFlush {
    std::string platform;
};

struct Suspend {
    std::string platform;
};

// A request other than hello, already sanitized.
using Message =
    std::variant<UserIdentity, Suspend, Achievement, RichPresence, SaveFlush, Stats>;

// Both without the newline.
std::string hello_line(std::uint64_t id, std::string_view token);
std::string request_line(std::uint64_t id, const Message& message);

struct Inbound {
    enum class Kind { Result, Error, Notification, Ignore };

    Kind kind = Kind::Ignore;
    std::optional<std::uint64_t> id;  // empty in an Error means "id": null
    std::string error_code;           // data.code, else the number
    std::int64_t protocol_version = 0;
    std::string game_id;
    Notification notification;
};

// What a line from the engine is. Anything unexpected is Ignore.
Inbound parse_line(std::string_view line);

}  // namespace lapis::rpc::detail

#endif
