// A scripted engine for the client tests: one connection at a time, and no call
// waits forever.
#ifndef LAPIS_RPC_MOCK_SERVER_HPP
#define LAPIS_RPC_MOCK_SERVER_HPP

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace mock {

// An endpoint nothing else uses.
std::string unique_endpoint();

class Server {
public:
    // `buffer` is how much the client can send before it has to wait for a read.
    explicit Server(std::string endpoint, unsigned buffer = 65536);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    const std::string& endpoint() const;

    // Listens if it doesn't yet, and takes the next client.
    bool accept(std::chrono::milliseconds timeout = std::chrono::seconds(5));
    // The next line without its newline; nothing on a time-out or a closed
    // connection.
    std::optional<std::string> read_line(std::chrono::milliseconds timeout = std::chrono::seconds(5));
    // True once the client has closed and everything it sent has been read.
    bool closed_by_client(std::chrono::milliseconds timeout = std::chrono::seconds(5));
    // `bytes` as they are.
    bool send_raw(std::string_view bytes);
    bool send(std::string_view line) { return send_raw(std::string(line) + "\n"); }
    // Ends the connection; the client can still read what was sent.
    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace mock

#endif
