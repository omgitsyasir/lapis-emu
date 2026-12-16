#include "paths.hpp"

#include <fstream>
#include <iterator>
#include <system_error>
#include <unordered_set>

namespace lapis_prepare {
namespace fs = std::filesystem;
namespace {

std::string ascii_lower(std::string text) {
    for (char &c : text) {
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return text;
}

// CON, PRN, AUX, NUL, COM1-9 and LPT1-9, with or without an extension (as lapis-core reads them).
bool is_reserved_name(const std::string &segment) {
    std::string stem = segment.substr(0, segment.find('.'));
    while (!stem.empty() && stem.back() == ' ') {
        stem.pop_back();
    }
    stem = ascii_lower(stem);
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") {
        return true;
    }
    return stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) &&
           stem[3] >= '1' && stem[3] <= '9';
}

bool same_component(const fs::path &a, const fs::path &b) {
#ifdef _WIN32
    return ascii_lower(a.u8string()) == ascii_lower(b.u8string());
#else
    return a == b;
#endif
}

}  // namespace

bool is_safe_target_dir(const std::string &dir) {
    if (dir.empty()) {
        return true;
    }
    for (char c : dir) {
        auto byte = static_cast<unsigned char>(c);
        if (c == '\\' || c == ':' || byte < 0x20 || byte == 0x7F) {
            return false;
        }
    }
    std::size_t start = 0;
    bool first = true;
    while (true) {
        std::size_t slash = dir.find('/', start);
        std::string segment = dir.substr(start, slash == std::string::npos ? slash : slash - start);
        if (segment.empty() || segment == "." || segment == "..") {
            return false;  // also catches a leading, trailing or doubled '/'
        }
        if (segment.back() == '.' || segment.back() == ' ' || is_reserved_name(segment)) {
            return false;  // Windows would read it as another name
        }
        if (first && ascii_lower(segment) == ".lapis-vanilla") {
            return false;
        }
        first = false;
        if (slash == std::string::npos) {
            return true;
        }
        start = slash + 1;
    }
}

std::vector<std::string> dedupe_dirs(const std::vector<std::string> &dirs) {
    std::vector<std::string> kept;
    std::unordered_set<std::string> seen;
    for (const std::string &dir : dirs) {
        if (seen.insert(ascii_lower(dir)).second) {
            kept.push_back(dir);
        }
    }
    return kept;
}

fs::path from_utf8(const std::string &text) { return fs::u8path(text); }

bool is_within(const fs::path &root, const fs::path &candidate) {
    fs::path base = root.lexically_normal();
    fs::path path = candidate.lexically_normal();
    auto b = base.begin();
    auto p = path.begin();
    for (; b != base.end(); ++b, ++p) {
        if (b->empty() && std::next(b) == base.end()) {
            break;  // a trailing separator
        }
        if (p == path.end() || !same_component(*b, *p)) {
            return false;
        }
    }
    return true;
}

std::optional<PrepareError> check_staging(const PrepareRequest &request, fs::path &root_out) {
    std::error_code error;
    fs::path staging = from_utf8(request.staging_dir);
    if (!staging.is_absolute() || !fs::is_directory(staging, error)) {
        return unsafe_path("stagingDir is not an absolute path to an existing folder");
    }
    fs::path root = fs::canonical(staging, error);
    if (error) {
        return unsafe_path("stagingDir cannot be resolved");
    }
    if (request.install_dir) {
        fs::path install = from_utf8(*request.install_dir);
        if (install.is_absolute() && fs::exists(install, error)) {
            fs::path resolved = fs::canonical(install, error);
            if (!error && is_within(resolved, root)) {
                return unsafe_path("stagingDir is installDir or inside it");
            }
        }
    }
    root_out = root;
    return std::nullopt;
}

bool icon_usable(const std::optional<std::string> &icon_path) {
    if (!icon_path || icon_path->empty()) {
        return false;
    }
    fs::path path = from_utf8(*icon_path);
    std::error_code error;
    if (!path.is_absolute() || !fs::is_regular_file(path, error)) {
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    return file.is_open();
}

}  // namespace lapis_prepare
