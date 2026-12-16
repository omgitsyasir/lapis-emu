#include "request.hpp"

namespace lapis_prepare {
namespace {

using json = nlohmann::json;

// Thrown inside this file only; parse_request turns it into emulator.invalid_params.
struct Invalid {
    std::string message;
};

[[noreturn]] void fail(const std::string &message) { throw Invalid{message}; }

std::string required_string(const json &object, const char *key, const std::string &where) {
    auto it = object.find(key);
    if (it == object.end() || !it->is_string()) {
        fail(where + key + " is not a string");
    }
    return it->get<std::string>();
}

std::optional<std::string> optional_string(const json &object, const char *key,
                                           const std::string &where) {
    auto it = object.find(key);
    if (it == object.end() || it->is_null()) {
        return std::nullopt;
    }
    if (!it->is_string()) {
        fail(where + key + " is not a string or null");
    }
    return it->get<std::string>();
}

bool optional_bool(const json &object, const char *key, const std::string &where) {
    auto it = object.find(key);
    if (it == object.end() || it->is_null()) {
        return false;
    }
    if (!it->is_boolean()) {
        fail(where + key + " is not a boolean or null");
    }
    return it->get<bool>();
}

// The entries of an optional array member, each an object.
std::vector<const json *> objects(const json &params, const char *key) {
    std::vector<const json *> entries;
    auto it = params.find(key);
    if (it == params.end()) {
        return entries;
    }
    if (!it->is_array()) {
        fail(std::string(key) + " is not an array");
    }
    for (const json &entry : *it) {
        if (!entry.is_object()) {
            fail(std::string("an entry of ") + key + " is not an object");
        }
        entries.push_back(&entry);
    }
    return entries;
}

std::string non_empty(std::string value, const std::string &what) {
    if (value.empty()) {
        fail(what + " is empty");
    }
    return value;
}

std::vector<std::string> target_dirs(const json &params) {
    auto it = params.find("targetDirs");
    if (it == params.end() || !it->is_array()) {
        fail("targetDirs is not an array of strings");
    }
    std::vector<std::string> dirs;
    for (const json &dir : *it) {
        if (!dir.is_string()) {
            fail("targetDirs is not an array of strings");
        }
        dirs.push_back(dir.get<std::string>());
    }
    return dirs;
}

std::optional<StoreIdentity> store_identity(const json &params) {
    auto it = params.find("storeIdentity");
    if (it == params.end() || it->is_null()) {
        return std::nullopt;
    }
    if (!it->is_object()) {
        fail("storeIdentity is not an object or null");
    }
    StoreIdentity identity;
    identity.platform = optional_string(*it, "platform", "storeIdentity.").value_or("");
    identity.user_id = required_string(*it, "userId", "storeIdentity.");
    identity.display_name = optional_string(*it, "displayName", "storeIdentity.");
    return identity;
}

PrepareRequest read(const json &params) {
    PrepareRequest request;
    request.canonical_id = required_string(params, "canonicalId", "");
    request.staging_dir = required_string(params, "stagingDir", "");
    request.install_dir = optional_string(params, "installDir", "");
    request.target_dirs = target_dirs(params);
    for (const json *entry : objects(params, "achievements")) {
        Achievement achievement;
        achievement.api_name =
            non_empty(required_string(*entry, "apiName", "achievement."), "achievement.apiName");
        achievement.name = optional_string(*entry, "name", "achievement.");
        achievement.description = optional_string(*entry, "description", "achievement.");
        achievement.hidden = optional_bool(*entry, "hidden", "achievement.");
        achievement.icon_path = optional_string(*entry, "iconPath", "achievement.");
        request.achievements.push_back(std::move(achievement));
    }
    for (const json *entry : objects(params, "dlc")) {
        Dlc dlc;
        dlc.canonical_id = required_string(*entry, "canonicalId", "dlc.");
        dlc.name = optional_string(*entry, "name", "dlc.");
        optional_string(*entry, "storeId", "dlc.");  // checked, not needed
        dlc.owned = optional_bool(*entry, "owned", "dlc.");
        request.dlc.push_back(std::move(dlc));
    }
    for (const json *entry : objects(params, "stats")) {
        Stat stat;
        stat.api_name = non_empty(required_string(*entry, "apiName", "stat."), "stat.apiName");
        stat.type = required_string(*entry, "type", "stat.");
        auto value = entry->find("default");
        if (value != entry->end()) {
            stat.default_value = *value;
        }
        request.stats.push_back(std::move(stat));
    }
    request.language = optional_string(params, "language", "");
    request.store_identity = store_identity(params);
    return request;
}

}  // namespace

std::variant<PrepareRequest, PrepareError> parse_request(const nlohmann::json &params) {
    if (!params.is_object()) {
        return invalid_params("params is not an object");
    }
    try {
        return read(params);
    } catch (const Invalid &invalid) {
        return invalid_params(invalid.message);
    }
}

}  // namespace lapis_prepare
