// Splits a byte stream into lines of bounded length.
#ifndef LAPIS_RPC_LINE_BUFFER_HPP
#define LAPIS_RPC_LINE_BUFFER_HPP

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lapis::rpc::detail {

// The most bytes a line may have, without its newline.
constexpr std::size_t kMaxLine = 65536;

class LineBuffer {
public:
    // Appends the lines that `bytes` completes to `lines`, without "\n" or
    // "\r\n". False on a line over kMaxLine, of which no more than that is ever
    // held; the stream is then of no further use.
    bool feed(std::string_view bytes, std::vector<std::string>& lines) {
        while (!bytes.empty()) {
            const std::size_t newline = bytes.find('\n');
            const std::size_t take = newline == std::string_view::npos ? bytes.size() : newline;
            if (take > kMaxLine - partial_.size()) {
                clear();
                return false;
            }
            partial_.append(bytes.substr(0, take));
            if (newline == std::string_view::npos) {
                return true;
            }
            if (!partial_.empty() && partial_.back() == '\r') {
                partial_.pop_back();
            }
            lines.push_back(std::move(partial_));
            partial_.clear();
            bytes.remove_prefix(newline + 1);
        }
        return true;
    }

    std::size_t buffered() const { return partial_.size(); }

    void clear() { partial_.clear(); }

private:
    std::string partial_;
};

}  // namespace lapis::rpc::detail

#endif
