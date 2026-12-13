#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "transport.hpp"

namespace lapis::rpc::detail {
namespace {

using std::chrono::milliseconds;

DWORD to_wait(milliseconds timeout) {
    constexpr long long kLongest = 60LL * 60 * 1000;
    const long long count = timeout.count();
    return static_cast<DWORD>(count < 0 ? 0 : count > kLongest ? kLongest : count);
}

std::wstring widen(const std::string& text) {
    const int size = static_cast<int>(text.size());
    const int length =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    std::wstring wide(length > 0 ? static_cast<std::size_t>(length) : 0, L'\0');
    if (length > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), size, wide.data(), length);
    }
    return wide;
}

}  // namespace

Waker::~Waker() {
    if (void* event = event_.load()) {
        CloseHandle(event);
    }
}

bool Waker::open() {
    if (event_.load() == nullptr) {
        event_.store(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    }
    return event_.load() != nullptr;
}

void Waker::wake() noexcept {
    if (void* event = event_.load()) {
        SetEvent(event);
    }
}

void Waker::wait(milliseconds timeout) {
    WaitForSingleObject(event_.load(), to_wait(timeout));
}

struct Connection::Impl {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    HANDLE read_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE write_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    OVERLAPPED reading{};
    bool read_pending = false;  // `reading` and `buffer` belong to the system
    char buffer[4096];

    ~Impl() {
        close();
        if (read_done != nullptr) {
            CloseHandle(read_done);
        }
        if (write_done != nullptr) {
            CloseHandle(write_done);
        }
    }

    void close() {
        if (pipe == INVALID_HANDLE_VALUE) {
            return;
        }
        if (read_pending) {
            DWORD ignored = 0;
            CancelIoEx(pipe, &reading);
            GetOverlappedResult(pipe, &reading, &ignored, TRUE);
            read_pending = false;
        }
        CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
    }
};

Connection::Connection() : impl_(std::make_unique<Impl>()) {}

Connection::~Connection() = default;

bool Connection::open(const std::string& endpoint) {
    impl_->close();
    const std::wstring path = widen(endpoint);
    if (path.empty() || impl_->read_done == nullptr || impl_->write_done == nullptr) {
        return false;
    }
    // The server may learn who we are but never act as us.
    impl_->pipe = CreateFileW(
        path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    return impl_->pipe != INVALID_HANDLE_VALUE;
}

ReadStatus Connection::read(std::string& append_to, milliseconds timeout, Waker& waker) {
    Impl& s = *impl_;
    if (s.pipe == INVALID_HANDLE_VALUE) {
        return ReadStatus::Closed;
    }
    if (!s.read_pending) {
        s.reading = {};
        s.reading.hEvent = s.read_done;
        if (!ReadFile(s.pipe, s.buffer, sizeof(s.buffer), nullptr, &s.reading) &&
            GetLastError() != ERROR_IO_PENDING) {
            return ReadStatus::Closed;
        }
        s.read_pending = true;
    }
    // The read comes first, so that data wins over a wake.
    const HANDLE handles[] = {s.read_done, waker.event_.load()};
    switch (WaitForMultipleObjects(2, handles, FALSE, to_wait(timeout))) {
        case WAIT_OBJECT_0: {
            DWORD count = 0;
            const BOOL done = GetOverlappedResult(s.pipe, &s.reading, &count, FALSE);
            s.read_pending = false;
            if (!done) {
                return ReadStatus::Closed;
            }
            append_to.append(s.buffer, count);
            return ReadStatus::Data;
        }
        case WAIT_OBJECT_0 + 1:
            return ReadStatus::Woken;
        case WAIT_TIMEOUT:
            return ReadStatus::Timeout;
        default:
            return ReadStatus::Closed;
    }
}

bool Connection::write(std::string_view data, const Deadline& deadline, Waker& waker) {
    Impl& s = *impl_;
    if (s.pipe == INVALID_HANDLE_VALUE) {
        return false;
    }
    while (!data.empty()) {
        OVERLAPPED writing{};
        writing.hEvent = s.write_done;
        if (!WriteFile(s.pipe, data.data(), static_cast<DWORD>(data.size()), nullptr, &writing) &&
            GetLastError() != ERROR_IO_PENDING) {
            return false;
        }
        const HANDLE handles[] = {s.write_done, waker.event_.load()};
        DWORD count = 0;
        for (;;) {
            const auto left = std::chrono::ceil<milliseconds>(deadline() -
                                                              std::chrono::steady_clock::now());
            const DWORD result = WaitForMultipleObjects(2, handles, FALSE, to_wait(left));
            if (result == WAIT_OBJECT_0) {
                break;
            }
            if (result == WAIT_OBJECT_0 + 1 && left.count() > 0) {
                continue;
            }
            CancelIoEx(s.pipe, &writing);
            GetOverlappedResult(s.pipe, &writing, &count, TRUE);
            return false;
        }
        if (!GetOverlappedResult(s.pipe, &writing, &count, FALSE) || count == 0) {
            return false;
        }
        data.remove_prefix(count);
    }
    return true;
}

void Connection::close() {
    impl_->close();
}

}  // namespace lapis::rpc::detail

#endif
