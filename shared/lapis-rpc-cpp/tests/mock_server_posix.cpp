#ifndef _WIN32

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>

#include "mock_server.hpp"

namespace mock {
namespace {

using std::chrono::milliseconds;
using Clock = std::chrono::steady_clock;

bool ready(int fd, short events, Clock::time_point deadline) {
    for (;;) {
        const auto left = std::chrono::ceil<milliseconds>(deadline - Clock::now()).count();
        pollfd poller{fd, events, 0};
        const int result = ::poll(&poller, 1, left > 0 ? static_cast<int>(left) : 0);
        if (result >= 0 || errno != EINTR) {
            return result > 0;
        }
    }
}

}  // namespace

std::string unique_endpoint() {
    static std::atomic<unsigned> counter{0};
    return "/tmp/lapis-test-" + std::to_string(::getpid()) + "-" + std::to_string(++counter) +
           ".sock";
}

struct Server::Impl {
    std::string endpoint;
    int listener = -1;
    int connection = -1;
    std::string received;
    bool broken = false;

    bool listen() {
        if (listener >= 0) {
            return true;
        }
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, endpoint.data(), endpoint.size());
        ::unlink(endpoint.c_str());
        listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        return listener >= 0 &&
               ::bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0 &&
               ::listen(listener, 4) == 0;
    }

    bool fill(Clock::time_point deadline) {
        if (connection < 0 || broken || !ready(connection, POLLIN, deadline)) {
            return false;
        }
        char chunk[4096];
        const auto count = ::recv(connection, chunk, sizeof(chunk), 0);
        if (count <= 0) {
            broken = true;
            return false;
        }
        received.append(chunk, static_cast<std::size_t>(count));
        return true;
    }

    void close() {
        if (connection >= 0) {
            ::close(connection);
            connection = -1;
        }
        received.clear();
        broken = false;
    }
};

Server::Server(std::string endpoint, unsigned buffer) : impl_(std::make_unique<Impl>()) {
    // A Unix socket is sized by its sender, so there is nothing to shrink here.
    static_cast<void>(buffer);
    impl_->endpoint = std::move(endpoint);
}

Server::~Server() {
    impl_->close();
    if (impl_->listener >= 0) {
        ::close(impl_->listener);
        ::unlink(impl_->endpoint.c_str());
    }
}

const std::string& Server::endpoint() const {
    return impl_->endpoint;
}

bool Server::accept(milliseconds timeout) {
    impl_->close();
    if (!impl_->listen() || !ready(impl_->listener, POLLIN, Clock::now() + timeout)) {
        return false;
    }
    impl_->connection = ::accept(impl_->listener, nullptr, nullptr);
    return impl_->connection >= 0;
}

std::optional<std::string> Server::read_line(milliseconds timeout) {
    const auto deadline = Clock::now() + timeout;
    for (;;) {
        const auto newline = impl_->received.find('\n');
        if (newline != std::string::npos) {
            std::string line = impl_->received.substr(0, newline);
            impl_->received.erase(0, newline + 1);
            return line;
        }
        if (!impl_->fill(deadline)) {
            return std::nullopt;
        }
    }
}

bool Server::closed_by_client(milliseconds timeout) {
    const auto deadline = Clock::now() + timeout;
    while (impl_->fill(deadline)) {
    }
    return impl_->broken;
}

bool Server::send_raw(std::string_view bytes) {
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (!bytes.empty()) {
        if (impl_->connection < 0 || !ready(impl_->connection, POLLOUT, deadline)) {
            return false;
        }
        const auto count = ::send(impl_->connection, bytes.data(), bytes.size(), MSG_NOSIGNAL);
        if (count <= 0) {
            return false;
        }
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
    return true;
}

void Server::close() {
    impl_->close();
}

}  // namespace mock

#endif
