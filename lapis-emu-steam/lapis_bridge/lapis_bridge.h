// The places where the emulator will report to Lapis. Every hook does nothing for
// now: milestone 2b implements them on top of shared/lapis-rpc-cpp.
//
// Hooks run on the game's threads, so they must never block or throw.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace lapis_bridge {

// ---- lifetime ----

// Will open the IPC connection and send "userIdentity". Called when the emulated
// client is created. 2b must not start or stop a connection from DllMain or a
// static destructor.
inline void start(uint32_t /*appid*/, uint64_t /*steam_id*/, const char * /*player_name*/) noexcept {}

// Will close the connection. Called first when the emulated client is destroyed.
inline void stop() noexcept {}

// ---- achievements ----

// Will send "achievementUnlocked".
inline void on_achievement_unlocked(const std::string & /*api_name*/) noexcept {}

// Will send "achievementUnlocked" progress (current out of max).
inline void on_achievement_progress(const std::string & /*api_name*/, uint32_t /*current*/, uint32_t /*max*/) noexcept {}

// ---- rich presence ----

// Will send "richPresence" with the key set to the value.
inline void on_presence_set(const char * /*key*/, const char * /*value*/) noexcept {}

// Will send "richPresence" with the key removed.
inline void on_presence_removed(const char * /*key*/) noexcept {}

// Will send "richPresence" with every key removed.
inline void on_presence_cleared() noexcept {}

// ---- saves ----

// Will send "saveFlush". Called after stats or remote storage files were written
// or deleted successfully.
inline void on_saves_written() noexcept {}

// ---- inbound ----

// Will apply the engine's "achievementUnlocked" notifications received since the
// last call, on the caller's thread. `unlock` re-enters on_achievement_unlocked,
// so 2b must not report that unlock back to the engine.
inline void apply_inbound(const std::function<void(const std::string &)> & /*unlock*/) noexcept {}

}
