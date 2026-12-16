// Path checks of the prepare program: nothing is ever written outside the staging folder.
#ifndef LAPIS_PREPARE_PATHS_HPP
#define LAPIS_PREPARE_PATHS_HPP

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "errors.hpp"
#include "request.hpp"

namespace lapis_prepare {

// "" or '/'-separated segments: none empty, "." or "..", no '\\', ':' or control character,
// none ending in '.' or ' ' or a reserved Windows name (CON, NUL, COM1, ...), not absolute,
// not into .lapis-vanilla/.
bool is_safe_target_dir(const std::string &dir);
// The longest file path, in bytes, lapis-core takes from an overlay (manifest `path` limit).
inline constexpr std::size_t kMaxOverlayPath = 240;
// Drops folders listed again ignoring ASCII case; the first spelling and the order are kept.
std::vector<std::string> dedupe_dirs(const std::vector<std::string> &dirs);
std::filesystem::path from_utf8(const std::string &text);
// Whether candidate is root or below it, component by component (ASCII case ignored on Windows).
bool is_within(const std::filesystem::path &root, const std::filesystem::path &candidate);
// stagingDir must be an absolute, existing folder, not installDir or inside it. root_out gets
// its canonical path.
std::optional<PrepareError> check_staging(const PrepareRequest &request,
                                          std::filesystem::path &root_out);
// An absolute path to a regular file that opens for reading.
bool icon_usable(const std::optional<std::string> &icon_path);

}  // namespace lapis_prepare

#endif
