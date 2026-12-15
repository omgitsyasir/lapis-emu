// The adapter between the emulator's hooks and the Lapis IPC client. It uses no
// emulator header, so tests/ builds it on its own.
#include "lapis_bridge.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "lapis/rpc/client.hpp"
#include "lapis_platform.hpp"

namespace lapis_bridge {
namespace {

constexpr const char *kPlatform = "steam";
constexpr std::size_t kMaxNames = 10000;  // the engine's cap on distinct achievement names per run
constexpr std::size_t kMaxApiName = 256;  // the protocol's bound on an api name, in bytes

// What this run has reported for one achievement.
struct Seen {
    bool unlocked = false;
    bool has_progress = false;
    uint32_t current = 0;
    uint32_t max = 0;
};

struct State {
    std::mutex mutex;
    std::unique_ptr<lapis::rpc::Client> client;  // null unless Lapis started the game
    std::map<std::string, std::string> presence;
    std::map<std::string, Seen> seen;  // by folded api name, this run
};

// Never freed: a client must not be destroyed by a static destructor.
State &state()
{
    static State *const instance = new State;
    return *instance;
}

// The achievement apply_inbound is handing to the emulator on this thread.
thread_local const std::string *applying = nullptr;

char lower(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// An api name with ASCII letters lower-cased, the same rule as same_name.
std::string folded(const std::string &name)
{
    std::string out(name);
    for (char &c : out) c = lower(c);
    return out;
}

// Names the client would refuse anyway.
bool reportable(const std::string &name) noexcept
{
    return !name.empty() && name.size() <= kMaxApiName;
}

// The emulator finds achievements ignoring case, so it may hand the engine's
// name back in the spelling of its own definitions.
bool same_name(const std::string &a, const std::string &b) noexcept
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

// The entry for a name, made if needed; null when it is new and the run's cap
// is reached.
Seen *track(State &shared, const std::string &api_name)
{
    std::string key = folded(api_name);
    const auto found = shared.seen.find(key);
    if (found != shared.seen.end()) return &found->second;
    if (shared.seen.size() >= kMaxNames) return nullptr;
    return &shared.seen[std::move(key)];
}

// Runs `use` on the client if there is one. Its calls only queue, so the lock is
// never held over IO.
template <typename Use>
void with_client(Use &&use) noexcept
{
    try {
        State &shared = state();
        const std::lock_guard<std::mutex> lock(shared.mutex);
        if (shared.client) use(*shared.client, shared);
    } catch (...) {}
}

// The float's shortest round-trip decimal as a double: 0.1f is 0.1, not
// 0.10000000149011612.
double shortest(float value) noexcept
{
    // Both ignore the game's locale.
    char text[32];
    const auto written = std::to_chars(text, text + sizeof(text), value);
    if (written.ec != std::errc()) return static_cast<double>(value);
    double out = 0;
    const auto read = std::from_chars(text, written.ptr, out);
    return read.ec == std::errc() && read.ptr == written.ptr ? out : static_cast<double>(value);
}

void send_stat(const std::string &name, lapis::rpc::StatValue value) noexcept
{
    if (!reportable(name)) return;
    with_client([&](lapis::rpc::Client &client, State &) {
        lapis::rpc::Stats stats;
        stats.platform = kPlatform;
        stats.values.emplace(name, value);
        client.stats_updated(stats);
    });
}

// The client takes a full snapshot, with "status" apart from the other keys.
void send_presence(lapis::rpc::Client &client, const std::map<std::string, std::string> &values)
{
    lapis::rpc::RichPresence presence;
    presence.platform = kPlatform;
    presence.fields = values;
    const auto status = presence.fields.find("status");
    if (status != presence.fields.end()) {
        presence.status = status->second;
        presence.fields.erase(status);
    }
    client.rich_presence(presence);
}

}

void start(uint32_t appid, uint64_t steam_id, const char *player_name) noexcept
{
    try {
        State &shared = state();
        const std::lock_guard<std::mutex> lock(shared.mutex);
        if (shared.client) return;

        auto client = std::make_unique<lapis::rpc::Client>();  // reads the environment
        if (client->state() == lapis::rpc::State::Disabled) return;

        lapis::rpc::UserIdentity identity;
        identity.platform = kPlatform;
        identity.user_id = std::to_string(steam_id);
        identity.account_id = std::to_string(static_cast<uint32_t>(steam_id));
        identity.display_name = player_name ? player_name : "";
        if (appid != 0) identity.app_id = std::to_string(appid);  // 0: unknown
        client->user_identity(identity);

        platform::pin_module();
        if (client->start()) shared.client = std::move(client);
    } catch (...) {}
}

void stop() noexcept
{
    try {
        std::unique_ptr<lapis::rpc::Client> client;
        {
            State &shared = state();
            const std::lock_guard<std::mutex> lock(shared.mutex);
            client = std::move(shared.client);
            shared.presence.clear();
            shared.seen.clear();
        }
        if (!client) return;
        if (platform::process_is_exiting()) {
            client.release();  // the I/O thread is gone: waiting for it could hang
            return;
        }
        client->stop();
    } catch (...) {}
}

void on_achievement_unlocked(const std::string &api_name) noexcept
{
    if (!reportable(api_name)) return;
    if (applying && same_name(*applying, api_name)) return;  // an echo: not counted as reported
    with_client([&](lapis::rpc::Client &client, State &shared) {
        Seen *seen = track(shared, api_name);
        if (!seen || seen->unlocked) return;
        seen->unlocked = true;
        client.achievement_unlocked({kPlatform, api_name, std::nullopt, std::nullopt});
    });
}

void on_achievement_progress(const std::string &api_name, uint32_t current, uint32_t max) noexcept
{
    if (!reportable(api_name)) return;
    with_client([&](lapis::rpc::Client &client, State &shared) {
        Seen *seen = track(shared, api_name);
        if (!seen || seen->unlocked) return;
        if (seen->has_progress && seen->current == current && seen->max == max) return;
        seen->has_progress = true;
        seen->current = current;
        seen->max = max;
        client.achievement_unlocked({kPlatform, api_name, std::nullopt, lapis::rpc::Progress{current, max}});
    });
}

void on_presence_set(const char *key, const char *value) noexcept
{
    if (!key) return;
    with_client([&](lapis::rpc::Client &client, State &shared) {
        if (value && value[0]) {
            shared.presence[key] = value;
        } else {
            shared.presence.erase(key);
        }
        send_presence(client, shared.presence);
    });
}

void on_presence_removed(const char *key) noexcept
{
    on_presence_set(key, nullptr);
}

void on_presence_cleared() noexcept
{
    with_client([](lapis::rpc::Client &client, State &shared) {
        shared.presence.clear();
        send_presence(client, shared.presence);
    });
}

void on_saves_written() noexcept
{
    with_client([](lapis::rpc::Client &client, State &) { client.save_flush(kPlatform); });
}

void on_stat_changed(const std::string &name, int32_t value) noexcept
{
    send_stat(name, value);
}

void on_stat_changed(const std::string &name, float value) noexcept
{
    if (!std::isfinite(value)) return;
    send_stat(name, shortest(value));
}

void apply_inbound(const std::function<void(const std::string &)> &unlock) noexcept
{
    try {
        // Taken under the lock and applied outside it: unlock() comes back here.
        // Suspended and resumed notifications have nothing to do.
        std::vector<std::string> told;
        with_client([&](lapis::rpc::Client &client, State &) {
            lapis::rpc::Notification notification;
            while (client.poll_notification(notification)) {
                if (notification.type == lapis::rpc::Notification::Type::AchievementUnlocked) {
                    told.push_back(std::move(notification.api_name));
                }
            }
        });
        for (const std::string &name : told) {
            applying = &name;
            try {
                unlock(name);
            } catch (...) {}
            applying = nullptr;
        }
    } catch (...) {}
}

}
