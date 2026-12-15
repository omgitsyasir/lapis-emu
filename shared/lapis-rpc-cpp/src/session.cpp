// The I/O thread: connect, say hello, then one request at a time until the
// connection ends, and again.
#include "session.hpp"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "codec.hpp"
#include "line_buffer.hpp"
#include "sanitize.hpp"

namespace lapis::rpc::detail {
namespace {

using std::chrono::milliseconds;

constexpr std::int64_t kProtocolVersion = 1;
constexpr milliseconds kIdle = std::chrono::hours(1);
// Reads allowed after an answer is overdue, for a server that only talks.
constexpr int kMaxLateReads = 256;

enum class Next { Stay, Reconnect, Finish };

class Session {
public:
    explicit Session(Shared& shared) : shared_(shared), options_(shared.options) {}

    void run();

private:
    struct InFlight {
        std::uint64_t id;
        Message message;
        Clock::time_point deadline;
    };

    Next converse();  // one connection, from hello to its end
    Next handle(const std::string& line);
    Next greeted(const Inbound& inbound);
    Next refused(const Inbound& inbound);
    Next send_next(bool stopping);
    bool write(std::string line);
    Clock::time_point wake_time(Clock::time_point now);
    bool overdue() const;
    bool stopping();
    void pause(milliseconds duration);

    Shared& shared_;
    const Options& options_;
    Connection connection_;
    LineBuffer lines_;
    std::optional<InFlight> in_flight_;
    Clock::time_point pause_until_{};  // after ipc.rateLimited
    Clock::time_point hello_deadline_{};
    std::uint64_t last_id_ = 0;
    std::uint64_t hello_id_ = 0;
    bool connected_ = false;  // hello was answered on this connection
};

bool Session::stopping() {
    const std::lock_guard<std::mutex> lock(shared_.mutex);
    return shared_.stopping;
}

void Session::pause(milliseconds duration) {
    const auto until = Clock::now() + duration;
    while (!stopping()) {
        const auto left = std::chrono::ceil<milliseconds>(until - Clock::now());
        if (left.count() <= 0) {
            return;
        }
        shared_.waker.wait(left);
    }
}

void Session::run() {
    const milliseconds shortest = std::max(options_.backoff_min, milliseconds(1));
    const milliseconds longest = std::max(options_.backoff_max, shortest);
    milliseconds backoff = shortest;
    while (!stopping()) {
        connected_ = false;
        if (connection_.open(shared_.config.endpoint)) {
            const Next next = converse();
            connection_.close();
            if (next == Next::Finish) {
                break;
            }
            const std::lock_guard<std::mutex> lock(shared_.mutex);
            if (in_flight_) {
                shared_.outbox.requeue(std::move(in_flight_->message));
                in_flight_.reset();
            }
            shared_.outbox.disconnected();
            shared_.state = State::Connecting;
        }
        if (connected_) {
            backoff = shortest;
        }
        pause(backoff);
        backoff = std::min(backoff * 2, longest);
    }
    const std::lock_guard<std::mutex> lock(shared_.mutex);
    if (in_flight_) {
        ++shared_.rejected;
    }
}

bool Session::overdue() const {
    if (!connected_) {
        return Clock::now() >= hello_deadline_;
    }
    return in_flight_ && Clock::now() >= in_flight_->deadline;
}

// When the thread has to act without anything having arrived.
Clock::time_point Session::wake_time(Clock::time_point now) {
    const std::lock_guard<std::mutex> lock(shared_.mutex);
    Clock::time_point until = now + kIdle;
    if (!connected_) {
        until = hello_deadline_;
    } else if (in_flight_) {
        until = in_flight_->deadline;
    } else if (now < pause_until_) {
        until = pause_until_;
    } else if (const auto presence = shared_.outbox.next_eligible()) {
        until = std::min(until, *presence);
    }
    return shared_.stopping ? std::min(until, shared_.flush_deadline) : until;
}

Next Session::converse() {
    lines_.clear();
    hello_id_ = ++last_id_;
    hello_deadline_ = Clock::now() + options_.hello_timeout;
    if (!write(hello_line(hello_id_, shared_.config.token))) {
        return Next::Reconnect;
    }
    std::string chunk;
    std::vector<std::string> lines;
    int late_reads = 0;
    for (;;) {
        bool stop = false;
        {
            const std::lock_guard<std::mutex> lock(shared_.mutex);
            stop = shared_.stopping;
            // Only what is queued on a working connection is flushed.
            if (stop && (!connected_ || Clock::now() >= shared_.flush_deadline ||
                         (!in_flight_ && shared_.outbox.empty()))) {
                return Next::Finish;
            }
        }
        if (connected_ && !in_flight_ && Clock::now() >= pause_until_) {
            const std::uint64_t before = last_id_;
            const Next next = send_next(stop);
            if (next != Next::Stay) {
                return next;
            }
            if (last_id_ != before) {
                late_reads = 0;
                continue;
            }
        }
        const auto now = Clock::now();
        const auto wait = std::chrono::ceil<milliseconds>(wake_time(now) - now);
        chunk.clear();
        ReadStatus status =
            connection_.read(chunk, std::max(wait, milliseconds(0)), shared_.waker);
        if (status == ReadStatus::Timeout && overdue()) {
            // A suspended process is frozen mid-wait while the clock runs on,
            // so whatever has arrived is read before giving up.
            status = connection_.read(chunk, milliseconds(0), shared_.waker);
            if (status != ReadStatus::Data) {
                return Next::Reconnect;
            }
        }
        if (status == ReadStatus::Closed) {
            return Next::Reconnect;
        }
        if (status == ReadStatus::Data) {
            lines.clear();
            const bool bounded = lines_.feed(chunk, lines);
            for (const std::string& line : lines) {
                const Next next = handle(line);
                if (next != Next::Stay) {
                    return next;
                }
            }
            if (!bounded) {
                return Next::Reconnect;
            }
        }
        if (overdue() && ++late_reads > kMaxLateReads) {
            return Next::Reconnect;
        }
    }
}

Next Session::send_next(bool stop) {
    std::optional<Message> message;
    {
        const std::lock_guard<std::mutex> lock(shared_.mutex);
        message = shared_.outbox.take(Clock::now(), stop);
    }
    if (!message) {
        return Next::Stay;
    }
    const std::uint64_t id = ++last_id_;
    std::string line = request_line(id, *message);
    if (line.size() > kMaxLine) {
        const std::lock_guard<std::mutex> lock(shared_.mutex);
        ++shared_.rejected;
        return Next::Stay;
    }
    in_flight_ = InFlight{id, std::move(*message), Clock::now() + options_.response_timeout};
    return write(std::move(line)) ? Next::Stay : Next::Reconnect;
}

bool Session::write(std::string line) {
    line.push_back('\n');
    const auto limit = Clock::now() + options_.write_timeout;
    const auto deadline = [this, limit] {
        const std::lock_guard<std::mutex> lock(shared_.mutex);
        return shared_.stopping ? std::min(limit, shared_.flush_deadline) : limit;
    };
    return connection_.write(line, deadline, shared_.waker);
}

Next Session::handle(const std::string& line) {
    Inbound inbound = parse_line(line);
    switch (inbound.kind) {
        case Inbound::Kind::Notification: {
            const std::lock_guard<std::mutex> lock(shared_.mutex);
            auto& queue = shared_.notifications;
            queue.push_back(std::move(inbound.notification));
            while (queue.size() > options_.max_notifications) {
                queue.pop_front();
            }
            return Next::Stay;
        }
        case Inbound::Kind::Result:
            if (!connected_ && inbound.id == hello_id_) {
                return greeted(inbound);
            }
            if (in_flight_ && inbound.id == in_flight_->id) {
                const std::lock_guard<std::mutex> lock(shared_.mutex);
                ++shared_.sent;
                in_flight_.reset();
            }
            return Next::Stay;
        case Inbound::Kind::Error:
            return refused(inbound);
        case Inbound::Kind::Ignore:
            break;
    }
    return Next::Stay;
}

Next Session::greeted(const Inbound& inbound) {
    const std::lock_guard<std::mutex> lock(shared_.mutex);
    if (inbound.protocol_version != kProtocolVersion) {
        return Next::Finish;
    }
    connected_ = true;
    shared_.state = State::Connected;
    shared_.game_id = inbound.game_id;
    shared_.outbox.replay();
    return Next::Stay;
}

Next Session::refused(const Inbound& inbound) {
    // "id": null is how the engine answers a line it could not read.
    const bool waiting = connected_ ? in_flight_.has_value() : true;
    const std::uint64_t expected =
        connected_ ? (in_flight_ ? in_flight_->id : 0) : hello_id_;
    if (!waiting || (inbound.id && *inbound.id != expected)) {
        return Next::Stay;
    }
    const std::lock_guard<std::mutex> lock(shared_.mutex);
    const std::string& code = inbound.error_code;
    shared_.last_error_code = safe_code(code, shared_.config.token);
    if (code == "ipc.runOver") {
        return Next::Finish;
    }
    if (!connected_) {
        return Next::Reconnect;
    }
    // What is put back by these two goes out again on a new connection.
    if (code == "ipc.tooManyConnections" || code == "engine.shuttingDown") {
        return Next::Reconnect;
    }
    if (code == "ipc.rateLimited") {
        shared_.outbox.requeue(std::move(in_flight_->message));
        pause_until_ = Clock::now() + options_.rate_limit_pause;
    } else {
        ++shared_.rejected;
        if (code == "-32601") {
            shared_.outbox.unsupported(in_flight_->message);
        }
    }
    in_flight_.reset();
    return Next::Stay;
}

}  // namespace

void run_session(std::shared_ptr<Shared> shared) noexcept {
    try {
        Session(*shared).run();
    } catch (...) {
        // Out of memory or the like: the game goes on without IPC.
    }
    try {
        const std::lock_guard<std::mutex> lock(shared->mutex);
        shared->state = State::Stopped;
        shared->outbox.clear();
        shared->exited = true;
        shared->exited_signal.notify_all();
    } catch (...) {
    }
}

}  // namespace lapis::rpc::detail
