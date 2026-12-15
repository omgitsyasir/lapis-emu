#include <chrono>
#include <string>

#include "outbox.hpp"
#include "test_framework.hpp"

using namespace lapis::rpc;
using namespace lapis::rpc::detail;
using std::chrono::milliseconds;

namespace {

const Clock::time_point kStart{};
constexpr milliseconds kWindow{1000};

std::chrono::system_clock::time_point at(int seconds) {
    return std::chrono::system_clock::time_point(std::chrono::seconds(seconds));
}

Message unlock(const std::string& name, int seconds = 1) {
    return Achievement{"steam", name, at(seconds), std::nullopt};
}

Message progress(const std::string& name, std::uint32_t current) {
    return Achievement{"steam", name, std::nullopt, Progress{current, 10}};
}

Message presence(const std::string& status, const std::string& platform = "steam") {
    return RichPresence{platform, status, {}};
}

Message identity(const std::string& user) {
    return UserIdentity{"steam", user, "", "", ""};
}

// A short name for what comes out, or "-" for nothing.
std::string take(Outbox& outbox, Clock::time_point now = kStart, bool flushing = false) {
    const auto message = outbox.take(now, flushing);
    if (!message) {
        return "-";
    }
    if (const auto* a = std::get_if<Achievement>(&*message)) {
        if (a->progress) {
            return a->api_name + "@" + std::to_string(a->progress->current);
        }
        return a->api_name + "!" +
               std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                  a->unlocked_at->time_since_epoch())
                                  .count());
    }
    if (const auto* p = std::get_if<RichPresence>(&*message)) {
        return "presence " + p->status;
    }
    if (const auto* i = std::get_if<UserIdentity>(&*message)) {
        return "identity " + i->user_id;
    }
    return std::holds_alternative<Suspend>(*message) ? "suspend" : "flush";
}

}  // namespace

TEST_CASE(newer_replaces_pending_in_place) {
    Outbox outbox(100, kWindow);
    outbox.push(progress("a", 1));
    outbox.push(SaveFlush{"steam"});
    outbox.push(progress("a", 2));
    outbox.push(SaveFlush{"steam"});
    CHECK(outbox.size() == 2);
    CHECK(take(outbox) == "a@2");
    CHECK(take(outbox) == "flush");
    CHECK(take(outbox) == "-");
}

TEST_CASE(an_unlock_is_never_lost_to_progress) {
    Outbox outbox(100, kWindow);
    outbox.push(progress("a", 1));
    outbox.push(unlock("a", 7));
    outbox.push(progress("a", 2));
    outbox.push(unlock("a", 9));  // reported again: the first time stands
    CHECK(take(outbox) == "a!7");
    CHECK(outbox.empty());
}

TEST_CASE(identity_then_suspend_then_oldest) {
    Outbox outbox(100, kWindow);
    outbox.push(unlock("a"));
    outbox.push(Suspend{"steam"});
    outbox.push(unlock("b"));
    outbox.push(identity("me"));
    CHECK(take(outbox) == "identity me");
    CHECK(take(outbox) == "suspend");
    CHECK(take(outbox) == "a!1");
    CHECK(take(outbox) == "b!1");
}

TEST_CASE(full_queue_drops_the_oldest_but_not_identity) {
    Outbox outbox(3, kWindow);
    outbox.push(identity("me"));
    outbox.push(unlock("a"));
    outbox.push(unlock("b"));
    outbox.push(unlock("c"));
    CHECK(outbox.size() == 3);
    CHECK(outbox.dropped() == 1);
    CHECK(take(outbox) == "identity me");
    CHECK(take(outbox) == "b!1");
    CHECK(take(outbox) == "c!1");

    Outbox tiny(1, kWindow);
    tiny.push(identity("me"));
    tiny.push(unlock("a"));
    CHECK(tiny.dropped() == 1);
    CHECK(take(tiny) == "identity me");

    tiny.push(unlock("a"));
    tiny.clear();
    CHECK(tiny.dropped() == 2 && tiny.empty());
}

TEST_CASE(presence_is_paced_and_does_not_block_others) {
    Outbox outbox(100, kWindow);
    outbox.push(presence("one"));
    CHECK(take(outbox) == "presence one");  // the first goes at once
    CHECK(!outbox.next_eligible());
    outbox.push(presence("two"));
    outbox.push(unlock("a"));
    outbox.push(presence("three"));
    CHECK(take(outbox, kStart + milliseconds(10)) == "a!1");
    CHECK(take(outbox, kStart + milliseconds(999)) == "-");
    CHECK(outbox.next_eligible() == kStart + kWindow);
    CHECK(take(outbox, kStart + kWindow) == "presence three");

    outbox.push(presence("four"));
    CHECK(take(outbox, kStart + kWindow, true) == "presence four");  // flushing
}

TEST_CASE(the_same_snapshot_is_not_sent_again) {
    Outbox outbox(100, kWindow);
    outbox.push(presence("one"));
    CHECK(take(outbox) == "presence one");
    outbox.push(presence("one"));
    CHECK(outbox.empty());
    outbox.push(presence("one", "other"));
    CHECK(outbox.size() == 1);
}

TEST_CASE(a_requeued_message_goes_first_unless_replaced) {
    Outbox outbox(100, kWindow);
    outbox.push(unlock("b"));
    outbox.requeue(unlock("a"));
    CHECK(take(outbox) == "a!1");

    outbox.push(progress("b", 3));  // merged with the pending unlock of b
    outbox.requeue(progress("b", 1));
    CHECK(take(outbox) == "b!1");

    outbox.push(progress("c", 5));
    outbox.requeue(unlock("c", 4));  // an unlock beats newer progress
    CHECK(take(outbox) == "c!4");

    outbox.push(identity("new"));
    outbox.requeue(identity("old"));
    CHECK(take(outbox) == "identity new");
    CHECK(outbox.empty());
}

TEST_CASE(a_new_connection_hears_identity_and_presence_again) {
    Outbox outbox(100, kWindow);
    outbox.push(identity("me"));
    outbox.push(presence("here"));
    outbox.push(unlock("a"));
    CHECK(take(outbox) == "identity me");
    CHECK(take(outbox) == "presence here");
    CHECK(take(outbox) == "a!1");
    outbox.disconnected();
    outbox.replay();
    outbox.replay();
    CHECK(outbox.size() == 2);  // acknowledged achievements stay gone
    CHECK(take(outbox, kStart + kWindow) == "identity me");
    CHECK(take(outbox, kStart + kWindow) == "presence here");
}

TEST_CASE(a_suspend_is_never_sent_late) {
    Outbox outbox(100, kWindow);
    outbox.push(Suspend{"steam"});
    outbox.disconnected();
    CHECK(outbox.empty());
    outbox.requeue(Suspend{"steam"});
    CHECK(outbox.empty());
    outbox.push(Suspend{"steam"});
    CHECK(take(outbox, kStart, true) == "-");
    CHECK(outbox.dropped() == 3);
}

TEST_MAIN()
