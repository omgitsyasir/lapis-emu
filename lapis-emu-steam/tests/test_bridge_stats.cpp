// The bridge's app id and stats against a mock engine. The client sends stats at
// most once a second, so some of these take a while.
#include <cstdint>
#include <limits>
#include <string>

#include "lapis_bridge.h"
#include "lapis_harness.hpp"

using namespace harness;

namespace {

constexpr std::uint64_t kSteamId = 76561198000000001ULL;

// Starts the bridge against `server` and returns the params of its identity.
Json join(mock::Server &server, std::uint32_t appid = 480)
{
    set_lapis(server.endpoint(), kToken);
    lapis_bridge::start(appid, kSteamId, "Ada");
    greet(server);
    return request(server, "userIdentity");
}

// The stats of the next statsUpdated, answered; null when none comes in time.
Json next_stats(mock::Server &server, milliseconds timeout = milliseconds(3000))
{
    const auto line = server.read_line(timeout);
    if (!line) return Json();
    CHECK(line->find(kToken) == std::string::npos);
    const Json got = Json::parse(*line, nullptr, false);
    REQUIRE(got.is_object());
    CHECK(got.value("method", "") == "statsUpdated");
    answer(server, got);
    const Json params = got.value("params", Json::object());
    CHECK(params.value("platform", "") == "steam");
    return params.value("stats", Json());
}

}  // namespace

TEST_CASE(an_unknown_app_id_is_left_out)
{
    mock::Server server(mock::unique_endpoint());
    CHECK(!join(server, 0).contains("appId"));
    lapis_bridge::stop();
    CHECK(server.closed_by_client());
    CHECK(join(server).value("appId", "") == "480");
    lapis_bridge::stop();
}

TEST_CASE(stat_changes_are_reported)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_stat_changed("stat_kills", int32_t{42});
    lapis_bridge::on_stat_changed("stat_accuracy", 0.75f);
    Json seen = Json::object();
    for (int i = 0; i < 2 && seen.size() < 2; ++i) {
        const Json stats = next_stats(server);
        REQUIRE(stats.is_object());
        seen.update(stats);
    }
    CHECK(seen["stat_kills"].is_number_integer());
    CHECK(seen["stat_kills"] == 42);
    CHECK(seen["stat_accuracy"].is_number_float());
    CHECK(seen["stat_accuracy"] == 0.75);
    lapis_bridge::stop();
}

TEST_CASE(floats_go_as_their_shortest_decimal)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_stat_changed("stat_ratio", 0.1f);
    const Json stats = next_stats(server);
    REQUIRE(stats.is_object());
    CHECK(stats["stat_ratio"].is_number_float());
    CHECK(stats["stat_ratio"].get<double>() == 0.1);
    lapis_bridge::stop();
}

TEST_CASE(the_latest_value_wins)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    for (int32_t value : {1, 2, 3}) lapis_bridge::on_stat_changed("stat_kills", value);
    Json last;
    for (Json stats = next_stats(server); stats.is_object(); stats = next_stats(server, milliseconds(1500))) {
        last = stats;
    }
    REQUIRE(last.is_object());
    CHECK(last == (Json{{"stat_kills", 3}}));
    lapis_bridge::stop();
}

TEST_CASE(values_and_names_the_engine_would_refuse_are_not_sent)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    lapis_bridge::on_stat_changed("stat_nan", std::numeric_limits<float>::quiet_NaN());
    lapis_bridge::on_stat_changed("stat_inf", std::numeric_limits<float>::infinity());
    lapis_bridge::on_stat_changed("stat_minus_inf", -std::numeric_limits<float>::infinity());
    lapis_bridge::on_stat_changed(std::string(257, 's'), int32_t{1});
    lapis_bridge::on_stat_changed("", int32_t{1});
    lapis_bridge::on_stat_changed("stat_ok", int32_t{7});
    CHECK(next_stats(server) == (Json{{"stat_ok", 7}}));
    lapis_bridge::stop();
}

TEST_CASE(many_stats_arrive_in_calls_of_at_most_100)
{
    mock::Server server(mock::unique_endpoint());
    join(server);
    for (int32_t i = 0; i < 150; ++i) lapis_bridge::on_stat_changed("stat_" + std::to_string(i), i);
    Json seen = Json::object();
    while (seen.size() < 150) {
        const Json stats = next_stats(server);
        REQUIRE(stats.is_object());
        CHECK(stats.size() <= 100);
        seen.update(stats);
    }
    CHECK(seen["stat_149"] == 149);
    lapis_bridge::stop();
}

TEST_MAIN()
