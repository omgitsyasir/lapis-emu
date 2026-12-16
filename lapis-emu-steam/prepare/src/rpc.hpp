// The JSON-RPC side of the prepare program: one request line in, one response line out.
#ifndef LAPIS_PREPARE_RPC_HPP
#define LAPIS_PREPARE_RPC_HPP

#include <string>
#include <vector>

#include "errors.hpp"
#include "nlohmann/json.hpp"

namespace lapis_prepare {

// The response line (no newline) to a request line. Never throws: every failure is an error
// response.
std::string handle_line(const std::string &line, const Log &log) noexcept;

std::string error_line(const nlohmann::json &id, const PrepareError &error);
std::string result_line(const nlohmann::json &id, const std::vector<std::string> &files);

}  // namespace lapis_prepare

#endif
