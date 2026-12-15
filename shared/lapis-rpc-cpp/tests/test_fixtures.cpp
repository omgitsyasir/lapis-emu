// lapis-core's conformance fixtures (vendored in tests/fixtures, see SOURCE.txt) against this
// client: its lines equal the fixtures' sends, it reads every expect, and a fake engine that
// plays a fixture step by step gets exactly the exchange it shows.
//
// Fixture ids start at 0; this client numbers hello 1 and requests from 2, so a replay maps
// the fixture's ids to the client's instead of requiring equal ones.
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "client_harness.hpp"
#include "codec.hpp"
#include "outbox.hpp"
#include "sanitize.hpp"

using namespace harness;
using namespace lapis::rpc;
using namespace lapis::rpc::detail;

namespace {

const std::string kFixtureToken = "fixture-token";

std::string read_file(const std::string& rel) {
    std::ifstream file(std::string(LAPIS_RPC_FIXTURES_DIR) + "/" + rel, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// The ipc fixtures SOURCE.txt lists.
std::vector<std::string> vendored() {
    std::vector<std::string> names;
    std::istringstream source(read_file("SOURCE.txt"));
    for (std::string line; std::getline(source, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.rfind("ipc/", 0) == 0) {
            names.push_back(line);
        }
    }
    return names;
}

Json fixture(const std::string& name) {
    return Json::parse(read_file("ipc/" + name + ".json"), nullptr, false);
}

// The n-th step of `kind` ("send" or "expect") of a fixture.
Json step(const Json& f, const char* kind, std::size_t n) {
    for (const Json& s : f["exchange"]) {
        if (s.contains(kind) && n-- == 0) {
            return s[kind];
        }
    }
    return Json();
}

Json without_id(Json message) {
    message.erase("id");
    return message;
}

// Equal as JSON values, the ids left aside.
bool same_line(const std::string& line, const Json& expected) {
    const Json got = Json::parse(line, nullptr, false);
    return got.is_object() && without_id(got) == without_id(expected);
}

UserIdentity ada() {
    return UserIdentity{"steam", "76561198000000000", "39734272", "Ada", "70"};
}

Stats kills_and_accuracy() {
    return Stats{"steam", {{"kills", 42}, {"accuracy", 0.75}}};
}

Stats one_too_many() {
    return Stats{"steam", {{"STAT_10001", 1}}};
}

}  // namespace

TEST_CASE(vendored_fixtures_are_readable) {
    const auto names = vendored();
    CHECK(names.size() >= 9);
    for (const std::string& rel : names) {
        const Json f = Json::parse(read_file(rel), nullptr, false);
        REQUIRE(f.is_object());
        CHECK(f.value("direction", "") == "game-engine");
        REQUIRE(f["exchange"].is_array());
        for (const Json& s : f["exchange"]) {
            CHECK(s.size() == 1);
            CHECK((s.contains("send") || s.contains("expect") || s.contains("expectClosed")));
        }
    }
}

TEST_CASE(client_lines_equal_fixture_sends) {
    const Json hello = step(fixture("hello-ok"), "send", 0);
    CHECK(Json::parse(hello_line(0, kFixtureToken)) == hello);

    UserIdentity identity = ada();
    REQUIRE(sanitize(identity));
    CHECK(Json::parse(request_line(1, identity)) == step(fixture("user-identity-ok"), "send", 1));

    Stats stats = kills_and_accuracy();
    REQUIRE(sanitize(stats));
    CHECK(Json::parse(request_line(1, stats)) == step(fixture("stats-updated-ok"), "send", 1));

    Stats too_many = one_too_many();
    REQUIRE(sanitize(too_many));
    CHECK(Json::parse(request_line(1, too_many)) ==
          step(fixture("stats-updated-too-many-stats"), "send", 1));
}

TEST_CASE(the_client_never_sends_what_the_engine_refuses) {
    // An invalid appId is left out rather than refused.
    const Json bad = step(fixture("user-identity-bad-app-id"), "send", 1);
    const Json& params = bad["params"];
    UserIdentity identity{params["platform"].get<std::string>(), params["userId"].get<std::string>(),
                          "", "", params["appId"].get<std::string>()};
    REQUIRE(sanitize(identity));
    Json expected = bad;
    expected["params"].erase("appId");
    CHECK(Json::parse(request_line(1, identity)) == expected);

    // More than 100 entries go in several calls.
    const Json entries = step(fixture("stats-updated-too-many-entries"), "send", 1);
    REQUIRE(entries["params"]["stats"].size() == 101);
    Stats many{"steam", {}};
    for (const auto& [name, value] : entries["params"]["stats"].items()) {
        many.values[name] = value.get<std::int64_t>();
    }
    REQUIRE(sanitize(many));
    Outbox outbox(16, milliseconds(1000), milliseconds(1000));
    outbox.push(many);
    std::vector<std::size_t> sizes;
    Json sent = Json::object();
    while (const auto batch = outbox.take(Clock::time_point{}, true)) {
        const Json line = Json::parse(request_line(1, *batch));
        sizes.push_back(line["params"]["stats"].size());
        sent.update(line["params"]["stats"]);
    }
    CHECK((sizes == std::vector<std::size_t>{100, 1}));
    CHECK(sent == entries["params"]["stats"]);

    // No C++ value becomes a string; what is not a finite number is not sent.
    CHECK(step(fixture("stats-updated-not-a-number"), "send", 1)["params"]["stats"]["kills"].is_string());
    Stats nan{"steam", {{"kills", std::numeric_limits<double>::quiet_NaN()}}};
    CHECK(!sanitize(nan));
}

TEST_CASE(engine_lines_parse) {
    for (const std::string& rel : vendored()) {
        const Json f = Json::parse(read_file(rel), nullptr, false);
        for (const Json& s : f["exchange"]) {
            if (!s.contains("expect")) {
                continue;
            }
            const Json& message = s["expect"];
            const Inbound inbound = parse_line(message.dump());
            if (message.contains("result")) {
                CHECK(inbound.kind == Inbound::Kind::Result);
                CHECK(inbound.id == message["id"].get<std::uint64_t>());
            } else if (message.contains("error")) {
                const Json& error = message["error"];
                const std::string code = error.contains("data")
                                             ? error["data"]["code"].get<std::string>()
                                             : std::to_string(error["code"].get<std::int64_t>());
                CHECK(inbound.kind == Inbound::Kind::Error);
                CHECK(inbound.id == message["id"].get<std::uint64_t>());
                CHECK(inbound.error_code == code);
            } else {
                CHECK(inbound.kind == Inbound::Kind::Notification);
            }
        }
    }
    const Inbound hello = parse_line(step(fixture("hello-ok"), "expect", 0).dump());
    CHECK(hello.protocol_version == 1);
    CHECK(hello.game_id == "00000000-0000-4000-8000-000000000001");
    CHECK(parse_line(step(fixture("method-not-found"), "expect", 1).dump()).error_code == "-32601");
    CHECK(parse_line(step(fixture("user-identity-bad-app-id"), "expect", 1).dump()).error_code ==
          "-32602");
    CHECK(parse_line(step(fixture("stats-updated-too-many-stats"), "expect", 1).dump())
              .error_code == "ipc.tooManyStats");
}

namespace {

// Plays `name` as the engine against a client that `feed` gives its input.
void replay(const std::string& name, const std::function<void(Client&)>& feed) {
    std::printf("  %s\n", name.c_str());
    const Json f = fixture(name);
    REQUIRE(f.is_object());
    mock::Server server(mock::unique_endpoint());
    Client client(Config{server.endpoint(), kFixtureToken}, quick());
    feed(client);
    REQUIRE(client.start());
    REQUIRE(server.accept());
    std::map<std::uint64_t, Json> ids;  // fixture id -> the client's
    for (const Json& s : f["exchange"]) {
        if (s.contains("send")) {
            const auto line = server.read_line();
            REQUIRE(line.has_value());
            CHECK(same_line(*line, s["send"]));
            const Json got = Json::parse(*line);
            REQUIRE(got["id"].is_number_unsigned());
            ids[s["send"]["id"].get<std::uint64_t>()] = got["id"];
        } else if (s.contains("expect")) {
            Json message = s["expect"];
            if (message.contains("id")) {
                REQUIRE(ids.count(message["id"].get<std::uint64_t>()) == 1);
                message["id"] = ids[message["id"].get<std::uint64_t>()];
            }
            REQUIRE(server.send(message.dump()));
        } else {
            server.close();
        }
    }
    CHECK(eventually([&] { return client.state() == State::Connected; }));
    std::uint64_t results = 0;
    std::string refused;  // the code of the last error, as the client keeps it
    for (const Json& s : f["exchange"]) {
        if (s.contains("expect") && s["expect"].contains("result")) {
            ++results;
        } else if (s.contains("expect") && s["expect"].contains("error")) {
            refused = s["expect"]["error"]["data"]["code"].get<std::string>();
        }
    }
    // hello's result is not counted in sent.
    CHECK(eventually([&] { return client.diagnostics().sent == results - 1; }));
    if (!refused.empty()) {
        CHECK(eventually([&] { return client.diagnostics().last_error_code == refused; }));
        CHECK(client.diagnostics().dropped >= 1);
    }
}

}  // namespace

TEST_CASE(fixtures_replay_against_the_client) {
    replay("hello-ok", [](Client&) {});
    replay("user-identity-ok", [](Client& client) { CHECK(client.user_identity(ada())); });
    replay("stats-updated-ok",
           [](Client& client) { CHECK(client.stats_updated(kills_and_accuracy())); });

    replay("stats-updated-too-many-stats", [](Client& client) {
        CHECK(client.stats_updated(one_too_many()));
    });
}

TEST_MAIN()
