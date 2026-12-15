// statsUpdated through a whole client: coalescing, batches and the engine's refusals.
#include <string>
#include <thread>
#include <vector>

#include "client_harness.hpp"

using namespace harness;
using namespace lapis::rpc;

namespace {

// The next request, which has to be statsUpdated; nothing on a time-out.
Json stats_request(mock::Server& server, milliseconds timeout = milliseconds(5000)) {
    const Json request = next(server, timeout);
    if (!request.is_object()) {
        return Json();
    }
    CHECK(request.value("method", "") == "statsUpdated");
    CHECK(request["params"].value("platform", "") == "steam");
    return request;
}

void refuse_unknown_method(mock::Server& server, const Json& request) {
    const Json error = {{"code", -32601}, {"message", "method not found"}};
    server.send(Json{{"jsonrpc", "2.0"}, {"id", request.at("id")}, {"error", error}}.dump());
}

Stats numbered(int count) {
    Stats stats{"steam", {}};
    for (int i = 0; i < count; ++i) {
        stats.values["stat_" + std::to_string(1000 + i)] = i;
    }
    return stats;
}

}  // namespace

TEST_CASE(stats_are_coalesced_and_integers_stay_integers) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    CHECK(client.stats_updated({"steam", {{"kills", 1}}}));
    CHECK(client.stats_updated({"steam", {{"kills", 2}, {"accuracy", 0.5}}}));
    CHECK(client.stats_updated({"steam", {{"kills", 3}}}));

    Json merged = Json::object();
    int requests = 0;
    for (Json request = stats_request(server); request.is_object();
         request = stats_request(server, milliseconds(600))) {
        ++requests;
        merged.update(request["params"]["stats"]);
        answer(server, request);
    }
    CHECK(requests >= 1 && requests <= 2);
    CHECK(merged["kills"].is_number_integer());
    CHECK(merged["kills"] == 3);
    CHECK(merged["accuracy"].is_number_float());
    CHECK(merged["accuracy"] == 0.5);
}

TEST_CASE(an_older_engine_gets_no_more_stats_on_that_connection) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    CHECK(client.stats_updated({"steam", {{"a", 1}}}));
    const Json first = stats_request(server);
    REQUIRE(first.is_object());
    refuse_unknown_method(server, first);
    CHECK(eventually([&] { return client.diagnostics().last_error_code == "-32601"; }));
    const auto dropped = client.diagnostics().dropped;

    CHECK(client.stats_updated({"steam", {{"a", 2}}}));  // accepted, then dropped
    CHECK(client.save_flush("steam"));
    const Json flush = next(server);
    CHECK(flush.value("method", "") == "saveFlush");
    answer(server, flush);
    CHECK(!server.read_line(milliseconds(400)));
    CHECK(client.diagnostics().dropped > dropped);

    // A new connection may be a newer engine.
    server.close();
    greet(server);
    REQUIRE(connected(client));
    CHECK(client.stats_updated({"steam", {{"b", 1}}}));
    const Json again = stats_request(server);
    REQUIRE(again.is_object());
    CHECK(again["params"]["stats"] == (Json{{"b", 1}}));
    answer(server, again);
}

TEST_CASE(too_many_stats_is_dropped_and_the_next_message_sent) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    CHECK(client.stats_updated({"steam", {{"STAT_10001", 1}}}));
    CHECK(client.save_flush("steam"));
    REQUIRE(client.start());
    greet(server);

    const Json stats = stats_request(server);
    REQUIRE(stats.is_object());
    refuse(server, stats, "ipc.tooManyStats");
    const Json flush = next(server);
    CHECK(flush.value("method", "") == "saveFlush");
    answer(server, flush);
    CHECK(!server.read_line(milliseconds(400)));  // the batch is not retried
    CHECK(client.diagnostics().last_error_code == "ipc.tooManyStats");
    CHECK(client.diagnostics().dropped >= 1);
}

TEST_CASE(a_rate_limited_batch_is_sent_again) {
    mock::Server server(mock::unique_endpoint());
    Client client(config_for(server), quick());
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    CHECK(client.stats_updated({"steam", {{"a", 1}}}));
    const Json first = stats_request(server);
    REQUIRE(first.is_object());
    refuse(server, first, "ipc.rateLimited");
    const Json again = stats_request(server);
    REQUIRE(again.is_object());
    CHECK(again["params"]["stats"] == (Json{{"a", 1}}));
    CHECK(again["id"] != first["id"]);
    answer(server, again);
    CHECK(eventually([&] { return client.diagnostics().sent == 1; }));
}

TEST_CASE(stop_flushes_every_batch) {
    mock::Server server(mock::unique_endpoint());
    Options options = quick();
    options.stats_interval = milliseconds(1000);
    options.stop_flush = milliseconds(3000);
    options.stop_wait = milliseconds(5000);
    Client client(config_for(server), options);
    REQUIRE(client.start());
    greet(server);
    REQUIRE(connected(client));

    CHECK(client.stats_updated(numbered(250)));
    std::vector<std::size_t> sizes;
    std::size_t names = 0;
    std::thread engine([&] {
        for (Json request = next(server); request.is_object(); request = next(server)) {
            if (request.value("method", "") == "statsUpdated") {
                sizes.push_back(request["params"]["stats"].size());
                names += request["params"]["stats"].size();
            }
            answer(server, request);
        }
    });
    std::this_thread::sleep_for(milliseconds(100));  // the first batch goes before stop()
    client.stop();
    engine.join();
    CHECK((sizes == std::vector<std::size_t>{100, 100, 50}));
    CHECK(names == 250);
    CHECK(client.diagnostics().sent == 3);
}

TEST_MAIN()
