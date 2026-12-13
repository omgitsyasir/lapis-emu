// What waits to be sent: one entry per thing worth saying, newest content wins.
// No IO and no clock of its own. Not thread-safe.
#ifndef LAPIS_RPC_OUTBOX_HPP
#define LAPIS_RPC_OUTBOX_HPP

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <string>

#include "codec.hpp"

namespace lapis::rpc::detail {

using Clock = std::chrono::steady_clock;

class Outbox {
public:
    Outbox(std::size_t max_pending, std::chrono::milliseconds presence_interval);

    // A message from the game.
    void push(Message message);

    // The next one to send, if any may be sent at `now`: identity first, then
    // suspend, then the oldest. `flushing` ignores presence pacing and discards
    // suspends.
    std::optional<Message> take(Clock::time_point now, bool flushing = false);

    // When take() will next have something, if a paced presence is what waits.
    std::optional<Clock::time_point> next_eligible() const;

    // Puts back a taken message that was not carried out. A newer one with the
    // same key wins. A suspend is discarded.
    void requeue(Message message);

    // For a new connection: the latest identity and presence of each platform.
    void replay();

    // Discards suspends, which are never sent late.
    void disconnected();

    std::size_t size() const { return queue_.size(); }
    bool empty() const { return queue_.empty(); }
    std::uint64_t dropped() const { return dropped_; }
    void clear();  // counts what is left as dropped

private:
    struct Entry {
        std::string key;
        Message message;
    };
    struct Platform {
        std::optional<UserIdentity> identity;
        std::optional<RichPresence> presence;
        std::optional<Clock::time_point> presence_sent;
    };
    using Queue = std::list<Entry>;

    Platform* platform(const std::string& name);  // null when too many
    void insert(Queue::iterator position, std::string key, Message message);
    Queue::iterator erase(Queue::iterator position);
    void discard_suspends();
    bool paced(const Message& message, Clock::time_point now) const;

    const std::size_t max_pending_;
    const std::chrono::milliseconds presence_interval_;
    Queue queue_;
    std::map<std::string, Queue::iterator> index_;
    std::map<std::string, Platform> platforms_;
    std::uint64_t dropped_ = 0;
};

}  // namespace lapis::rpc::detail

#endif
