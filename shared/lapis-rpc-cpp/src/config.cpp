// Where the engine is, from the environment it starts a game with.
#include <utility>

#include "lapis/rpc/types.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/un.h>

#include <cstdlib>
#endif

namespace lapis::rpc {
namespace {

constexpr std::size_t kMaxToken = 512;

#ifdef _WIN32

std::string variable(const wchar_t* name) {
    wchar_t wide[1024];
    constexpr DWORD kSize = static_cast<DWORD>(sizeof(wide) / sizeof(wide[0]));
    const DWORD length = GetEnvironmentVariableW(name, wide, kSize);
    if (length == 0 || length >= kSize) {
        return {};  // unset, empty or far longer than either value can be
    }
    char text[sizeof(wide) / sizeof(wide[0]) * 3];
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide,
                                         static_cast<int>(length), text,
                                         static_cast<int>(sizeof(text)), nullptr, nullptr);
    return size > 0 ? std::string(text, static_cast<std::size_t>(size)) : std::string();
}

// Only a pipe of this machine: \\server\pipe\name would send the token away.
bool valid_endpoint(const std::string& endpoint) {
    constexpr char kPrefix[] = "\\\\.\\pipe\\";
    constexpr std::size_t kLength = sizeof(kPrefix) - 1;
    if (endpoint.size() <= kLength) {
        return false;
    }
    for (std::size_t i = 0; i < kLength; ++i) {
        const char c = endpoint[i];
        if ((c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c) != kPrefix[i]) {
            return false;
        }
    }
    // Windows reads '/' as '\' in such a path and resolves "..", so neither.
    const std::string name = endpoint.substr(kLength);
    return name.find_first_of(std::string("\\/\0", 3)) == std::string::npos;
}

#else

std::string variable(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

bool valid_endpoint(const std::string& endpoint) {
    return !endpoint.empty() && endpoint.front() == '/' &&
           endpoint.size() < sizeof(sockaddr_un{}.sun_path) &&
           endpoint.find('\0') == std::string::npos;
}

#endif

}  // namespace

Config Config::from_environment() noexcept {
    try {
#ifdef _WIN32
        Config config{variable(L"LAPIS_IPC_ENDPOINT"), variable(L"LAPIS_IPC_TOKEN")};
#else
        Config config{variable("LAPIS_IPC_ENDPOINT"), variable("LAPIS_IPC_TOKEN")};
#endif
        return config.valid() ? config : Config{};
    } catch (...) {
        return Config{};
    }
}

bool Config::valid() const noexcept {
    try {
        return !token.empty() && token.size() <= kMaxToken && valid_endpoint(endpoint);
    } catch (...) {
        return false;
    }
}

}  // namespace lapis::rpc
