// The bridge against a mock engine, set up through the environment as in a game.
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "lapis_bridge.h"
#include "lapis_harness.hpp"

using namespace harness;

namespace {

constexpr std::uint64_t kSteamId = 76561198000000001ULL;

void every_hook()
{
    lapis_bridge::on_achievement_unlocked("ACH_ONE");
    lapis_bridge::on_achievement_progress("ACH_TWO", 1, 10);
    lapis_bridge::on_presence_set("status", "In the caves");
    lapis_bridge::on_presence_set(nullptr, "x");
    lapis_bridge::on_presence_set("level", nullptr);
    lapis_bridge::on_presence_removed("status");
    lapis_bridge::on_presence_removed(nullptr);
    lapis_bridge::on_presence_cleared();
    lapis_bridge::on_saves_written();
    lapis_bridge::on_stat_changed("stat_kills", int32_t{1});
    lapis_bridge::on_stat_changed("stat_accuracy", 0.5f);
    lapis_bridge::apply_inbound([](const std::string &) { CHECK(!"nothing was received"); });
}

// Starts the bridge against `server` and takes it through its identity.
void join(mock::Server &server)
{
    set_lapis(server.endpoint(), kToken);
    lapis_bridge::start(480, kSteamId, "Ada");
    greet(server);
    request(server, "userIdentity");
}

void notify_unlock(mock::Server &server, const std::string &name)
{
    const Json params = {{"apiName", name}, {"unlockedAt", "2026-01-02T03:04:05Z"}};
    server.send(Json{{"jsonrpc", "2.0"}, {"method", "achievementUnlocked"}, {"params", params}}.dump());
}

}  // namespace

TEST_CASE(without_lapis_every_hook_does_nothing)
{
    mock::Server server(mock::unique_endpoint());
    const std::string endpoints[] = {"", server.endpoint()};
    for (const std::string &endpoint : endpoints) {
        set_lapis(endpoint, "");  // a token is needed as well
        lapis_bridge::start(480, kSteamId, "Ada");
        every_hook();
        CHECK(!server.accept(milliseconds(300)));
        lapis_bridge::stop();
    }
}

TEST_CASE(an_endpoint_that_is_not_local_is_ignored)
{
    set_lapis("lapis", kToken);
    lapis_bridge::start(480, kSteamId, "Ada");
    every_hook();
    lapis_bridge::stop();
}

TEST_CASE(an_unreachable_engine_never_holds_up_the_game)
{
    set_lapis(mock::unique_endpoint(), kToken);
    const auto calls = time_of([] {
        lapis_bridge::start(480, kSteamId, "Ada");
        for (int i = 0; i < 1000; ++i) every_hook();
    });
    CHECK(calls < milliseconds(5000));
    CHECK(time_of([] { lapis_bridge::stop(); }) < milliseconds(2000));
}

TEST_CASE(identity_goes_first_and_the_token_only_in_hello)
{
    mock::Server server(mock::unique_endpoint());
    set_lapis(server.endpoint(), kToken);
    lapis_bridge::start(480, kSteamId, "Ada");
    REQUIRE(server.accept());
    const Json hello = next(server);
    REQUIRE(hello.is_object() && hello.value("method", "") == "hello");
    CHECK(hello.at("params").value("token", "") == kToken);
    answer(server, hello, hello_result());

    const Json identity = request(server, "userIdentity");
    CHECK(identity == (Json{{"platform", "steam"},
                            {"userId", "76561198000000001"},
                            {"accountId", "39734273"},
                            {"displayName", "Ada"},
                            {"appId", "480"}}));
    lapis_bridge::stop();
}

TEST_CASE(achievements_and_saves_are_reported)
{
    mock::Server server(mock::unique_endpoint());
    join(server);

    lapis_bridge::on_achievement_unlocked("ACH_ONE");
    const Json unlock = request(server, "achievementUnlocked");
    CHECK(unlock.value("platform", "") == "steam");
    CHECK(unlock.value("apiName", "") == "ACH_ONE");
    CHECK(unlock.contains("unlockedAt"));
    CHECK(!unlock.contains("current"));

    lapis_bridge::on_achievement_progress("ACH_TWO", 3, 10);
    const Json progress = request(server, "achievementUnlocked");
    CHECK(progress.value("apiName", "") == "ACH_TWO");
    CHECK(progress.value("current", 0) == 3);
    CHECK(progress.value("max", 0) == 10);
    CHECK(!progress.contains("unlockedAt"));

    lapis_bridge::on_saves_written();
    CHECK(request(server, "saveFlush").value("platform", "") == "steam");
    lapis_bridge::stop();
}

// The client sends presence at most once a second, so this one takes a while.
TEST_CASE(presence_is_sent_as_a_whole_snapshot)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    const auto sent = [&] { return request(server, "richPresence"); };
    const Json status = {{"platform", "steam"}, {"status", "In the caves"}};
    Json with_level = status;
    with_level["fields"] = {{"level", "3"}};

    lapis_bridge::on_presence_set("status", "In the caves");
    CHECK(sent() == status);
    lapis_bridge::on_presence_set("level", "3");
    CHECK(sent() == with_level);
    lapis_bridge::on_presence_set("level", "");  // an empty value removes the key
    CHECK(sent() == status);
    lapis_bridge::on_presence_set("level", "3");
    CHECK(sent() == with_level);
    lapis_bridge::on_presence_removed("level");
    CHECK(sent() == status);
    lapis_bridge::on_presence_cleared();
    CHECK(sent() == (Json{{"platform", "steam"}}));
    lapis_bridge::stop();
}

TEST_CASE(inbound_unlocks_are_applied_and_not_echoed)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    server.send(R"({"jsonrpc":"2.0","method":"suspended","params":{}})");
    server.send(R"({"jsonrpc":"2.0","method":"resumed","params":{}})");
    notify_unlock(server, "ACH_ONE");

    std::vector<std::string> told;
    CHECK(eventually([&] {
        lapis_bridge::apply_inbound([&](const std::string &name) {
            told.push_back(name);
            // As the emulator does, in the spelling of its own definitions.
            lapis_bridge::on_achievement_unlocked("ach_one");
        });
        return !told.empty();
    }));
    CHECK(told == std::vector<std::string>{"ACH_ONE"});

    // An echo would have been queued ahead of these.
    lapis_bridge::on_achievement_unlocked("ACH_MARKER");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_MARKER");
    lapis_bridge::on_achievement_unlocked("ACH_ONE");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_ONE");

    // A callback that throws leaves nothing muted.
    notify_unlock(server, "ACH_TWO");
    bool thrown = false;
    CHECK(eventually([&] {
        lapis_bridge::apply_inbound([&](const std::string &) {
            thrown = true;
            throw std::runtime_error("from the emulator");
        });
        return thrown;
    }));
    lapis_bridge::on_achievement_unlocked("ACH_TWO");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_TWO");
    lapis_bridge::stop();
}

TEST_CASE(each_unlock_is_reported_once_a_run)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_achievement_unlocked("ACH_ONE");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_ONE");
    lapis_bridge::on_achievement_unlocked("ACH_ONE");
    lapis_bridge::on_achievement_unlocked("ach_one");
    lapis_bridge::on_achievement_unlocked("ACH_MARKER");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_MARKER");  // a repeat would come first
    lapis_bridge::stop();

    join(server);  // a new run
    lapis_bridge::on_achievement_unlocked("ACH_ONE");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_ONE");
    lapis_bridge::stop();
}

// Read after each call that sends, so the outbox cannot merge two queued ones.
TEST_CASE(progress_is_reported_when_it_changes_and_not_after_the_unlock)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_achievement_progress("ACH_TWO", 1, 10);
    CHECK(request(server, "achievementUnlocked").value("current", 0) == 1);
    lapis_bridge::on_achievement_progress("ach_two", 1, 10);
    lapis_bridge::on_achievement_progress("ACH_TWO", 2, 10);
    const Json changed = request(server, "achievementUnlocked");
    CHECK(changed.value("apiName", "") == "ACH_TWO");
    CHECK(changed.value("current", 0) == 2);

    lapis_bridge::on_achievement_unlocked("ACH_TWO");
    const Json unlock = request(server, "achievementUnlocked");
    CHECK(unlock.contains("unlockedAt"));
    CHECK(!unlock.contains("current"));
    lapis_bridge::on_achievement_progress("ACH_TWO", 3, 10);
    lapis_bridge::on_achievement_unlocked("ACH_MARKER");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_MARKER");
    lapis_bridge::stop();
}

TEST_CASE(names_the_engine_would_refuse_are_not_remembered)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_achievement_unlocked("");
    lapis_bridge::on_achievement_unlocked(std::string(300, 'A'));
    lapis_bridge::on_achievement_progress("", 1, 2);
    lapis_bridge::on_achievement_unlocked("ACH_MARKER");
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_MARKER");
    lapis_bridge::stop();
}

TEST_CASE(stop_sends_what_is_queued)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_achievement_unlocked("ACH_LAST");
    CHECK(time_of([] { lapis_bridge::stop(); }) < milliseconds(2000));
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_LAST");
}

TEST_CASE(a_start_after_a_stop_connects_again)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::stop();
    CHECK(server.closed_by_client());
    every_hook();  // nothing to report to
    join(server);
    lapis_bridge::stop();
}

TEST_MAIN()
