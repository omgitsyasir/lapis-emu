// What a Client and its I/O thread share, and the thread itself.
#ifndef LAPIS_RPC_SESSION_HPP
#define LAPIS_RPC_SESSION_HPP

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include "lapis/rpc/types.hpp"
#include "outbox.hpp"
#include "transport.hpp"

namespace lapis::rpc::detail {

struct Shared {
    Shared(Config engine, const Options& limits)
        : config(std::move(engine)),
          options(limits),
          outbox(limits.max_pending, limits.presence_interval, limits.stats_interval) {}

    const Config config;
    const Options options;
    Waker waker;
    std::mutex lifecycle;  // one start() or stop() at a time

    std::mutex mutex;  // guards everything below
    std::condition_variable exited_signal;
    Outbox outbox;
    std::deque<Notification> notifications;
    State state = State::Connecting;
    std::string game_id;
    std::string last_error_code;
    std::uint64_t sent = 0;
    std::uint64_t rejected = 0;  // given up on, apart from what the outbox counts
    Clock::time_point flush_deadline{};
    bool started = false;
    bool stopping = false;
    bool exited = false;
};

// The I/O thread. Calls no host code and lets no exception out.
void run_session(std::shared_ptr<Shared> shared) noexcept;

}  // namespace lapis::rpc::detail

#endif
