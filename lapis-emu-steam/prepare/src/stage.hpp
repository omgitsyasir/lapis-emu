// Writes planned files into the staging folder, refusing links and anything outside it.
#ifndef LAPIS_PREPARE_STAGE_HPP
#define LAPIS_PREPARE_STAGE_HPP

#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "errors.hpp"
#include "steam_settings.hpp"

namespace lapis_prepare {

// The relative paths written, in order, or the first error. Files already written are left:
// the engine empties and removes the staging folder.
std::variant<std::vector<std::string>, PrepareError> write_planned(
    const std::filesystem::path &root, const std::vector<PlannedFile> &files);

}  // namespace lapis_prepare

#endif
