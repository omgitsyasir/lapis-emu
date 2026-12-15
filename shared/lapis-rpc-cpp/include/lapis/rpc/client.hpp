// The Lapis IPC client a game emulator holds. See README.md for the threading
// and lifetime rules.
#ifndef LAPIS_RPC_CLIENT_HPP
#define LAPIS_RPC_CLIENT_HPP

#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "lapis/rpc/types.hpp"

namespace lapis::rpc {

namespace detail {
struct Shared;
}

// Every call is safe from any thread, never throws and never does IO on the
// caller's thread. Do not construct, start, stop or destroy a Client from
// DllMain or a static destructor.
class Client {
public:
    // Opens no handle and starts no thread.
    explicit Client(Config config = Config::from_environment(), Options options = {}) noexcept;
    ~Client();  // calls stop()

    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // Starts the I/O thread. False when disabled, already stopped, or the
    // thread or its event could not be created.
    bool start() noexcept;
    // Sends what it can for a short while and ends the thread. Idempotent and
    // bounded in time.
    void stop() noexcept;

    State state() const noexcept;
    // The engine's id for this game, empty until the first handshake.
    std::string game_id() const noexcept;

    // True when the message is accepted for delivery, which is not yet
    // delivered. False when disabled, stopped or the input is invalid. Calls
    // made before start() are queued.
    bool user_identity(const UserIdentity& identity) noexcept;
    bool achievement_unlocked(const Achievement& achievement) noexcept;
    bool rich_presence(const RichPresence& presence) noexcept;
    // Coalesced per platform: the latest value per name, at most one send per
    // stats_interval, at most 100 entries a call.
    bool stats_updated(const Stats& stats) noexcept;
    bool save_flush(std::string_view platform) noexcept;
    // Also false unless currently connected: a suspend is never sent late.
    bool suspend_request(std::string_view platform) noexcept;

    // Takes the oldest notification, if there is one. Call from your own loop.
    bool poll_notification(Notification& out) noexcept;

    Diagnostics diagnostics() const noexcept;

private:
    std::shared_ptr<detail::Shared> shared_;  // null when disabled
    std::thread worker_;                      // guarded by Shared::lifecycle
};

}  // namespace lapis::rpc

#endif
