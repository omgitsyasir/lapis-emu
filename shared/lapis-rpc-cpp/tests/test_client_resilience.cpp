#include <atomic>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "client_harness.hpp"

using namespace harness;
using namespace lapis::rpc;

namespace {

// A started client that has been greeted.
struct Talk {
    mock::Server server;
    Client client;

    explicit Talk(const Options& options = quick(), unsigned buffer = 65536)
        : server(mock::unique_endpoint(), buffer), client(config_for(server), options) {
        REQUIRE(client.start());
        greet(server);
        REQUIRE(connected(client));
    }
};

}  // namespace

TEST_CASE(without_a_server_nothing_blocks) {
    Client client(Config{mock::unique_endpoint(), kToken}, quick());
    REQUIRE(client.start());
    const auto calls = time_of([&] {
        for (int i = 0; i < 1000; ++i) {
            CHECK(client.achievement_unlocked(unlock("A" + std::to_string(i))));
        }
        CHECK(!client.suspend_request("steam"));
    });
    CHECK(calls < milliseconds(2000));
    CHECK(client.state() == State::Connecting);
    CHECK(time_of([&] { client.stop(); }) < milliseconds(2000));
    CHECK(client.diagnostics().dropped == 1000);
}

TEST_CASE(a_late_server_gets_the_queued_unlock) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    CHECK(client.achievement_unlocked(unlock("EARLY")));
    REQUIRE(client.start());
    std::this_thread::sleep_for(milliseconds(300));
    greet(server);
    const Json request = next(server);
    REQUIRE(request.is_object());
    CHECK(request["params"]["apiName"] == "EARLY");
    CHECK(request["params"].contains("unlockedAt"));
}

TEST_CASE(a_silent_close_is_retried_ever_more_slowly) {
    mock::Server server(mock::unique_endpoint());
    Options options = quick();
    options.backoff_min = milliseconds(100);
    options.backoff_max = milliseconds(400);
    Client client(config_for(server), options);
    REQUIRE(client.start());
    REQUIRE(server.accept());
    REQUIRE(next(server).is_object());
    for (const int expected : {100, 200, 400, 400}) {
        const auto gap = time_of([&] {
            server.close();
            REQUIRE(server.accept());
            REQUIRE(next(server).is_object());
        });
        CHECK(gap >= milliseconds(expected - 40));
        CHECK(gap < milliseconds(expected + 1500));
    }
}

TEST_CASE(a_dropped_connection_repeats_what_is_safe_to_repeat) {
    Talk talk;
    CHECK(talk.client.user_identity({"steam", "765", "", "", ""}));
    answer(talk.server, next(talk.server));
    CHECK(talk.client.rich_presence({"steam", "Here", {}}));
    answer(talk.server, next(talk.server));
    CHECK(talk.client.achievement_unlocked(unlock("A")));
    REQUIRE(next(talk.server).is_object());  // never answered
    CHECK(talk.client.suspend_request("steam"));
    talk.server.close();
    CHECK(eventually([&] { return talk.client.state() == State::Connecting; }));
    CHECK(!talk.client.suspend_request("steam"));

    greet(talk.server);
    std::vector<std::string> methods;
    for (Json request = next(talk.server); request.is_object();
         request = next(talk.server, milliseconds(800))) {
        methods.push_back(request["method"].get<std::string>());
        answer(talk.server, request);
    }
    CHECK((methods ==
           std::vector<std::string>{"userIdentity", "achievementUnlocked", "richPresence"}));
}

TEST_CASE(a_rate_limited_request_is_sent_again_after_a_pause) {
    Talk talk;
    CHECK(talk.client.achievement_unlocked(unlock("A")));
    const Json first = next(talk.server);
    REQUIRE(first.is_object());
    Json second;
    const auto pause = time_of([&] {
        refuse(talk.server, first, "ipc.rateLimited");
        second = next(talk.server);
    });
    REQUIRE(second.is_object());
    CHECK(second["params"] == first["params"]);
    CHECK(pause >= milliseconds(160));
    answer(talk.server, second);
    CHECK(eventually([&] { return talk.client.diagnostics().sent == 1; }));
    CHECK(talk.client.diagnostics().dropped == 0);
    CHECK(talk.client.diagnostics().last_error_code == "ipc.rateLimited");
}

TEST_CASE(the_end_of_the_run_stops_for_good) {
    Talk talk;
    CHECK(talk.client.save_flush("steam"));
    refuse(talk.server, next(talk.server), "ipc.runOver");
    talk.server.close();
    CHECK(eventually([&] { return talk.client.state() == State::Stopped; }));
    CHECK(!talk.server.accept(milliseconds(500)));
    CHECK(!talk.client.save_flush("steam"));
    CHECK(!talk.client.start());
    CHECK(talk.client.diagnostics().last_error_code == "ipc.runOver");
}

TEST_CASE(another_protocol_version_stops_for_good) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    REQUIRE(client.start());
    REQUIRE(server.accept());
    answer(server, next(server), Json{{"protocolVersion", 2}, {"gameId", kGameId}});
    CHECK(eventually([&] { return client.state() == State::Stopped; }));
    CHECK(!server.accept(milliseconds(500)));
}

TEST_CASE(too_many_connections_is_retried) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    REQUIRE(client.start());
    REQUIRE(server.accept());
    refuse(server, next(server), "ipc.tooManyConnections");
    server.close();
    greet(server);
    CHECK(connected(client));
}

TEST_CASE(a_refused_message_is_dropped_and_the_next_one_sent) {
    Talk talk;
    CHECK(talk.client.achievement_unlocked(unlock("A")));
    CHECK(talk.client.achievement_unlocked(unlock("B")));
    const Json first = next(talk.server);
    REQUIRE(first.is_object());
    talk.server.send(Json{{"jsonrpc", "2.0"},
                          {"id", first["id"]},
                          {"error", {{"code", -32602}, {"message", "invalid params"}}}}
                         .dump());
    const Json second = next(talk.server);
    REQUIRE(second.is_object());
    CHECK(second["params"]["apiName"] == "B");
    CHECK(talk.client.diagnostics().dropped == 1);
    CHECK(talk.client.diagnostics().last_error_code == "-32602");

    // An engine that is shutting down hears it again from the next connection.
    refuse(talk.server, second, "engine.shuttingDown");
    greet(talk.server);
    CHECK(next(talk.server)["params"]["apiName"] == "B");
}

TEST_CASE(garbage_is_ignored_and_an_overlong_line_ends_the_connection) {
    Talk talk;
    talk.server.send("not json");
    talk.server.send(R"({"jsonrpc":"2.0","id":999,"result":{}})");
    talk.server.send("[]\r");
    CHECK(talk.client.save_flush("steam"));
    answer(talk.server, next(talk.server));
    CHECK(eventually([&] { return talk.client.diagnostics().sent == 1; }));

    talk.server.send_raw(std::string(70000, 'x'));
    CHECK(talk.server.closed_by_client());
    greet(talk.server);
    CHECK(connected(talk.client));
}

TEST_CASE(an_unanswered_hello_or_request_is_given_up) {
    mock::Server server(mock::unique_endpoint());
    Options options = quick();
    options.hello_timeout = milliseconds(300);
    options.response_timeout = milliseconds(300);
    Client client(config_for(server), options);
    REQUIRE(client.start());
    REQUIRE(server.accept());
    REQUIRE(next(server).is_object());
    CHECK(server.closed_by_client());

    greet(server);
    CHECK(client.achievement_unlocked(unlock("A")));
    REQUIRE(next(server).is_object());
    CHECK(server.closed_by_client());

    greet(server);
    const Json again = next(server);
    REQUIRE(again.is_object());
    CHECK(again["params"]["apiName"] == "A");
    CHECK(time_of([&] { client.stop(); }) < milliseconds(2000));
}

TEST_CASE(stop_is_not_held_up_by_a_server_that_does_not_read) {
    Options options = quick();
    options.write_timeout = milliseconds(20000);
    options.response_timeout = milliseconds(20000);
    options.stop_wait = milliseconds(6000);
    Talk talk(options, 1);
    RichPresence presence{"steam", "big", {}};
    for (int i = 0; i < 20; ++i) {
        presence.fields["key" + std::to_string(i)] = std::string(256, 'v');
    }
    CHECK(talk.client.rich_presence(presence));
    std::this_thread::sleep_for(milliseconds(200));
    // Well under stop_wait: the write was given up, not waited out.
    CHECK(time_of([&] { talk.client.stop(); }) < milliseconds(3000));
}

TEST_CASE(clients_come_and_go_and_calls_may_race) {
    for (int i = 0; i < 25; ++i) {
        Client client(Config{mock::unique_endpoint(), kToken}, quick());
        CHECK(client.start());
        client.save_flush("steam");
        client.stop();
    }

    Talk talk;
    std::thread engine([&] {
        for (Json request = next(talk.server, milliseconds(1000)); request.is_object();
             request = next(talk.server, milliseconds(1000))) {
            answer(talk.server, request);
        }
    });
    std::vector<std::thread> game;
    std::atomic<bool> done{false};
    for (int t = 0; t < 4; ++t) {
        game.emplace_back([&, t] {
            Notification notification;
            for (int i = 0; !done; ++i) {
                talk.client.achievement_unlocked(unlock(std::to_string(t * 1000 + i % 50)));
                talk.client.rich_presence({"steam", std::to_string(i), {}});
                talk.client.suspend_request("steam");
                talk.client.poll_notification(notification);
                talk.client.diagnostics();
                talk.client.game_id();
                talk.client.state();
                std::this_thread::yield();
            }
        });
    }
    std::this_thread::sleep_for(milliseconds(300));
    std::thread other([&] { talk.client.stop(); });
    talk.client.stop();
    other.join();
    done = true;
    for (std::thread& thread : game) {
        thread.join();
    }
    engine.join();
    CHECK(talk.client.state() == State::Stopped);
    CHECK(talk.client.diagnostics().sent > 0);
}

TEST_CASE(diagnostics_never_hold_the_token) {
    Talk talk;
    for (const std::string& code : {kToken, "x." + kToken, std::string("C:\\secret path")}) {
        CHECK(talk.client.achievement_unlocked(unlock(code.substr(0, 20))));
        refuse(talk.server, next(talk.server), code);
        CHECK(eventually([&] { return !talk.client.diagnostics().last_error_code.empty(); }));
        CHECK(talk.client.diagnostics().last_error_code == "unknown");
    }
}

TEST_MAIN()
