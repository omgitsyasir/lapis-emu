#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>

#include "mock_server.hpp"

namespace mock {
namespace {

using std::chrono::milliseconds;
using Clock = std::chrono::steady_clock;

DWORD left_until(Clock::time_point deadline) {
    const auto left = std::chrono::ceil<milliseconds>(deadline - Clock::now()).count();
    return left > 0 ? static_cast<DWORD>(left) : 0;
}

}  // namespace

std::string unique_endpoint() {
    static std::atomic<unsigned> counter{0};
    return "\\\\.\\pipe\\lapis-test-" + std::to_string(GetCurrentProcessId()) + "-" +
           std::to_string(Clock::now().time_since_epoch().count()) + "-" +
           std::to_string(++counter);
}

struct Server::Impl {
    std::string endpoint;
    unsigned buffer;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::string received;
    bool broken = false;

    // Waits for an operation that was just started, and cancels it when late.
    bool finish(BOOL started, OVERLAPPED& operation, DWORD& count, DWORD wait) {
        if (!started && GetLastError() != ERROR_IO_PENDING) {
            broken = true;
            return false;
        }
        if (WaitForSingleObject(done, wait) != WAIT_OBJECT_0) {
            CancelIoEx(pipe, &operation);
        }
        if (GetOverlappedResult(pipe, &operation, &count, TRUE)) {
            return true;
        }
        broken = GetLastError() != ERROR_OPERATION_ABORTED;
        return false;
    }

    // One read into `received`; false on a time-out or a closed connection.
    bool fill(Clock::time_point deadline) {
        if (pipe == INVALID_HANDLE_VALUE || broken) {
            return false;
        }
        char chunk[4096];
        OVERLAPPED operation{};
        operation.hEvent = done;
        DWORD count = 0;
        const BOOL started = ReadFile(pipe, chunk, sizeof(chunk), nullptr, &operation);
        if (!finish(started, operation, count, left_until(deadline))) {
            return false;
        }
        received.append(chunk, count);
        return true;
    }

    void close() {
        if (pipe != INVALID_HANDLE_VALUE) {
            // No DisconnectNamedPipe: that would discard what was just sent.
            CloseHandle(pipe);
            pipe = INVALID_HANDLE_VALUE;
        }
        received.clear();
        broken = false;
    }
};

Server::Server(std::string endpoint, unsigned buffer) : impl_(std::make_unique<Impl>()) {
    impl_->endpoint = std::move(endpoint);
    impl_->buffer = buffer;
}

Server::~Server() {
    impl_->close();
    CloseHandle(impl_->done);
}

const std::string& Server::endpoint() const {
    return impl_->endpoint;
}

bool Server::accept(milliseconds timeout) {
    impl_->close();
    const std::wstring path(impl_->endpoint.begin(), impl_->endpoint.end());
    impl_->pipe = CreateNamedPipeW(
        path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536,
        impl_->buffer, 0, nullptr);
    if (impl_->pipe == INVALID_HANDLE_VALUE) {
        return false;
    }
    OVERLAPPED operation{};
    operation.hEvent = impl_->done;
    ResetEvent(impl_->done);
    const BOOL started = ConnectNamedPipe(impl_->pipe, &operation);
    if (!started && GetLastError() == ERROR_PIPE_CONNECTED) {
        return true;
    }
    DWORD count = 0;
    if (impl_->finish(started, operation, count, static_cast<DWORD>(timeout.count()))) {
        return true;
    }
    impl_->close();
    return false;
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
    if (impl_->pipe == INVALID_HANDLE_VALUE) {
        return false;
    }
    while (!bytes.empty()) {
        OVERLAPPED operation{};
        operation.hEvent = impl_->done;
        DWORD count = 0;
        const BOOL started = WriteFile(impl_->pipe, bytes.data(), static_cast<DWORD>(bytes.size()),
                                       nullptr, &operation);
        if (!impl_->finish(started, operation, count, 5000) || count == 0) {
            return false;
        }
        bytes.remove_prefix(count);
    }
    return true;
}

void Server::close() {
    impl_->close();
}

}  // namespace mock

#endif
