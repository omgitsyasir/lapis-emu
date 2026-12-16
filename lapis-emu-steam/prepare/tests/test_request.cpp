// handle_line in-process: parse errors, method and params checks, ids, and the vendored
// sidecar/prepare fixtures' params.
#include <cstddef>
#include <string>
#include <variant>

#include "prepare_test_support.hpp"
#include "request.hpp"
#include "rpc.hpp"
#include "test_framework.hpp"

using namespace lapis_prepare;
using json = nlohmann::json;

namespace {

// ^[a-z0-9][a-z0-9._-]{0,63}$ without <regex>, which GCC 15 flags under -Werror.
bool is_data_code(const std::string &code) {
    if (code.empty() || code.size() > 64) return false;
    for (std::size_t i = 0; i < code.size(); ++i) {
        char ch = code[i];
        bool alnum = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
        if (!alnum && (i == 0 || (ch != '.' && ch != '_' && ch != '-'))) return false;
    }
    return true;
}

json answer(const std::string &line) {
    std::string response = handle_line(line, Log());
    CHECK(response.find('\n') == std::string::npos);
    json parsed = json::parse(response);
    CHECK(parsed["jsonrpc"] == "2.0");
    return parsed;
}

// The error of an answer, checked for the members every error has.
json error_of(const std::string &line, int rpc_code, const std::string &code) {
    json parsed = answer(line);
    REQUIRE(parsed.contains("error"));
    json error = parsed["error"];
    CHECK(error["code"] == rpc_code);
    CHECK(error["message"].is_string());
    CHECK(error["data"]["code"] == code);
    CHECK(error["data"]["retryable"].is_boolean());
    CHECK(is_data_code(error["data"]["code"].get<std::string>()));
    return parsed;
}

json prepare_with(json params) {
    return json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "prepare"}, {"params", params}};
}

json minimal_params() {
    return json{{"canonicalId", "steam:70"}, {"stagingDir", "/nowhere"}, {"targetDirs", {""}}};
}

json fixture_send(const char *name) {
    json fixture = prepare_test::load_json(std::string(LAPIS_PREPARE_FIXTURES_DIR) + "/" + name);
    return fixture["exchange"][0]["send"];
}

json fixture_expect(const char *name) {
    json fixture = prepare_test::load_json(std::string(LAPIS_PREPARE_FIXTURES_DIR) + "/" + name);
    return fixture["exchange"][1]["expect"];
}

}  // namespace

TEST_CASE(a_line_that_is_not_an_object_is_a_parse_error) {
    error_of("", -32700, "emulator.parse_error");
    error_of("not json", -32700, "emulator.parse_error");
    error_of("[1,2]", -32700, "emulator.parse_error");
    error_of("{\"jsonrpc\":\"2.0\",\"id\":1", -32700, "emulator.parse_error");
    CHECK(answer("").at("id") == 1);
}

TEST_CASE(only_prepare_is_known) {
    json describe = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "describe"}};
    error_of(describe.dump(), -32601, "emulator.unknown_method");
    error_of(R"({"jsonrpc":"2.0","id":1})", -32601, "emulator.unknown_method");
}

TEST_CASE(params_are_checked) {
    json no_params = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "prepare"}};
    error_of(no_params.dump(), -32602, "emulator.invalid_params");
    json params = minimal_params();
    params["targetDirs"] = "bin";
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
    params = minimal_params();
    params["achievements"] = json::array({{{"name", "No api name"}}});
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
    params = minimal_params();
    params["dlc"] = json::array({{{"canonicalId", "steam:1"}, {"owned", "yes"}}});
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
    params = minimal_params();
    params["storeIdentity"] = {{"platform", "steam"}, {"userId", 7}};
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
    params = minimal_params();
    params["language"] = 5;
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
    params = minimal_params();
    params["stats"] = json::object();
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
    params = minimal_params();
    params.erase("stagingDir");
    error_of(prepare_with(params).dump(), -32602, "emulator.invalid_params");
}

TEST_CASE(a_bad_app_id_is_refused) {
    json params = minimal_params();
    params["canonicalId"] = "steam:0";
    json parsed = error_of(prepare_with(params).dump(), -32000, "emulator.invalid_app_id");
    CHECK(parsed["error"]["data"]["retryable"] == false);
}

TEST_CASE(the_id_is_echoed) {
    json request = prepare_with(json::array());
    request["id"] = 7;
    CHECK(answer(request.dump())["id"] == 7);
    request["id"] = "x";
    CHECK(answer(request.dump())["id"] == "x");
    request.erase("id");
    CHECK(answer(request.dump())["id"] == 1);
    request["id"] = json::array();
    CHECK(answer(request.dump())["id"] == 1);
}

TEST_CASE(unknown_members_are_ignored) {
    json params = minimal_params();
    params["future"] = {{"x", 1}};
    params["achievements"] = json::array({{{"apiName", "A"}, {"unlockedAt", "2026"}, {"x", 1}}});
    params["storeIdentity"] = {{"platform", "steam"}, {"userId", "1"}, {"accountId", nullptr}};
    auto parsed = parse_request(params);
    REQUIRE(std::holds_alternative<PrepareRequest>(parsed));
    CHECK(std::get<PrepareRequest>(parsed).achievements.size() == 1);
}

TEST_CASE(the_fixtures_params_are_read) {
    for (const char *name : {"ok.json", "error.json"}) {
        json send = fixture_send(name);
        CHECK(send["method"] == "prepare");
        auto parsed = parse_request(send["params"]);
        REQUIRE(std::holds_alternative<PrepareRequest>(parsed));
        const PrepareRequest &request = std::get<PrepareRequest>(parsed);
        CHECK(request.canonical_id == "steam:70");
        CHECK(!request.target_dirs.empty());
    }
    const PrepareRequest ok = std::get<PrepareRequest>(parse_request(fixture_send("ok.json")["params"]));
    REQUIRE(ok.achievements.size() == 2);
    CHECK(ok.achievements[1].hidden);
    CHECK(ok.store_identity.has_value());
    CHECK(ok.language == std::optional<std::string>("en-US"));
}

TEST_CASE(our_errors_have_the_members_of_the_fixture_error) {
    json expected = fixture_expect("error.json");
    REQUIRE(expected.contains("error"));
    json ours = answer("");
    REQUIRE(ours.contains("error"));
    CHECK(ours["id"].type() == expected["id"].type());
    for (const auto &member : expected["error"].items()) {
        REQUIRE(ours["error"].contains(member.key()));
        CHECK(ours["error"][member.key()].type() == member.value().type());
    }
    for (const auto &member : expected["error"]["data"].items()) {
        REQUIRE(ours["error"]["data"].contains(member.key()));
        CHECK(ours["error"]["data"][member.key()].type() == member.value().type());
    }
    CHECK(fixture_expect("ok.json")["result"]["files"].is_array());
}

TEST_MAIN()
