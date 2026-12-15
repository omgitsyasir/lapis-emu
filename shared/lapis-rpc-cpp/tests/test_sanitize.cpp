#include <chrono>
#include <cmath>
#include <limits>
#include <string>

#include "sanitize.hpp"
#include "test_framework.hpp"

using namespace lapis::rpc;
using namespace lapis::rpc::detail;

namespace {

std::chrono::system_clock::time_point at_unix(long long seconds) {
    return std::chrono::system_clock::time_point(std::chrono::seconds(seconds));
}

}  // namespace

TEST_CASE(platform_is_lowered_or_refused) {
    std::string name = "Steam-2";
    CHECK(normalize_platform(name));
    CHECK(name == "steam-2");
    for (std::string bad : {std::string(), std::string(33, 'a'), std::string("a b"),
                            std::string("st_eam"), std::string("\xC3\xA9")}) {
        CHECK(!normalize_platform(bad));
    }
    std::string longest(32, 'A');
    CHECK(normalize_platform(longest));
}

TEST_CASE(store_id_edges) {
    CHECK(valid_store_id("76561198000000000"));
    CHECK(valid_store_id("a.b_c-d@e"));
    CHECK(valid_store_id(std::string(128, 'x')));
    CHECK(!valid_store_id(""));
    CHECK(!valid_store_id(std::string(129, 'x')));
    CHECK(!valid_store_id(".a"));
    CHECK(!valid_store_id("a."));
    CHECK(!valid_store_id("a..b"));
    CHECK(!valid_store_id("a/b"));
    CHECK(!valid_store_id("a b"));
}

TEST_CASE(truncation_keeps_code_points_whole) {
    // 2, 3 and 4 byte code points across the limit.
    for (const std::string point : {"\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x99\x82"}) {
        // `room` bytes are left for the code point: it stays only if all fit.
        for (std::size_t room = 0; room <= point.size(); ++room) {
            const std::string start(10 - room, 'a');
            const std::string cut = truncate_utf8(start + point + "zz", 10);
            CHECK(cut == start + (room == point.size() ? point : ""));
        }
    }
    CHECK(truncate_utf8("abc", 3) == "abc");
    CHECK(truncate_utf8("abcd", 3) == "abc");
}

TEST_CASE(invalid_utf8_is_replaced_within_the_bound) {
    CHECK(to_utf8("a\xFF") == "a\xEF\xBF\xBD");
    CHECK(to_utf8("\xED\xA0\x80").size() == 9);  // a surrogate: three bad bytes
    CHECK(to_utf8("\xE2\x82") == "\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK(truncate_utf8(std::string(300, '\xE9'), 256).size() == 255);
}

TEST_CASE(rfc3339_of_known_times) {
    CHECK(format_rfc3339(at_unix(0)) == "1970-01-01T00:00:00Z");
    CHECK(format_rfc3339(at_unix(1767323045)) == "2026-01-02T03:04:05Z");
}

TEST_CASE(achievement_times_and_names) {
    const auto now = at_unix(1000);
    Achievement unlock{"STEAM", "ACH", std::nullopt, std::nullopt};
    CHECK(sanitize(unlock, now));
    CHECK(unlock.platform == "steam");
    CHECK(unlock.unlocked_at == now);

    Achievement full{"steam", "ACH", at_unix(5), Progress{10, 10}};
    CHECK(sanitize(full, now));
    CHECK(full.unlocked_at == at_unix(5));

    Achievement progress{"steam", "ACH", at_unix(5), Progress{3, 10}};
    CHECK(sanitize(progress, now));
    CHECK(!progress.unlocked_at);

    for (const std::uint32_t current : {0u, 3u}) {
        Achievement no_max{"steam", "ACH", std::nullopt, Progress{current, 0}};
        CHECK(!sanitize(no_max, now));
    }

    for (const std::string& bad : {std::string(), std::string(257, 'a'), std::string(200, '\xFF')}) {
        Achievement refused{"steam", bad, std::nullopt, std::nullopt};
        CHECK(!sanitize(refused, now));
    }
}

TEST_CASE(identity_bounds) {
    UserIdentity identity{"steam", "1", "", std::string(400, 'n'), ""};
    CHECK(sanitize(identity));
    CHECK(identity.display_name.size() == 256);
    identity.account_id = "..";
    CHECK(!sanitize(identity));
}

TEST_CASE(presence_bounds) {
    RichPresence presence{"steam", std::string(300, 's'), {}};
    presence.fields[std::string(65, 'a')] = "skipped";
    for (int i = 10; i < 40; ++i) {
        presence.fields["k" + std::to_string(i)] = std::string(300, 'v');
    }
    CHECK(sanitize(presence));
    CHECK(presence.status.size() == 256);
    CHECK(presence.fields.size() == 20);
    CHECK(presence.fields.count("k10") == 1 && presence.fields.count("k30") == 0);
    CHECK(presence.fields.begin()->second.size() == 256);
}

TEST_CASE(app_id_is_kept_or_left_out) {
    for (const std::string& good : {std::string("70"), std::string(64, 'a'), std::string("a-b_c.d")}) {
        UserIdentity identity{"steam", "1", "", "", good};
        CHECK(sanitize(identity));
        CHECK(identity.app_id == good);
    }
    for (const std::string& bad : {std::string("not an id"), std::string(65, 'a'), std::string("a/b"),
                                   std::string("\xC3\xA9")}) {
        UserIdentity identity{"steam", "1", "", "", bad};
        CHECK(sanitize(identity));  // the identity still goes, without appId
        CHECK(identity.app_id.empty());
    }
    CHECK(valid_app_id("A.Z-0_9"));
    CHECK(!valid_app_id(""));
}

TEST_CASE(stats_bounds) {
    Stats refused{"no platform", {{"kills", 1}}};
    CHECK(!sanitize(refused));

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    Stats stats{"STEAM", {}};
    stats.values[""] = 1;
    stats.values[std::string(257, 'a')] = 1;
    stats.values[std::string(256, 'b')] = 2;
    stats.values["bad\xFF"] = 3;
    stats.values[std::string(255, 'c') + "\xFF"] = 4;  // 258 bytes once replaced
    stats.values["nan"] = nan;
    stats.values["inf"] = inf;
    stats.values["-inf"] = -inf;
    stats.values["kills"] = 42;
    stats.values["accuracy"] = 0.75;
    CHECK(sanitize(stats));
    CHECK(stats.platform == "steam");
    CHECK(stats.values.size() == 4);
    CHECK(stats.values.count(std::string(256, 'b')) == 1);
    CHECK(stats.values.count("bad\xEF\xBF\xBD") == 1);
    CHECK(stats.values["kills"].kind == StatValue::Kind::Integer);
    CHECK(stats.values["kills"].integer == 42);
    CHECK(stats.values["accuracy"].kind == StatValue::Kind::Real);
    CHECK(stats.values["accuracy"].real == 0.75);

    Stats nothing{"steam", {{"nan", nan}, {"", 1}}};
    CHECK(!sanitize(nothing));
}

TEST_CASE(stat_values_keep_their_kind) {
    CHECK(StatValue(std::int32_t{-5}).kind == StatValue::Kind::Integer);
    CHECK(StatValue(std::uint64_t{7}).integer == 7);
    const StatValue huge(std::numeric_limits<std::uint64_t>::max());
    CHECK(huge.kind == StatValue::Kind::Real);
    CHECK(StatValue(0.5f).kind == StatValue::Kind::Real);
    CHECK(StatValue().kind == StatValue::Kind::Integer && StatValue().integer == 0);
}

TEST_MAIN()
