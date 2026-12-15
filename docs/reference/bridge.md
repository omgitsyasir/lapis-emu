# Bridge: emulator hooks and wire messages

`lapis-emu-steam/lapis_bridge/` adapts the emulator's hooks to `lapis::rpc::Client`
([rpc-client.md](rpc-client.md)). Nothing happens unless the game was started by lapis-core,
that is unless `LAPIS_IPC_ENDPOINT` and `LAPIS_IPC_TOKEN` are set and valid
([env-vars.md](env-vars.md)). Hooks run on the game's threads: they never block on IO and never
throw. The platform is always `steam`.

The authoritative spec for params, bounds, errors and limits is
[lapis-ipc.md @ v0.1.0-beta.7](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.7/protocol/v1/lapis-ipc.md);
this page only says what lapis-emu sends and how.

## Hooks

All are free functions in `namespace lapis_bridge`, declared in
[lapis_bridge.h](../../lapis-emu-steam/lapis_bridge/lapis_bridge.h), all `noexcept`.

### bridge `start`

- **Since:** 0.1.0
- **Params:** `void start(uint32_t appid, uint64_t steam_id, const char *player_name)`. `appid` is sent as `appId` in decimal (since 0.2.0); 0 means unknown and is left out.
- **Result:** Creates the client from the environment; if it is not Disabled, queues the identity and starts the I/O thread. A second call does nothing.
- **Errors:** None visible: without a valid environment, or if the thread cannot start, the bridge stays off and every other hook does nothing.
- **Events:** `userIdentity` with `userId` = SteamID64 in decimal, `accountId` = its low 32 bits, `displayName` = the player name and `appId` = the app id (after `hello`).
- **Example:** `lapis_bridge::start(480, 76561198000000000ull, "Ada");`
- **Notes:** Called from the `Steam_Client` constructor (`dll/steam_client.cpp:74`). Pins the module so it is not unloaded under the I/O thread. Never call from `DllMain` or a static destructor.

### bridge `stop`

- **Since:** 0.1.0
- **Params:** `void stop()`
- **Result:** Closes the connection after trying for up to 750 ms to send what is queued, and forgets the presence keys and which achievements were reported. If the process is already exiting, the client is leaked instead of waited for.
- **Errors:** —
- **Events:** Whatever was still queued.
- **Example:** `lapis_bridge::stop();`
- **Notes:** Called first in `Steam_Client::~Steam_Client` (`dll/steam_client.cpp:202`). Idempotent.

### bridge `on_achievement_unlocked`

- **Since:** 0.1.0
- **Params:** `void on_achievement_unlocked(const std::string &api_name)`
- **Result:** Queues an unlock with the call time, the first time this run the name is unlocked (names compared ignoring case); later calls for the name do nothing.
- **Errors:** An empty or over-256-byte `api_name` is dropped silently and not remembered; past 10,000 distinct names in a run new names are dropped (the engine would refuse them with `ipc.tooManyAchievements`).
- **Events:** `achievementUnlocked` (unlock form).
- **Example:** `lapis_bridge::on_achievement_unlocked("ACH_FIRST_BLOOD");`
- **Notes:** Called from `Steam_User_Stats::set_achievement_internal` for a defined achievement (`dll/steam_user_stats_achievements.cpp:244`), for a name `steam_settings/achievements.json` does not define (`dll/steam_user_stats_achievements.cpp:224`: the file is missing, was not written by the launcher because it was over 256 KiB, is unparsable, or lacks the name) and with `achievements_bypass` (`dll/steam_user_stats_achievements.cpp:211`). For undefined names the game sees no change: `SetAchievement` still returns false, and nothing is stored or called back. An unlock that `apply_inbound` is applying is not echoed back (the name is compared ignoring case), and such a suppressed echo is not counted as reported. Forgotten by `stop`.

### bridge `on_achievement_progress`

- **Since:** 0.1.0
- **Params:** `void on_achievement_progress(const std::string &api_name, uint32_t current, uint32_t max)`
- **Result:** Queues progress (`current` of `max`); at or above `max` it is an unlock. Queued only when `current` and `max` differ from the last progress sent for the name this run and the name's unlock has not been sent this run.
- **Errors:** `max` of 0 or an invalid name is refused by the client and dropped silently.
- **Events:** `achievementUnlocked` (progress form).
- **Example:** `lapis_bridge::on_achievement_progress("ACH_COLLECTOR", 3, 10);`
- **Notes:** Called from `Steam_User_Stats::IndicateAchievementProgress` for a defined achievement (`dll/steam_user_stats_achievements.cpp:591`) and for a name `achievements.json` does not define (`dll/steam_user_stats_achievements.cpp:560`; the game still gets false).

### bridge `on_presence_set`

- **Since:** 0.1.0
- **Params:** `void on_presence_set(const char *key, const char *value)`. A null or empty `value` removes the key; a null `key` is ignored.
- **Result:** Updates the bridge's copy of the game's rich presence keys and queues the full snapshot.
- **Errors:** —
- **Events:** `richPresence`: the `status` key becomes `status`, the other keys `fields`.
- **Example:** `lapis_bridge::on_presence_set("status", "In the caves");`
- **Notes:** Called from `Steam_Friends::SetRichPresence` (`dll/steam_friends.cpp:1039`). The client sends at most one snapshot a second.

### bridge `on_presence_removed`

- **Since:** 0.1.0
- **Params:** `void on_presence_removed(const char *key)`
- **Result:** Same as `on_presence_set(key, nullptr)`.
- **Errors:** —
- **Events:** `richPresence` without the key.
- **Example:** `lapis_bridge::on_presence_removed("level");`
- **Notes:** Called from `Steam_Friends::SetRichPresence` with an empty value (`dll/steam_friends.cpp:1046`).

### bridge `on_presence_cleared`

- **Since:** 0.1.0
- **Params:** `void on_presence_cleared()`
- **Result:** Forgets every key and queues an empty snapshot.
- **Errors:** —
- **Events:** `richPresence` with `platform` only.
- **Example:** `lapis_bridge::on_presence_cleared();`
- **Notes:** Called from `Steam_Friends::ClearRichPresence` (`dll/steam_friends.cpp:1059`).

### bridge `on_saves_written`

- **Since:** 0.1.0
- **Params:** `void on_saves_written()`
- **Result:** Queues a save flush; bursts are coalesced by the client and the engine.
- **Errors:** —
- **Events:** `saveFlush`.
- **Example:** `lapis_bridge::on_saves_written();`
- **Notes:** Called after successful writes or deletes in `dll/steam_remote_storage.cpp` (`FileWrite` 93, `FileWriteAsync` 120, `FileDelete` 202, `FileWriteStreamClose` 279) and after `StoreStats` (`dll/steam_user_stats_stats.cpp:492`).

### bridge `on_stat_changed`

- **Since:** 0.2.0
- **Params:** `void on_stat_changed(const std::string &name, int32_t value)` and `void on_stat_changed(const std::string &name, float value)`. `name` is the emulator's internal, lower-cased stat name.
- **Result:** Queues the stat's new value with the client, which coalesces it (the latest value per name, at most one call a second, at most 100 entries a call). The `int32_t` overload sends a JSON integer; the `float` overload sends a JSON real written as the float's shortest decimal (`0.1f` goes as `0.1`, not `0.10000000149011612`).
- **Errors:** None visible. A non-finite float, or a name that is empty or over 256 bytes, is not sent.
- **Events:** `method statsUpdated`.
- **Example:** `lapis_bridge::on_stat_changed("stat_kills", int32_t{42});`
- **Notes:** Called in `dll/steam_user_stats_stats.cpp` from `Steam_User_Stats::set_stat_internal` (both the `int32` and the `float` form) after the new value is stored, from `update_avg_rate_stat_internal` when the average changes, and from `clear_stats_internal` for each stat whose value differs from its default, once that default is saved (like the setters, nothing is reported when the write fails). So `SetStat`, `UpdateAvgRateStat`, `ResetAllStats` and a game server's `UpdateUserStats` for the local player all report. Only real changes are sent: `set_stat_internal` returns early for a value equal to the cached one; the first write of a run is sent, since it is the latest value. Names are the emulator's lower-cased ones, because GBE treats `SetStat("Kills")` and `SetStat("kills")` as one stat stored under the lower-case name, and `ResetAllStats` knows only that key; reporting that one spelling keeps a stat one entry in the engine. Not reported: `GetStat` filling its cache from disk or defaults (no value changes), the initial stats received from a game server, other users' stats (`GetUserStat`, `RequestUserStats`), global stats, and the stats a game server holds for other players (`dll/steam_gameserver_stats.cpp`).

### bridge `apply_inbound`

- **Since:** 0.1.0
- **Params:** `void apply_inbound(const std::function<void(const std::string &)> &unlock)`
- **Result:** Takes every notification received since the last call and calls `unlock(apiName)` for each `achievementUnlocked`, on the caller's thread, outside the bridge's lock. Exceptions from `unlock` are swallowed.
- **Errors:** —
- **Events:** Consumes `achievementUnlocked`; `suspended` and `resumed` are taken and ignored.
- **Example:** `lapis_bridge::apply_inbound([](const std::string &name) { /* unlock name */ });`
- **Notes:** Called from `Steam_User_Stats::steam_run_callback` (`dll/steam_user_stats.cpp:456`), which skips achievements already achieved. `unlock` re-enters `on_achievement_unlocked`, which does not report the unlock back.

## Messages sent

JSON-RPC 2.0 requests, one per line, as `shared/lapis-rpc-cpp/src/codec.cpp` writes them. Keys
are camelCase; empty optional fields are left out.

### method `hello`

- **Since:** 0.1.0
- **Params:** `token` (from `LAPIS_IPC_TOKEN`), `protocolVersion` = 1.
- **Result:** `protocolVersion` and `gameId` (see `client game_id`).
- **Errors:** A wrong token, or no `hello` within 5 s, closes the connection without a reply; see the spec's Handshake section. The game is unaffected.
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","id":1,"method":"hello","params":{"token":"<token>","protocolVersion":1}}
  ```
- **Notes:** Sent by the client as the first line of every connection, not by the bridge. The token appears only in this line and is never logged.

### method `userIdentity`

- **Since:** 0.1.0
- **Params:** `platform`, `userId`, optional `accountId`, `displayName`, `appId`.
- **Result:** `{}`.
- **Errors:** `-32602` for bad params, `ipc.platformUnknown`; see the spec's Errors section.
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","id":2,"method":"userIdentity","params":{"platform":"steam","userId":"76561198000000000","accountId":"39734272","displayName":"Ada","appId":"480"}}
  ```
- **Notes:** Sent by `bridge start`; resent after every reconnect. `appId` is new in IPC 1.1 and lapis-emu 0.2.0: 1 to 64 of `A-Z a-z 0-9 - _ .`. An invalid one would make the engine refuse the whole call with `-32602`, so the client leaves it out instead and still sends the identity.

### method `achievementUnlocked`

- **Since:** 0.1.0
- **Params:** `platform`, `apiName`, and either `unlockedAt` (RFC 3339) or `current` and `max`.
- **Result:** `firstUnlock` and the stored time or progress.
- **Errors:** `library.invalidAchievement`, `ipc.tooManyAchievements`, `ipc.rateLimited`; see the spec.
- **Events:** The engine may answer a first unlock with `notification achievementUnlocked`.
- **Example:**
  ```
  {"jsonrpc":"2.0","id":3,"method":"achievementUnlocked","params":{"platform":"steam","apiName":"ACH_FIRST_BLOOD","unlockedAt":"2026-01-02T03:04:05Z"}}
  {"jsonrpc":"2.0","id":4,"method":"achievementUnlocked","params":{"platform":"steam","apiName":"ACH_COLLECTOR","current":3,"max":10}}
  ```
- **Notes:** Sent by `bridge on_achievement_unlocked` and `on_achievement_progress`. Sent for any name the game unlocks, defined in `achievements.json` or not.

### method `richPresence`

- **Since:** 0.1.0
- **Params:** `platform`, optional `status`, optional `fields` (string map).
- **Result:** `{}`.
- **Errors:** `-32602` over the spec's size bounds (the client cuts text to fit first).
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","id":5,"method":"richPresence","params":{"platform":"steam","status":"In the caves","fields":{"level":"3"}}}
  ```
- **Notes:** A full snapshot each time; sent by the `on_presence_*` hooks, at most once a second.

### method `statsUpdated`

- **Since:** 0.2.0
- **Params:** `platform`, `stats`: an object of stat name (1 to 256 bytes) to JSON number; an integer stays an integer.
- **Result:** `{}`.
- **Errors:** `-32602` for bad params (over 100 entries, a bad name, a value that is not a number); `ipc.tooManyStats` past 10000 different names of the game on the platform (nothing of that call is stored); `ipc.rateLimited`; `-32601` from an engine older than IPC 1.1, after which the client sends no more stats on that connection.
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","id":8,"method":"statsUpdated","params":{"platform":"steam","stats":{"stat_kills":42,"stat_accuracy":0.75}}}
  ```
- **Notes:** Sent by `bridge on_stat_changed`. The latest values, not a delta: the client merges what waits (the newer value of a name wins), sends at most one call a second per platform and at most 100 entries a call (a larger update goes in several calls, one a second, all at once when stopping), and drops new names past 10000 in a run. A refused batch is not retried; `ipc.rateLimited` sends it again after a pause. Not resent after a reconnect. See `statsUpdated` in [lapis-ipc.md @ v0.1.0-beta.7](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.7/protocol/v1/lapis-ipc.md).

### method `saveFlush`

- **Since:** 0.1.0
- **Params:** `platform`.
- **Result:** `scheduled`.
- **Errors:** `ipc.rateLimited`; see the spec.
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","id":6,"method":"saveFlush","params":{"platform":"steam"}}
  ```
- **Notes:** Sent by `bridge on_saves_written`.

### method `suspendRequest`

- **Since:** 0.1.0
- **Params:** `platform`.
- **Result:** `{}`.
- **Errors:** The engine's suspend refusals, such as `game.suspendUnsupported`; see the spec.
- **Events:** `notification suspended` if the engine suspends the game.
- **Example:**
  ```
  {"jsonrpc":"2.0","id":7,"method":"suspendRequest","params":{"platform":"steam"}}
  ```
- **Notes:** Available as `client suspend_request` but never called by the bridge. Never sent late.

## Notifications received

`achievementUnlocked` is both a method and a notification on purpose: the engine tells the
game about unlocks however they were reported.

### notification `achievementUnlocked`

- **Since:** 0.1.0
- **Params:** `apiName`, `unlockedAt`; the client ignores the optional `name`, `description`, `rarity`, `iconPath`.
- **Result:** —
- **Errors:** A notification without `apiName` is ignored.
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","method":"achievementUnlocked","params":{"apiName":"ACH_FIRST_BLOOD","unlockedAt":"2026-01-02T03:04:05Z"}}
  ```
- **Notes:** `bridge apply_inbound` unlocks it in the emulator without reporting it back. Not guaranteed to arrive.

### notification `suspended`

- **Since:** 0.1.0
- **Params:** `{}`
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","method":"suspended","params":{}}
  ```
- **Notes:** Read once the game runs again. The bridge ignores it.

### notification `resumed`

- **Since:** 0.1.0
- **Params:** `{}`
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:**
  ```
  {"jsonrpc":"2.0","method":"resumed","params":{}}
  ```
- **Notes:** The bridge ignores it.
