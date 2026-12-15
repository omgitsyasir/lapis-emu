#include <chrono>
#include <string>

#include "codec.hpp"
#include "nlohmann/json.hpp"
#include "test_framework.hpp"

using namespace lapis::rpc;
using namespace lapis::rpc::detail;
using Json = nlohmann::json;
using Kind = Inbound::Kind;

namespace {

// The '> ' lines of lapis-core's protocol/v1/lapis-ipc.md.
bool same(const std::string& line, const char* example) {
    return line.find('\n') == std::string::npos && Json::parse(line) == Json::parse(example);
}

const std::string kToken = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

}  // namespace

TEST_CASE(requests_match_the_protocol_examples) {
    CHECK(same(hello_line(1, kToken),
               R"({"jsonrpc":"2.0","id":1,"method":"hello","params":{"token":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","protocolVersion":1}})"));
    CHECK(same(request_line(2, UserIdentity{"steam", "76561198000000000", "39734272", "Ada", "70"}),
               R"({"jsonrpc":"2.0","id":2,"method":"userIdentity","params":{"platform":"steam","userId":"76561198000000000","accountId":"39734272","displayName":"Ada","appId":"70"}})"));
    const std::chrono::system_clock::time_point at{std::chrono::seconds(1767323045)};
    CHECK(same(request_line(3, Achievement{"steam", "ACH_FIRST_BLOOD", at, std::nullopt}),
               R"({"jsonrpc":"2.0","id":3,"method":"achievementUnlocked","params":{"platform":"steam","apiName":"ACH_FIRST_BLOOD","unlockedAt":"2026-01-02T03:04:05Z"}})"));
    CHECK(same(request_line(4, Achievement{"steam", "ACH_COLLECTOR", std::nullopt, Progress{3, 10}}),
               R"({"jsonrpc":"2.0","id":4,"method":"achievementUnlocked","params":{"platform":"steam","apiName":"ACH_COLLECTOR","current":3,"max":10}})"));
    CHECK(same(request_line(5, RichPresence{"steam", "In the caves", {{"level", "3"}}}),
               R"({"jsonrpc":"2.0","id":5,"method":"richPresence","params":{"platform":"steam","status":"In the caves","fields":{"level":"3"}}})"));
    CHECK(same(request_line(6, SaveFlush{"steam"}),
               R"({"jsonrpc":"2.0","id":6,"method":"saveFlush","params":{"platform":"steam"}})"));
    CHECK(same(request_line(7, Suspend{"steam"}),
               R"({"jsonrpc":"2.0","id":7,"method":"suspendRequest","params":{"platform":"steam"}})"));
    const std::string stats = request_line(8, Stats{"steam", {{"kills", 42}, {"accuracy", 0.75}}});
    CHECK(same(stats,
               R"({"jsonrpc":"2.0","id":8,"method":"statsUpdated","params":{"platform":"steam","stats":{"kills":42,"accuracy":0.75}}})"));
    const Json values = Json::parse(stats)["params"]["stats"];
    CHECK(values["kills"].is_number_integer());
    CHECK(values["accuracy"].is_number_float());

    // A real stays a real, even when it is whole.
    const Json whole = Json::parse(request_line(9, Stats{"steam", {{"kills", 42.0}}}));
    CHECK(whole["params"]["stats"]["kills"].is_number_float());
    CHECK(whole["params"]["stats"]["kills"] == 42.0);
}

TEST_CASE(absent_values_are_left_out) {
    const Json identity = Json::parse(request_line(1, UserIdentity{"steam", "1", "", "", ""}));
    CHECK(identity["params"].size() == 2);
    CHECK(!identity["params"].contains("appId"));
    const Json presence = Json::parse(request_line(2, RichPresence{"steam", "", {}}));
    CHECK(presence["params"].size() == 1);
}

TEST_CASE(invalid_utf8_still_makes_json) {
    const std::string line = request_line(1, RichPresence{"steam", "a\xFF\xFE", {{"\xC0", "\n"}}});
    CHECK(line.find('\n') == std::string::npos);
    CHECK(!Json::parse(line, nullptr, false).is_discarded());
    CHECK(!Json::parse(hello_line(1, "\xFF"), nullptr, false).is_discarded());
}

TEST_CASE(results_and_errors) {
    const Inbound hello = parse_line(
        R"({"jsonrpc":"2.0","id":1,"result":{"protocolVersion":1,"gameId":"6f1c2f0e-8a57-4a1c-9b55-0d8f4a2b7c11"}})");
    CHECK(hello.kind == Kind::Result && hello.id == 1u && hello.protocol_version == 1);
    CHECK(hello.game_id == "6f1c2f0e-8a57-4a1c-9b55-0d8f4a2b7c11");

    const Inbound limited = parse_line(
        R"({"jsonrpc":"2.0","id":8,"error":{"code":-32000,"message":"ipc.rateLimited","data":{"code":"ipc.rateLimited"}}})");
    CHECK(limited.kind == Kind::Error && limited.id == 8u);
    CHECK(limited.error_code == "ipc.rateLimited");

    const Inbound params =
        parse_line(R"({"jsonrpc":"2.0","id":2,"error":{"code":-32602,"message":"invalid params"}})");
    CHECK(params.kind == Kind::Error && params.error_code == "-32602");

    const Inbound unreadable = parse_line(
        R"({"jsonrpc":"2.0","id":null,"error":{"code":-32700,"message":"parse error"}})");
    CHECK(unreadable.kind == Kind::Error && !unreadable.id);
}

TEST_CASE(notifications) {
    const Inbound unlocked = parse_line(
        R"({"jsonrpc":"2.0","method":"achievementUnlocked","params":{"apiName":"ACH_FIRST_BLOOD","unlockedAt":"2026-01-02T03:04:05Z"}})");
    CHECK(unlocked.kind == Kind::Notification);
    CHECK(unlocked.notification.type == Notification::Type::AchievementUnlocked);
    CHECK(unlocked.notification.api_name == "ACH_FIRST_BLOOD");
    CHECK(unlocked.notification.unlocked_at == "2026-01-02T03:04:05Z");

    const Inbound suspended = parse_line(R"({"jsonrpc":"2.0","method":"suspended","params":{}})");
    CHECK(suspended.kind == Kind::Notification);
    CHECK(suspended.notification.type == Notification::Type::Suspended);
    const Inbound resumed = parse_line(R"({"jsonrpc":"2.0","method":"resumed","params":{}})");
    CHECK(resumed.notification.type == Notification::Type::Resumed);
}

TEST_CASE(anything_else_is_ignored) {
    for (const char* line : {
             "", "garbage", "[]", "42", "{}", R"([{"jsonrpc":"2.0","id":1,"result":{}}])",
             R"({"id":1,"result":{}})", R"({"jsonrpc":2,"id":1,"result":{}})",
             R"({"jsonrpc":"2.0","id":"1","result":{}})", R"({"jsonrpc":"2.0","id":-1,"result":{}})",
             R"({"jsonrpc":"2.0","id":1,"result":5})", R"({"jsonrpc":"2.0","id":null,"result":{}})",
             R"({"jsonrpc":"2.0","id":1,"method":"suspended"})",
             R"({"jsonrpc":"2.0","method":"other","params":{}})",
             R"({"jsonrpc":"2.0","method":"achievementUnlocked","params":{"apiName":3}})",
             R"({"jsonrpc":"2.0","method":"achievementUnlocked"})",
         }) {
        CHECK(parse_line(line).kind == Kind::Ignore);
    }
    CHECK(parse_line(std::string(60000, '[')).kind == Kind::Ignore);
    CHECK(parse_line(std::string(30000, '[') + std::string(30000, ']')).kind == Kind::Ignore);
}

TEST_MAIN()
