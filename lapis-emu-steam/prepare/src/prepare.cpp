#include "prepare.hpp"

#include <filesystem>
#include <set>

#include "paths.hpp"
#include "rpc.hpp"
#include "stage.hpp"
#include "steam_settings.hpp"

namespace lapis_prepare {
namespace {

std::size_t result_size(const std::vector<PlannedFile> &files) {
    std::vector<std::string> paths;
    paths.reserve(files.size());
    for (const PlannedFile &file : files) {
        paths.push_back(file.rel_path);
    }
    // The host always sends id 1.
    return result_line(nlohmann::json(1), paths).size();
}

void say(const Log &log, const std::string &line) {
    if (log) {
        log(line);
    }
}

}  // namespace

std::variant<std::vector<std::string>, PrepareError> run_prepare(const PrepareRequest &request,
                                                                 const Log &log) {
    auto app_id = app_id_from_canonical(request.canonical_id);
    if (!app_id) {
        return invalid_app_id("canonicalId is not a Steam app id ('steam:' and 1 to 10 digits)");
    }
    for (const std::string &dir : request.target_dirs) {
        if (!is_safe_target_dir(dir)) {
            return unsafe_path("targetDirs entry \"" + dir + "\" is not a safe relative folder");
        }
    }
    std::vector<std::string> dirs = dedupe_dirs(request.target_dirs);
    std::filesystem::path root;
    if (auto error = check_staging(request, root)) {
        return *error;
    }
    if (dirs.empty()) {
        say(log, "no target folder: nothing to prepare");
        return std::vector<std::string>{};
    }

    std::vector<bool> usable(request.achievements.size(), false);
    bool any_icon = false;
    for (std::size_t i = 0; i < usable.size(); ++i) {
        usable[i] = icon_usable(request.achievements[i].icon_path);
        any_icon = any_icon || usable[i];
    }
    std::vector<PlannedFile> files = plan_files(request, dirs, usable, log);
    if (result_size(files) > kMaxResultLine && any_icon) {
        say(log, "icons left out: the file list would exceed 1 MiB");
        files = plan_files(request, dirs, std::vector<bool>(usable.size(), false), Log());
    }
    if (result_size(files) > kMaxResultLine) {
        return result_too_large("the list of prepared files would exceed 1 MiB");
    }
    for (const PlannedFile &file : files) {
        if (file.rel_path.size() > kMaxOverlayPath) {
            return unsafe_path("a prepared file's path is longer than 240 bytes: " + file.rel_path);
        }
    }

    auto written = write_planned(root, files);
    if (auto *paths = std::get_if<std::vector<std::string>>(&written)) {
        std::set<std::string> folders(dirs.begin(), dirs.end());
        say(log, "wrote " + std::to_string(paths->size()) + " files in " +
                     std::to_string(folders.size()) + " folders for steam:" + *app_id);
    }
    return written;
}

}  // namespace lapis_prepare
