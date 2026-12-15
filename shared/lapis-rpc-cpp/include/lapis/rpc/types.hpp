// Public value types of the Lapis IPC client. Standard headers only.
#ifndef LAPIS_RPC_TYPES_HPP
#define LAPIS_RPC_TYPES_HPP

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <type_traits>

namespace lapis::rpc {

// Where the engine is and the secret of this run.
struct Config {
    std::string endpoint;
    std::string token;

    // Reads LAPIS_IPC_ENDPOINT and LAPIS_IPC_TOKEN. Both are empty unless both
    // are set and valid.
    static Config from_environment() noexcept;

    // A local pipe (Windows) or absolute socket path (POSIX), and a token of
    // 1..512 bytes.
    bool valid() const noexcept;
};

// Timeouts and caps. The defaults suit a game; tests shorten them.
struct Options {
    std::chrono::milliseconds hello_timeout{5000};
    std::chrono::milliseconds response_timeout{10000};
    std::chrono::milliseconds write_timeout{2000};
    std::chrono::milliseconds backoff_min{100};
    std::chrono::milliseconds backoff_max{5000};
    std::chrono::milliseconds rate_limit_pause{500};
    std::chrono::milliseconds presence_interval{1000};
    // At most one statsUpdated per platform per interval; the rest of a large
    // update waits its turn.
    std::chrono::milliseconds stats_interval{1000};
    // How long stop() may spend sending what is still queued.
    std::chrono::milliseconds stop_flush{500};
    // How long stop() waits for the I/O thread before leaving it behind.
    std::chrono::milliseconds stop_wait{750};
    std::size_t max_pending = 4096;
    std::size_t max_notifications = 256;
};

// `platform` is the store the game speaks for, such as "steam": 1..32 of a-z,
// 0-9 and '-' (upper case is lowered).

struct UserIdentity {
    std::string platform;
    std::string user_id;
    std::string account_id;    // empty = omitted
    std::string display_name;  // empty = omitted
    std::string app_id;        // empty = omitted; sent as appId only when 1..64 of A-Za-z0-9-_.
};

struct Progress {
    std::uint32_t current = 0;
    std::uint32_t max = 0;
};

struct Achievement {
    std::string platform;
    std::string api_name;
    // For an unlock, the call time when not given. Not sent with progress.
    std::optional<std::chrono::system_clock::time_point> unlocked_at;
    // Below max it is progress; at or above max it is an unlock. A max of 0 is refused.
    std::optional<Progress> progress;
};

// A full snapshot of what the player is doing, not a change to the last one.
struct RichPresence {
    std::string platform;
    std::string status;
    std::map<std::string, std::string> fields;
};

// A stat's value: an integer is sent as a JSON integer, a real as a JSON number.
struct StatValue {
    enum class Kind { Integer, Real };

    Kind kind = Kind::Integer;
    std::int64_t integer = 0;
    double real = 0;

    StatValue() noexcept = default;

    // Any integer type but bool. An unsigned value above INT64_MAX becomes a real.
    template <class T, std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>, int> = 0>
    StatValue(T value) noexcept {  // NOLINT: implicit on purpose
        if constexpr (std::is_unsigned_v<T> && sizeof(T) >= sizeof(std::int64_t)) {
            if (value > static_cast<T>(INT64_MAX)) {
                kind = Kind::Real;
                real = static_cast<double>(value);
                return;
            }
        }
        integer = static_cast<std::int64_t>(value);
    }

    template <class T, std::enable_if_t<std::is_floating_point_v<T>, int> = 0>
    StatValue(T value) noexcept  // NOLINT: implicit on purpose
        : kind(Kind::Real), real(static_cast<double>(value)) {}
};

// The latest value of each named stat, not a change to the last one. Names are
// 1..256 bytes and compared as given.
struct Stats {
    std::string platform;
    std::map<std::string, StatValue> values;
};

// What the engine tells the game. None of these is guaranteed to arrive.
struct Notification {
    enum class Type { AchievementUnlocked, Suspended, Resumed };

    Type type = Type::Resumed;
    std::string api_name;     // AchievementUnlocked only
    std::string unlocked_at;  // AchievementUnlocked only, RFC 3339
};

enum class State {
    Disabled,    // no usable Config: the client does nothing
    Connecting,  // not connected yet (also before start())
    Connected,
    Stopped,  // stop() was called, or the engine ended the run
};

// Counts and stable error codes only: never message text, payloads or the token.
struct Diagnostics {
    std::uint64_t sent = 0;     // requests the engine accepted
    std::uint64_t dropped = 0;  // messages given up on
    std::string last_error_code;
};

}  // namespace lapis::rpc

#endif
