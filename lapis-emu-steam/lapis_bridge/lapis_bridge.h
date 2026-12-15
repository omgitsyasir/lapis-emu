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

// Opens the IPC connection and sends "userIdentity", with appid as appId
// (left out when 0). Called when the emulated client is created. Never call this or stop() from DllMain or a static
// destructor.
void start(uint32_t appid, uint64_t steam_id, const char *player_name) noexcept;

// Closes the connection, after trying for up to 750 ms to send what is queued,
// and forgets which achievements were reported. Called first when the emulated
// client is destroyed.
void stop() noexcept;

// ---- achievements ----

// A run reports at most 10,000 distinct achievement names (the engine's cap);
// later new names are dropped.

// Sends "achievementUnlocked" the first time this run a name is unlocked (names
// compared ignoring case). Called for every name the game unlocks, whether
// achievements.json defines it or not.
void on_achievement_unlocked(const std::string &api_name) noexcept;

// Sends "achievementUnlocked" progress (current out of max) when it differs from
// the last progress sent for the name, and never after the name's unlock was
// sent this run.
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

// ---- stats ----

// Sends "statsUpdated" with the stat's new value, coalesced by the client.
// Called when a stored stat's value changes, with the emulator's internal
// (lower-cased) name. A float goes as its shortest decimal (0.1f as 0.1).
// Non-finite values and names that are empty or over 256 bytes are not sent.
void on_stat_changed(const std::string &name, int32_t value) noexcept;
void on_stat_changed(const std::string &name, float value) noexcept;

// ---- inbound ----

// Applies the engine's "achievementUnlocked" notifications received since the
// last call, on the caller's thread. `unlock` re-enters on_achievement_unlocked,
// which does not report that unlock back to the engine.
void apply_inbound(const std::function<void(const std::string &)> &unlock) noexcept;

}
