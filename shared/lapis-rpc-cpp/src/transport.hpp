// The local byte stream to the engine: a named pipe or a Unix socket. Every wait
// has a time limit and can be ended from another thread.
#ifndef LAPIS_RPC_TRANSPORT_HPP
#define LAPIS_RPC_TRANSPORT_HPP

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace lapis::rpc::detail {

enum class ReadStatus { Data, Timeout, Woken, Closed };

// Ends a wait of the I/O thread from another thread. A wake that comes before
// the wait is not lost.
class Waker {
public:
    Waker() = default;
    ~Waker();
    Waker(const Waker&) = delete;
    Waker& operator=(const Waker&) = delete;

    bool open();            // once, before the I/O thread starts
    void wake() noexcept;   // any thread; does nothing before open()
    void wait(std::chrono::milliseconds timeout);

private:
    friend class Connection;
#ifdef _WIN32
    std::atomic<void*> event_{nullptr};
#else
    std::atomic<int> read_end_{-1};
    std::atomic<int> write_end_{-1};
#endif
};

// Used by the I/O thread only.
class Connection {
public:
    using Deadline = std::function<std::chrono::steady_clock::time_point()>;

    Connection();
    ~Connection();
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // One attempt, without waiting for a server.
    bool open(const std::string& endpoint);

    // Appends what has arrived. Data wins over a wake.
    ReadStatus read(std::string& append_to, std::chrono::milliseconds timeout, Waker& waker);

    // All of `data`, or false. A wake makes it ask `deadline` again.
    bool write(std::string_view data, const Deadline& deadline, Waker& waker);

    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace lapis::rpc::detail

#endif
