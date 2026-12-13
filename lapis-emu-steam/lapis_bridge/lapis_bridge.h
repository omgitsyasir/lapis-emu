// The places where the emulator reports to Lapis, over shared/lapis-rpc-cpp.
// Nothing happens unless the engine started the game, that is unless
// LAPIS_IPC_ENDPOINT and LAPIS_IPC_TOKEN are set and valid.
//
// Hooks run on the game's threads, so they never block on IO or throw.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace lapis_bridge {

// ---- lifetime ----

// Opens the IPC connection and sends "userIdentity". Called when the emulated
// client is created. Never call this or stop() from DllMain or a static
// destructor.
void start(uint32_t appid, uint64_t steam_id, const char *player_name) noexcept;

// Closes the connection, after trying for up to 750 ms to send what is queued.
// Called first when the emulated client is destroyed.
void stop() noexcept;

// ---- achievements ----

// Sends "achievementUnlocked".
void on_achievement_unlocked(const std::string &api_name) noexcept;

// Sends "achievementUnlocked" progress (current out of max).
void on_achievement_progress(const std::string &api_name, uint32_t current, uint32_t max) noexcept;

// ---- rich presence ----

// Each of these sends "richPresence" with every key the game has set. An empty
// value removes its key.
void on_presence_set(const char *key, const char *value) noexcept;
void on_presence_removed(const char *key) noexcept;
void on_presence_cleared() noexcept;

// ---- saves ----

// Sends "saveFlush". Called after stats or remote storage files were written or
// deleted successfully.
void on_saves_written() noexcept;

// ---- inbound ----

// Applies the engine's "achievementUnlocked" notifications received since the
// last call, on the caller's thread. `unlock` re-enters on_achievement_unlocked,
// which does not report that unlock back to the engine.
void apply_inbound(const std::function<void(const std::string &)> &unlock) noexcept;

}
