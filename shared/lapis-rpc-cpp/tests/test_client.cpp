#include <cstdlib>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "client_harness.hpp"

using namespace harness;
using namespace lapis::rpc;

namespace {

void set_variable(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());  // an empty value removes it
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

Config from(const std::string& endpoint, const std::string& token) {
    set_variable("LAPIS_IPC_ENDPOINT", endpoint);
    set_variable("LAPIS_IPC_TOKEN", token);
    return Config::from_environment();
}

#ifdef _WIN32
const std::string kGood = "\\\\.\\PIPE\\lapis-abc";
const std::vector<std::string> kBad = {
    "\\\\server\\pipe\\lapis", "\\\\.\\pipe\\", "\\\\.\\pipe\\a\\b", "\\\\.\\pipe\\a/..",
    "lapis", "C:\\lapis"};
#else
const std::string kGood = "/tmp/lapis.sock";
const std::vector<std::string> kBad = {"lapis.sock", "./lapis.sock", "/" + std::string(200, 'a')};
#endif

}  // namespace

TEST_CASE(environment_must_name_a_local_endpoint_and_a_token) {
    CHECK(from(kGood, kToken).valid());
    CHECK(from(kGood, kToken).endpoint == kGood);
    CHECK(from(kGood, kToken).token == kToken);
    CHECK(from(kGood, std::string(512, 't')).valid());
    CHECK(!from(kGood, std::string(513, 't')).valid());
    CHECK(!from(kGood, "").valid());
    CHECK(!from("", kToken).valid());
    CHECK(from("", kToken).token.empty());
    for (const std::string& endpoint : kBad) {
        CHECK(!from(endpoint, kToken).valid());
        CHECK(!(Config{endpoint, kToken}.valid()));
    }
    from("", "");
}

TEST_CASE(without_a_config_every_call_does_nothing) {
    Client client{Config{}};
    CHECK(client.state() == State::Disabled);
    CHECK(!client.start());
    CHECK(!client.user_identity({"steam", "1", "", "", ""}));
    CHECK(!client.achievement_unlocked(unlock("A")));
    CHECK(!client.rich_presence({"steam", "x", {}}));
    CHECK(!client.stats_updated({"steam", {{"kills", 1}}}));
    CHECK(!client.save_flush("steam"));
    CHECK(!client.suspend_request("steam"));
    Notification notification;
    CHECK(!client.poll_notification(notification));
    CHECK(client.game_id().empty());
    client.stop();
    CHECK(client.state() == State::Disabled);
    CHECK(client.diagnostics().sent == 0);
}

TEST_CASE(hello_comes_first_and_alone) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    CHECK(client.save_flush("steam"));  // queued before start()
    REQUIRE(client.start());
    CHECK(client.start());
    REQUIRE(server.accept());
    const Json hello = next(server);
    REQUIRE(hello.is_object());
    CHECK(hello["method"] == "hello");
    CHECK(hello["params"]["token"] == kToken);
    CHECK(hello["params"]["protocolVersion"] == 1);
    CHECK(client.achievement_unlocked(unlock("A")));
    CHECK(!client.suspend_request("steam"));  // not connected yet
    CHECK(!server.read_line(milliseconds(300)));
    CHECK(client.state() == State::Connecting);
    CHECK(client.game_id().empty());

    answer(server, hello, hello_result());
    const Json first = next(server);
    REQUIRE(first.is_object());
    CHECK(first["method"] == "saveFlush");
    CHECK(!server.read_line(milliseconds(200)));  // one request at a time
    answer(server, first);
    CHECK(next(server).value("method", "") == "achievementUnlocked");
    CHECK(client.state() == State::Connected);
    CHECK(client.game_id() == kGameId);
}

TEST_CASE(each_call_reaches_the_server) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    CHECK(client.user_identity({"Steam", "765", "39", "Ada", "70"}));
    CHECK(client.achievement_unlocked(unlock("ACH")));
    CHECK(client.rich_presence({"steam", "Here", {{"level", "3"}}}));
    CHECK(client.stats_updated({"steam", {{"kills", 42}, {"accuracy", 0.75}}}));
    CHECK(client.save_flush("steam"));
    CHECK(client.suspend_request("steam"));
    CHECK(!client.save_flush("no such platform"));
    CHECK(!client.user_identity({"steam", "a/b", "", "", ""}));
    CHECK(!client.stats_updated({"steam", {{"", 1}}}));

    std::set<std::string> methods;
    std::set<std::uint64_t> ids;
    for (int i = 0; i < 6; ++i) {
        const Json request = next(server);
        REQUIRE(request.is_object());
        CHECK(request["params"]["platform"] == "steam");
        if (request["method"] == "userIdentity") {
            CHECK(request["params"]["appId"] == "70");
        } else if (request["method"] == "statsUpdated") {
            CHECK(request["params"]["stats"] == (Json{{"kills", 42}, {"accuracy", 0.75}}));
        }
        methods.insert(request["method"].get<std::string>());
        ids.insert(request["id"].get<std::uint64_t>());
        answer(server, request);
    }
    CHECK((methods == std::set<std::string>{"userIdentity", "achievementUnlocked", "richPresence",
                                            "saveFlush", "suspendRequest", "statsUpdated"}));
    CHECK(ids.size() == 6);
    CHECK(eventually([&] { return client.diagnostics().sent == 6; }));
    CHECK(client.diagnostics().dropped == 0);
}

TEST_CASE(notifications_are_polled_and_bounded) {
    mock::Server server(mock::unique_endpoint());
    Options options = quick();
    options.max_notifications = 3;
    Client client(config_for(server), options);
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    server.send(R"({"jsonrpc":"2.0","method":"resumed","params":{}})");
    server.send(
        R"({"jsonrpc":"2.0","method":"achievementUnlocked","params":{"apiName":"A","unlockedAt":"2026-01-02T03:04:05Z"}})");
    server.send(R"({"jsonrpc":"2.0","method":"suspended","params":{}})");
    server.send(R"({"jsonrpc":"2.0","method":"resumed","params":{}})");
    // A request after them shows that all four have been read.
    CHECK(client.save_flush("steam"));
    answer(server, next(server));
    CHECK(eventually([&] { return client.diagnostics().sent == 1; }));

    Notification notification;
    REQUIRE(client.poll_notification(notification));
    CHECK(notification.type == Notification::Type::AchievementUnlocked);
    CHECK(notification.api_name == "A");
    CHECK(notification.unlocked_at == "2026-01-02T03:04:05Z");
    REQUIRE(client.poll_notification(notification));
    CHECK(notification.type == Notification::Type::Suspended);
    REQUIRE(client.poll_notification(notification));
    CHECK(notification.type == Notification::Type::Resumed);
    CHECK(!client.poll_notification(notification));
}

TEST_CASE(stop_sends_what_is_queued) {
    mock::Server server(mock::unique_endpoint());
    Options options = quick();
    options.stop_flush = milliseconds(3000);
    options.stop_wait = milliseconds(5000);
    Client client(config_for(server), options);
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    CHECK(client.rich_presence({"steam", "one", {}}));
    const Json first = next(server);
    REQUIRE(first.is_object());
    CHECK(client.rich_presence({"steam", "two", {}}));  // would wait for its turn
    CHECK(client.achievement_unlocked(unlock("A")));
    CHECK(client.achievement_unlocked(unlock("B")));

    int received = 0;
    std::thread engine([&] {
        answer(server, first);
        for (Json request = next(server); request.is_object(); request = next(server)) {
            ++received;
            answer(server, request);
        }
    });
    const auto took = time_of([&] { client.stop(); });
    engine.join();
    CHECK(received == 3);
    CHECK(took < milliseconds(2500));
    CHECK(client.state() == State::Stopped);
    CHECK(client.diagnostics().sent == 4);
    CHECK(!client.save_flush("steam"));
    CHECK(!client.start());
    client.stop();
}

TEST_MAIN()
