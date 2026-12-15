// Brings what a game hands over within the protocol's bounds, or refuses it.
#ifndef LAPIS_RPC_SANITIZE_HPP
#define LAPIS_RPC_SANITIZE_HPP

#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>

#include "lapis/rpc/types.hpp"

namespace lapis::rpc::detail {

constexpr std::size_t kMaxText = 256;
constexpr std::size_t kMaxFields = 20;
constexpr std::size_t kMaxFieldKey = 64;
constexpr std::size_t kMaxAppId = 64;

// Lower-cases `platform`; false unless it is then 1..32 of a-z, 0-9 and '-'.
bool normalize_platform(std::string& platform);

bool valid_store_id(std::string_view id);

// 1..64 of A-Z, a-z, 0-9, '-', '_' and '.'.
bool valid_app_id(std::string_view id);

// `text` with each byte that is not part of valid UTF-8 replaced by U+FFFD.
std::string to_utf8(std::string_view text);

// At most `max` bytes of `text` as UTF-8, never splitting a code point.
std::string truncate_utf8(std::string_view text, std::size_t max);

// An error code as it may be kept: `code` if it is a short plain word without
// the token in it, else "unknown".
std::string safe_code(std::string_view code, std::string_view token);

// "YYYY-MM-DDTHH:MM:SSZ", or empty for a time that can't be written that way.
std::string format_rfc3339(std::chrono::system_clock::time_point time);

// Each changes its argument to what may be sent, or returns false. An invalid
// app_id is cleared (left out), never a reason to refuse the identity.
bool sanitize(UserIdentity& identity);
bool sanitize(Achievement& achievement, std::chrono::system_clock::time_point now);
bool sanitize(RichPresence& presence);
// Drops entries the engine would refuse; false when none is left.
bool sanitize(Stats& stats);

}  // namespace lapis::rpc::detail

#endif
