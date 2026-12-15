#include "codec.hpp"

#include <utility>

#include "nlohmann/json.hpp"
#include "sanitize.hpp"

namespace lapis::rpc::detail {
namespace {

using Json = nlohmann::json;

// Bytes that are not UTF-8 must neither throw nor make the line unreadable.
std::string encode(std::uint64_t id, const char* method, Json params) {
    const Json request = {
        {"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}};
    return request.dump(-1, ' ', false, Json::error_handler_t::replace);
}

struct Encoder {
    std::uint64_t id;

    std::string operator()(const UserIdentity& identity) const {
        Json params = {{"platform", identity.platform}, {"userId", identity.user_id}};
        if (!identity.account_id.empty()) {
            params["accountId"] = identity.account_id;
        }
        if (!identity.display_name.empty()) {
            params["displayName"] = identity.display_name;
        }
        if (!identity.app_id.empty()) {
            params["appId"] = identity.app_id;
        }
        return encode(id, "userIdentity", std::move(params));
    }

    std::string operator()(const Achievement& achievement) const {
        Json params = {{"platform", achievement.platform}, {"apiName", achievement.api_name}};
        if (achievement.unlocked_at) {
            std::string at = format_rfc3339(*achievement.unlocked_at);
            if (!at.empty()) {
                params["unlockedAt"] = std::move(at);
            }
        }
        if (achievement.progress) {
            params["current"] = achievement.progress->current;
            params["max"] = achievement.progress->max;
        }
        return encode(id, "achievementUnlocked", std::move(params));
    }

    std::string operator()(const RichPresence& presence) const {
        Json params = {{"platform", presence.platform}};
        if (!presence.status.empty()) {
            params["status"] = presence.status;
        }
        if (!presence.fields.empty()) {
            params["fields"] = presence.fields;
        }
        return encode(id, "richPresence", std::move(params));
    }

    std::string operator()(const Stats& s) const {
        Json stats = Json::object();
        for (const auto& [name, value] : s.values) {
            if (value.kind == StatValue::Kind::Integer) {
                stats[name] = value.integer;
            } else {
                stats[name] = value.real;
            }
        }
        return encode(id, "statsUpdated", {{"platform", s.platform}, {"stats", std::move(stats)}});
    }

    std::string operator()(const SaveFlush& flush) const {
        return encode(id, "saveFlush", {{"platform", flush.platform}});
    }

    std::string operator()(const Suspend& suspend) const {
        return encode(id, "suspendRequest", {{"platform", suspend.platform}});
    }
};

std::string text_member(const Json& object, const char* name) {
    const auto found = object.find(name);
    if (found == object.end() || !found->is_string()) {
        return {};
    }
    return found->get<std::string>();
}

std::string error_code(const Json& error) {
    if (!error.is_object()) {
        return "unknown";
    }
    const auto data = error.find("data");
    if (data != error.end() && data->is_object()) {
        std::string code = text_member(*data, "code");
        if (!code.empty()) {
            return code;
        }
    }
    const auto code = error.find("code");
    if (code != error.end() && code->is_number_integer()) {
        return std::to_string(code->get<std::int64_t>());
    }
    return "unknown";
}

void read_notification(const Json& object, Inbound& inbound) {
    const std::string method = text_member(object, "method");
    if (method == "suspended") {
        inbound.notification.type = Notification::Type::Suspended;
    } else if (method == "resumed") {
        inbound.notification.type = Notification::Type::Resumed;
    } else if (method == "achievementUnlocked") {
        const auto params = object.find("params");
        if (params == object.end() || !params->is_object()) {
            return;
        }
        inbound.notification.type = Notification::Type::AchievementUnlocked;
        inbound.notification.api_name = text_member(*params, "apiName");
        inbound.notification.unlocked_at = text_member(*params, "unlockedAt");
        if (inbound.notification.api_name.empty()) {
            return;
        }
    } else {
        return;
    }
    inbound.kind = Inbound::Kind::Notification;
}

void read_response(const Json& object, const Json& id, Inbound& inbound) {
    if (id.is_number_unsigned()) {
        inbound.id = id.get<std::uint64_t>();
    } else if (!id.is_null()) {
        return;  // not one of ours
    }
    const auto error = object.find("error");
    if (error != object.end()) {
        inbound.error_code = error_code(*error);
        inbound.kind = Inbound::Kind::Error;
        return;
    }
    const auto result = object.find("result");
    if (result == object.end() || !result->is_object() || !inbound.id) {
        return;
    }
    const auto version = result->find("protocolVersion");
    if (version != result->end() && version->is_number_integer()) {
        inbound.protocol_version = version->get<std::int64_t>();
    }
    inbound.game_id = text_member(*result, "gameId");
    inbound.kind = Inbound::Kind::Result;
}

}  // namespace

std::string hello_line(std::uint64_t id, std::string_view token) {
    return encode(id, "hello", {{"token", std::string(token)}, {"protocolVersion", 1}});
}

std::string request_line(std::uint64_t id, const Message& message) {
    return std::visit(Encoder{id}, message);
}

Inbound parse_line(std::string_view line) {
    Inbound inbound;
    const Json object = Json::parse(line.begin(), line.end(), nullptr, false);
    if (!object.is_object() || text_member(object, "jsonrpc") != "2.0") {
        return inbound;
    }
    const auto id = object.find("id");
    const bool has_method = object.contains("method");
    if (id == object.end() && has_method) {
        read_notification(object, inbound);
    } else if (id != object.end() && !has_method) {
        read_response(object, *id, inbound);
    }
    return inbound;
}

}  // namespace lapis::rpc::detail
