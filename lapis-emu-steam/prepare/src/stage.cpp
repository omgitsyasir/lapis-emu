#include "stage.hpp"

#include <fstream>
#include <optional>
#include <set>
#include <system_error>

#include "paths.hpp"

namespace lapis_prepare {
namespace fs = std::filesystem;
namespace {

std::optional<PrepareError> failed(const std::string &what, const std::error_code &error) {
    return write_failed(what + " in the staging folder failed: " + error.message());
}

// Creates the folders of `rel` (a '/'-separated folder path) below root one by one, refusing
// one that is a link or not a folder, so nothing is ever created through a link.
std::optional<PrepareError> make_folders(const fs::path &root, const std::string &rel) {
    fs::path current = root;
    std::size_t start = 0;
    while (start < rel.size()) {
        std::size_t slash = rel.find('/', start);
        std::string segment = rel.substr(start, slash == std::string::npos ? slash : slash - start);
        start = slash == std::string::npos ? rel.size() : slash + 1;
        current /= from_utf8(segment);
        std::error_code error;
        fs::file_status status = fs::symlink_status(current, error);
        if (fs::is_symlink(status)) {
            return unsafe_path("a folder to write in the staging folder is a link");
        }
        if (fs::exists(status)) {
            if (!fs::is_directory(status)) {
                return unsafe_path("a folder to write in the staging folder is not a folder");
            }
            continue;
        }
        fs::create_directory(current, error);
        if (error) {
            return failed("creating a folder", error);
        }
    }
    std::error_code error;
    fs::path resolved = fs::weakly_canonical(current, error);
    if (error || !is_within(root, resolved)) {
        return unsafe_path("a folder to write resolves outside the staging folder");
    }
    return std::nullopt;
}

std::optional<PrepareError> write_text(const fs::path &dest, const std::string &text) {
    std::ofstream file(dest, std::ios::binary | std::ios::trunc);
    if (file.is_open()) {
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
    }
    if (!file) {
        return write_failed("writing a file in the staging folder failed");
    }
    return std::nullopt;
}

// `ready` holds the folders already made and checked.
std::optional<PrepareError> write_one(const fs::path &root, const PlannedFile &file,
                                      std::set<std::string> &ready) {
    std::size_t slash = file.rel_path.rfind('/');
    std::string folder = slash == std::string::npos ? std::string() : file.rel_path.substr(0, slash);
    if (ready.count(folder) == 0) {
        if (auto error = make_folders(root, folder)) {
            return error;
        }
        ready.insert(folder);
    }
    fs::path dest = root / from_utf8(file.rel_path);
    std::error_code error;
    if (fs::is_symlink(fs::symlink_status(dest, error))) {
        return unsafe_path("a file to write in the staging folder is a link");
    }
    if (!file.copy_from) {
        return write_text(dest, file.text);
    }
    fs::copy_file(*file.copy_from, dest, fs::copy_options::overwrite_existing, error);
    if (error) {
        return failed("copying an achievement icon", error);
    }
    return std::nullopt;
}

}  // namespace

std::variant<std::vector<std::string>, PrepareError> write_planned(
    const fs::path &root, const std::vector<PlannedFile> &files) {
    std::vector<std::string> written;
    written.reserve(files.size());
    std::set<std::string> ready;
    for (const PlannedFile &file : files) {
        if (auto error = write_one(root, file, ready)) {
            return *error;
        }
        written.push_back(file.rel_path);
    }
    return written;
}

}  // namespace lapis_prepare
