// Helpers of the prepare program's tests: temp folders, file bytes, requests and a log sink.
#ifndef LAPIS_PREPARE_TEST_SUPPORT_HPP
#define LAPIS_PREPARE_TEST_SUPPORT_HPP

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "errors.hpp"
#include "nlohmann/json.hpp"
#include "request.hpp"

namespace prepare_test {

namespace fs = std::filesystem;

// A fresh folder under the system temp folder, removed with everything in it at the end.
class TempDir {
public:
    explicit TempDir(const std::string &tag) {
        static std::atomic<int> counter{0};
        auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() /
                ("lapis-prepare-" + tag + "-" + std::to_string(now) + "-" +
                 std::to_string(++counter));
        fs::create_directories(path_);
        path_ = fs::canonical(path_);
    }
    ~TempDir() {
        std::error_code error;
        fs::remove_all(path_, error);
    }
    TempDir(const TempDir &) = delete;
    TempDir &operator=(const TempDir &) = delete;
    const fs::path &path() const { return path_; }
    std::string utf8() const { return path_.u8string(); }

private:
    fs::path path_;
};

inline std::string read_bytes(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

inline void write_bytes(const fs::path &path, const std::string &bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

// Every regular file below root, '/'-separated and relative.
inline std::vector<std::string> files_below(const fs::path &root) {
    std::vector<std::string> files;
    for (const auto &entry : fs::recursive_directory_iterator(root)) {
        if (entry.is_regular_file()) {
            files.push_back(entry.path().lexically_relative(root).generic_u8string());
        }
    }
    return files;
}

inline bool is_empty_dir(const fs::path &root) {
    return fs::is_directory(root) && fs::directory_iterator(root) == fs::directory_iterator();
}

struct Captured {
    std::vector<std::string> lines;
    lapis_prepare::Log sink() {
        return [this](const std::string &line) { lines.push_back(line); };
    }
    bool has(const std::string &part) const {
        for (const std::string &line : lines) {
            if (line.find(part) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
};

// A request for steam:70 into `staging`, one folder "" and nothing else.
inline lapis_prepare::PrepareRequest request_into(const std::string &staging) {
    lapis_prepare::PrepareRequest request;
    request.canonical_id = "steam:70";
    request.staging_dir = staging;
    request.target_dirs = {""};
    return request;
}

inline nlohmann::json load_json(const fs::path &path) {
    return nlohmann::json::parse(read_bytes(path));
}

}  // namespace prepare_test

#endif
