// lapis-emu-prepare: answers lapis-core's overlay `prepare` call. Reads one JSON-RPC request
// line from stdin, writes the emulator's steam_settings/ into stagingDir and one response line
// to stdout, then exits. Log lines go to stderr; no environment variable is read.
#include <cstdio>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "rpc.hpp"

int main() {
#ifdef _WIN32
    // Binary stdio: the response ends in exactly "\n".
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::string line;
    std::getline(std::cin, line);  // one line; EOF before it leaves it empty
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    auto log = [](const std::string &text) {
        std::fprintf(stderr, "lapis-emu-prepare: %s\n", text.c_str());
        std::fflush(stderr);
    };
    std::string response = lapis_prepare::handle_line(line, log) + "\n";
    if (std::fwrite(response.data(), 1, response.size(), stdout) != response.size() ||
        std::fflush(stdout) != 0) {
        return 2;
    }
    return 0;
}
