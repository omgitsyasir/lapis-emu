// The params of a `prepare` call that the program reads. Members it does not know are ignored.
#ifndef LAPIS_PREPARE_REQUEST_HPP
#define LAPIS_PREPARE_REQUEST_HPP

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "errors.hpp"
#include "nlohmann/json.hpp"

namespace lapis_prepare {

struct Achievement {
    std::string api_name;
    std::optional<std::string> name;
    std::optional<std::string> description;
    bool hidden = false;
    std::optional<std::string> icon_path;  // absolute, UTF-8
};

struct Dlc {
    std::string canonical_id;
    std::optional<std::string> name;
    bool owned = false;
};

struct Stat {
    std::string api_name;
    std::string type;
    nlohmann::json default_value;  // null when absent
};

struct StoreIdentity {
    std::string platform;
    std::string user_id;
    std::optional<std::string> display_name;
};

struct PrepareRequest {
    std::string canonical_id;
    std::optional<std::string> install_dir;
    std::string staging_dir;
    std::vector<std::string> target_dirs;
    std::vector<Achievement> achievements;
    std::vector<Dlc> dlc;
    std::vector<Stat> stats;
    std::optional<std::string> language;
    std::optional<StoreIdentity> store_identity;
};

// emulator.invalid_params when a member has the wrong type. Messages name members, never values.
std::variant<PrepareRequest, PrepareError> parse_request(const nlohmann::json &params);

}  // namespace lapis_prepare

#endif
