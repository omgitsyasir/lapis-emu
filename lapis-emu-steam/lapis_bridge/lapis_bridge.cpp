// The adapter between the emulator's hooks and the Lapis IPC client. It uses no
// emulator header, so tests/ builds it on its own.
#include "lapis_bridge.h"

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

struct State {
    std::mutex mutex;
    std::unique_ptr<lapis::rpc::Client> client;  // null unless Lapis started the game
    std::map<std::string, std::string> presence;
};

// Never freed: a client must not be destroyed by a static destructor.
State &state()
{
    static State *const instance = new State;
    return *instance;
}

// The achievement apply_inbound is handing to the emulator on this thread.
thread_local const std::string *applying = nullptr;

// The emulator finds achievements ignoring case, so it may hand the engine's
// name back in the spelling of its own definitions.
bool same_name(const std::string &a, const std::string &b) noexcept
{
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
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

void start(uint32_t /*appid*/, uint64_t steam_id, const char *player_name) noexcept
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
    if (applying && same_name(*applying, api_name)) return;
    with_client([&](lapis::rpc::Client &client, State &) {
        client.achievement_unlocked({kPlatform, api_name, std::nullopt, std::nullopt});
    });
}

void on_achievement_progress(const std::string &api_name, uint32_t current, uint32_t max) noexcept
{
    with_client([&](lapis::rpc::Client &client, State &) {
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
