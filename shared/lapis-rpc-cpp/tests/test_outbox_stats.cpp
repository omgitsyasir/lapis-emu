// The outbox's handling of statsUpdated: merging, pacing, batches, the run's
// cap on names and an engine that does not know the method.
#include <chrono>
#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "outbox.hpp"
#include "stats_batch.hpp"
#include "test_framework.hpp"

using namespace lapis::rpc;
using namespace lapis::rpc::detail;
using std::chrono::milliseconds;

namespace {

const Clock::time_point kStart{};
constexpr milliseconds kWindow{1000};

Message stats(std::initializer_list<std::pair<const std::string, StatValue>> values) {
    return Stats{"steam", values};
}

// "k=v,..." with integers as they are and reals with a trailing 'r'.
std::string describe(const Stats& s) {
    std::string out = "stats ";
    for (const auto& [name, value] : s.values) {
        if (out.size() > 6) {
            out += ",";
        }
        out += name + "=" +
               (value.kind == StatValue::Kind::Integer ? std::to_string(value.integer)
                                                       : std::to_string(value.real) + "r");
    }
    return out;
}

// Many stats of the names stat_<from> .. stat_<to - 1>, zero padded.
Message many(int from, int to, std::size_t width = 5) {
    Stats s{"steam", {}};
    for (int i = from; i < to; ++i) {
        std::string number = std::to_string(i);
        s.values[std::string(width - number.size(), '0') + number] = i;
    }
    return s;
}

// "stats k=v,..." for stats, "flush" for a save flush, "-" for nothing.
std::string take(Outbox& outbox, Clock::time_point now = kStart, bool flushing = false) {
    const auto message = outbox.take(now, flushing);
    if (!message) {
        return "-";
    }
    if (const auto* s = std::get_if<Stats>(&*message)) {
        return describe(*s);
    }
    return std::holds_alternative<SaveFlush>(*message) ? "flush" : "other";
}

}  // namespace

TEST_CASE(stats_merge_latest_per_name) {
    Outbox outbox(100, kWindow);
    outbox.push(stats({{"a", 1}, {"b", 1}}));
    outbox.push(stats({{"b", 2}, {"c", 3}}));
    CHECK(outbox.size() == 1);
    CHECK(take(outbox) == "stats a=1,b=2,c=3");
    CHECK(outbox.empty());
}

TEST_CASE(stats_are_paced_and_do_not_block_others) {
    Outbox outbox(100, kWindow, kWindow);
    outbox.push(stats({{"a", 1}}));
    CHECK(take(outbox) == "stats a=1");  // the first goes at once
    CHECK(!outbox.next_eligible());
    outbox.push(stats({{"a", 2}}));
    outbox.push(SaveFlush{"steam"});
    CHECK(take(outbox, kStart + milliseconds(10)) == "flush");
    CHECK(take(outbox, kStart + milliseconds(999)) == "-");
    CHECK(outbox.next_eligible() == kStart + kWindow);
    CHECK(take(outbox, kStart + kWindow) == "stats a=2");

    outbox.push(stats({{"a", 3}}));
    CHECK(take(outbox, kStart + kWindow, true) == "stats a=3");  // flushing
}

TEST_CASE(large_stats_go_in_batches_of_100) {
    Outbox outbox(100, kWindow, kWindow);
    outbox.push(many(0, 250));
    std::set<std::string> names;
    std::vector<std::size_t> sizes;
    const auto drain = [&](Clock::time_point now, bool flushing) {
        const auto message = outbox.take(now, flushing);
        if (!message) {
            return false;
        }
        const Stats& batch = std::get<Stats>(*message);
        sizes.push_back(batch.values.size());
        for (const auto& entry : batch.values) {
            names.insert(entry.first);
        }
        return true;
    };
    CHECK(drain(kStart, false));
    CHECK(!drain(kStart + milliseconds(500), false));  // paced between batches
    CHECK(drain(kStart + kWindow, false));
    CHECK(drain(kStart + kWindow, true));  // flushing ignores pacing
    CHECK(!drain(kStart + kWindow, true));
    CHECK((sizes == std::vector<std::size_t>{100, 100, 50}));
    const Message input = many(0, 250);
    std::set<std::string> all;
    for (const auto& entry : std::get<Stats>(input).values) {
        all.insert(entry.first);
    }
    CHECK(names == all);
    CHECK(outbox.empty());

    // Long names split before 100 by the size estimate, and every batch fits a line.
    Outbox wide(100, kWindow, kWindow);
    wide.push(many(0, 100, 256));
    const auto first = wide.take(kStart, true);
    REQUIRE(first.has_value());
    const std::size_t count = std::get<Stats>(*first).values.size();
    CHECK(count > 0 && count < 100);
    CHECK(count * (6 * 256 + 32) <= kMaxStatsBatchBytes);
    CHECK(request_line(1, *first).size() < 65536);
    CHECK(!wide.empty());
}

TEST_CASE(requeued_stats_keep_newer_values) {
    Outbox outbox(100, kWindow, kWindow);
    outbox.push(stats({{"a", 1}}));
    auto taken = outbox.take(kStart);
    REQUIRE(taken.has_value());
    outbox.push(stats({{"a", 2}}));
    outbox.requeue(std::move(*taken));
    CHECK(take(outbox, kStart, true) == "stats a=2");

    outbox.requeue(stats({{"b", 1}}));  // nothing waits: it goes back as it was
    CHECK(take(outbox, kStart, true) == "stats b=1");
}

TEST_CASE(stat_names_are_capped_per_run) {
    Outbox outbox(100, kWindow, kWindow);
    outbox.push(many(0, static_cast<int>(kMaxStatNamesPerRun)));
    CHECK(outbox.dropped() == 0);
    outbox.push(many(static_cast<int>(kMaxStatNamesPerRun), static_cast<int>(kMaxStatNamesPerRun) + 1));
    CHECK(outbox.dropped() == 1);
    while (outbox.take(kStart, true)) {
    }
    outbox.push(many(5, 6));  // a known name is still accepted
    CHECK(take(outbox, kStart, true) == "stats 00005=5");
    CHECK(outbox.dropped() == 1);
}

TEST_CASE(unsupported_stats_are_dropped_until_replay) {
    Outbox outbox(100, kWindow, kWindow);
    outbox.push(stats({{"a", 1}}));
    const auto taken = outbox.take(kStart);
    REQUIRE(taken.has_value());
    outbox.push(stats({{"a", 2}}));
    outbox.unsupported(*taken);
    CHECK(outbox.empty());
    CHECK(outbox.dropped() == 1);
    outbox.push(stats({{"b", 1}}));
    CHECK(outbox.empty());
    CHECK(outbox.dropped() == 2);
    outbox.unsupported(SaveFlush{"steam"});  // only stats are affected
    outbox.push(SaveFlush{"steam"});
    CHECK(take(outbox) == "flush");

    outbox.replay();
    outbox.push(stats({{"c", 3}}));
    CHECK(take(outbox, kStart + kWindow) == "stats c=3");
}

TEST_MAIN()
