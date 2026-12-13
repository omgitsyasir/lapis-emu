#ifndef _WIN32

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "transport.hpp"

namespace lapis::rpc::detail {
namespace {

using std::chrono::milliseconds;
using std::chrono::steady_clock;

// poll() up to `deadline`, going on after a signal.
int poll_until(pollfd* fds, nfds_t count, steady_clock::time_point deadline) {
    constexpr long long kLongest = 60LL * 60 * 1000;
    for (;;) {
        const long long left =
            std::chrono::ceil<milliseconds>(deadline - steady_clock::now()).count();
        const int wait = static_cast<int>(left < 0 ? 0 : left > kLongest ? kLongest : left);
        const int ready = ::poll(fds, count, wait);
        if (ready >= 0 || errno != EINTR) {
            return ready;
        }
    }
}

void drain(int fd) {
    char buffer[64];
    while (::read(fd, buffer, sizeof(buffer)) > 0) {
    }
}

}  // namespace

Waker::~Waker() {
    for (const int fd : {read_end_.load(), write_end_.load()}) {
        if (fd >= 0) {
            ::close(fd);
        }
    }
}

bool Waker::open() {
    if (write_end_.load() < 0) {
        int fds[2];
        if (::pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0) {
            return false;
        }
        read_end_.store(fds[0]);
        write_end_.store(fds[1]);
    }
    return true;
}

void Waker::wake() noexcept {
    const int fd = write_end_.load();
    if (fd >= 0) {
        const char byte = 0;
        // A full pipe already holds a wake.
        [[maybe_unused]] const auto written = ::write(fd, &byte, 1);
    }
}

void Waker::wait(milliseconds timeout) {
    pollfd fd{read_end_.load(), POLLIN, 0};
    if (poll_until(&fd, 1, steady_clock::now() + timeout) > 0) {
        drain(fd.fd);
    }
}

struct Connection::Impl {
    int fd = -1;

    ~Impl() { close(); }

    void close() {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
};

Connection::Connection() : impl_(std::make_unique<Impl>()) {}

Connection::~Connection() = default;

bool Connection::open(const std::string& endpoint) {
    impl_->close();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (endpoint.size() >= sizeof(address.sun_path)) {
        return false;
    }
    std::memcpy(address.sun_path, endpoint.data(), endpoint.size());
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        return false;
    }
    // A full backlog is a failed attempt like any other.
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        ::close(fd);
        return false;
    }
    impl_->fd = fd;
    return true;
}

ReadStatus Connection::read(std::string& append_to, milliseconds timeout, Waker& waker) {
    if (impl_->fd < 0) {
        return ReadStatus::Closed;
    }
    const auto deadline = steady_clock::now() + timeout;
    for (;;) {
        pollfd fds[] = {{impl_->fd, POLLIN, 0}, {waker.read_end_.load(), POLLIN, 0}};
        const int ready = poll_until(fds, 2, deadline);
        if (ready < 0) {
            return ReadStatus::Closed;
        }
        if (ready == 0) {
            return ReadStatus::Timeout;
        }
        // The socket comes first, so that data wins over a wake.
        if (fds[0].revents != 0) {
            char buffer[4096];
            const auto count = ::recv(impl_->fd, buffer, sizeof(buffer), 0);
            if (count > 0) {
                append_to.append(buffer, static_cast<std::size_t>(count));
                return ReadStatus::Data;
            }
            if (count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                return ReadStatus::Closed;
            }
        }
        if (fds[1].revents != 0) {
            drain(fds[1].fd);
            return ReadStatus::Woken;
        }
    }
}

bool Connection::write(std::string_view data, const Deadline& deadline, Waker& waker) {
    if (impl_->fd < 0) {
        return false;
    }
    while (!data.empty()) {
        // MSG_NOSIGNAL: a closed peer is an error here, never a signal for the game.
        const auto count = ::send(impl_->fd, data.data(), data.size(), MSG_NOSIGNAL);
        if (count >= 0) {
            data.remove_prefix(static_cast<std::size_t>(count));
            continue;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            return false;
        }
        const auto until = deadline();
        if (until <= steady_clock::now()) {
            return false;
        }
        pollfd fds[] = {{impl_->fd, POLLOUT, 0}, {waker.read_end_.load(), POLLIN, 0}};
        if (poll_until(fds, 2, until) < 0) {
            return false;
        }
        if (fds[1].revents != 0) {
            drain(fds[1].fd);
        }
    }
    return true;
}

void Connection::close() {
    impl_->close();
}

}  // namespace lapis::rpc::detail

#endif
