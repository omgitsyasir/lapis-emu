// One `prepare` run: checks, plans and writes the steam_settings/ files.
#ifndef LAPIS_PREPARE_PREPARE_HPP
#define LAPIS_PREPARE_PREPARE_HPP

#include <cstddef>
#include <string>
#include <variant>
#include <vector>

#include "errors.hpp"
#include "request.hpp"

namespace lapis_prepare {

// The longest stdout line of a prepare, without its newline (lapis-extension-sidecar.md).
inline constexpr std::size_t kMaxResultLine = 1024 * 1024;

// The files written, relative to stagingDir, or the error to answer with. Nothing is written
// before every check passed.
std::variant<std::vector<std::string>, PrepareError> run_prepare(const PrepareRequest &request,
                                                                 const Log &log);

}  // namespace lapis_prepare

#endif
