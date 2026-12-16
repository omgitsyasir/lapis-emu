# lapis-rpc-cpp client API

`shared/lapis-rpc-cpp` is the C++17 client for Lapis local IPC version 1. Its public API is
[client.hpp](../../shared/lapis-rpc-cpp/include/lapis/rpc/client.hpp) and
[types.hpp](../../shared/lapis-rpc-cpp/include/lapis/rpc/types.hpp), in `namespace lapis::rpc`.
Delivery order, coalescing and threading are described in the library's
[README](../../shared/lapis-rpc-cpp/README.md); the wire format is
[lapis-ipc.md @ v0.1.0-beta.8](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.8/protocol/v1/lapis-ipc.md).

`explicit Client(Config config = Config::from_environment(), Options options = {})` opens no
handle and starts no thread; with an invalid `Config` the client is `Disabled` and every call
does nothing. `~Client()` calls `stop()`. Copying is deleted. Every member is safe from any
thread, never throws and does no IO on the caller's thread. **Never construct, start, stop or
destroy a `Client` from `DllMain` or a static destructor.**

## Client

### client `start`

- **Since:** 0.1.0
- **Params:** `bool start()`
- **Result:** `true` when the I/O thread started. `false` when disabled, already stopped, or the thread or its event could not be created.
- **Errors:** Never throws.
- **Events:** `method hello`, then everything queued so far.
- **Example:** `client->start();`
- **Notes:** Calls made before `start()` are queued.

### client `stop`

- **Since:** 0.1.0
- **Params:** `void stop()`
- **Result:** Sends what it can for `Options::stop_flush`, then ends the thread, waiting at most `stop_wait` before leaving it behind. State becomes `Stopped`.
- **Errors:** Never throws. What is still queued is lost.
- **Events:** Queued messages.
- **Example:** `client->stop();`
- **Notes:** Idempotent and bounded in time. Do not unload the DLL while a left-behind thread could still run.

### client `state`

- **Since:** 0.1.0
- **Params:** `State state() const`
- **Result:** The current `type State`.
- **Errors:** —
- **Events:** —
- **Example:** `if (client->state() == lapis::rpc::State::Disabled) return;`
- **Notes:** —

### client `game_id`

- **Since:** 0.1.0
- **Params:** `std::string game_id() const`
- **Result:** The engine's id for this game from the `hello` result; empty until the first handshake.
- **Errors:** —
- **Events:** —
- **Example:** `std::string id = client->game_id();`
- **Notes:** —

### client `user_identity`

- **Since:** 0.1.0
- **Params:** `bool user_identity(const UserIdentity &identity)`
- **Result:** `true` = accepted for delivery (not yet delivered). `false` when disabled, stopped or the input is invalid.
- **Errors:** Never throws; delivery errors land in `diagnostics().last_error_code`.
- **Events:** `method userIdentity`.
- **Example:** `client->user_identity({"steam", "76561198000000000", "39734272", "Ada", "480"});`
- **Notes:** Identifiers are never changed to fit: an invalid `user_id`/`account_id` gives `false`. An invalid `app_id` is left out, not refused (the engine would refuse the whole call). Sent first, and again after every reconnect.

### client `achievement_unlocked`

- **Since:** 0.1.0
- **Params:** `bool achievement_unlocked(const Achievement &achievement)`
- **Result:** As `user_identity`. Also `false` for progress with `max` 0.
- **Errors:** Never throws; see `diagnostics()`.
- **Events:** `method achievementUnlocked`.
- **Example:** `client->achievement_unlocked({"steam", "ACH_COLLECTOR", std::nullopt, lapis::rpc::Progress{3, 10}});`
- **Notes:** Progress never replaces a waiting unlock; of two unlocks the earlier time is kept.

### client `rich_presence`

- **Since:** 0.1.0
- **Params:** `bool rich_presence(const RichPresence &presence)`
- **Result:** As `user_identity`.
- **Errors:** Never throws; see `diagnostics()`.
- **Events:** `method richPresence`.
- **Example:** `client->rich_presence({"steam", "In the caves", {{"level", "3"}}});`
- **Notes:** At most once a second per platform; a snapshot equal to the last one is ignored. Long text is cut at a code point boundary.

### client `stats_updated`

- **Since:** 0.2.0
- **Params:** `bool stats_updated(const Stats &stats)`
- **Result:** As `user_identity`. Also `false` when no entry is left after the checks below.
- **Errors:** Never throws; refusals (`ipc.tooManyStats`, `-32601` from an engine before IPC 1.1) land in `diagnostics()`.
- **Events:** `method statsUpdated`, possibly several.
- **Example:** `client->stats_updated({"steam", {{"kills", 42}, {"accuracy", 0.75}}});`
- **Notes:** Entries whose name is empty or over 256 bytes (names are never cut), and reals that are not finite, are dropped. Coalesced per platform: the latest value per name, at most one call per `stats_interval` and at most 100 entries a call; a larger update goes in several calls. At most 10000 names a run. Not resent after a reconnect. After `-32601` stats for the platform are dropped until the next connection. Known limit: names are cleaned of invalid UTF-8 before merging, so two names that differ only in invalid bytes become one entry and the later value wins.

### client `save_flush`

- **Since:** 0.1.0
- **Params:** `bool save_flush(std::string_view platform)`
- **Result:** As `user_identity`.
- **Errors:** Never throws; see `diagnostics()`.
- **Events:** `method saveFlush`.
- **Example:** `client->save_flush("steam");`
- **Notes:** A newer flush replaces a waiting one.

### client `suspend_request`

- **Since:** 0.1.0
- **Params:** `bool suspend_request(std::string_view platform)`
- **Result:** As `user_identity`, and also `false` unless currently connected.
- **Errors:** Never throws; refusals land in `diagnostics()`.
- **Events:** `method suspendRequest`.
- **Example:** `client->suspend_request("steam");`
- **Notes:** Never sent late: not queued while disconnected and not repeated after a reconnect. lapis-emu-steam does not call it.

### client `poll_notification`

- **Since:** 0.1.0
- **Params:** `bool poll_notification(Notification &out)`
- **Result:** `true` and the oldest notification in `out`, or `false` when there is none.
- **Errors:** —
- **Events:** Consumes `notification achievementUnlocked`, `suspended`, `resumed`.
- **Example:** `while (client->poll_notification(told)) { /* ... */ }`
- **Notes:** Call from your own loop; the I/O thread never calls your code. At most `max_notifications` wait; none is guaranteed.

### client `diagnostics`

- **Since:** 0.1.0
- **Params:** `Diagnostics diagnostics() const`
- **Result:** A `type Diagnostics` snapshot.
- **Errors:** —
- **Events:** —
- **Example:** `auto d = client->diagnostics();`
- **Notes:** Counts and stable codes only: never message text, payloads or the token.

## Types

`platform` everywhere is the store the game speaks for: 1..32 of `a-z`, `0-9` and `-` (upper
case is lowered).

### type `Config`

- **Since:** 0.1.0
- **Params:** `std::string endpoint`, `std::string token`.
- **Result:** `static Config from_environment()` reads `LAPIS_IPC_ENDPOINT` and `LAPIS_IPC_TOKEN`; both are empty unless both are set and valid. `bool valid()`: a local pipe `\\.\pipe\<name>` (Windows) or an absolute socket path that fits `sun_path` (POSIX), and a token of 1..512 bytes.
- **Errors:** —
- **Events:** —
- **Example:** `lapis::rpc::Client client{lapis::rpc::Config{"/run/user/1000/lapis.sock", token}};`
- **Notes:** A remote pipe (`\\server\pipe\...`) is never valid: it would send the token away.

### type `Options`

- **Since:** 0.1.0
- **Params:** `hello_timeout{5000}`, `response_timeout{10000}`, `write_timeout{2000}`, `backoff_min{100}`, `backoff_max{5000}`, `rate_limit_pause{500}`, `presence_interval{1000}`, `stats_interval{1000}` (since 0.2.0), `stop_flush{500}`, `stop_wait{750}` (all `std::chrono::milliseconds`), `max_pending = 4096`, `max_notifications = 256`.
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `lapis::rpc::Options options; options.stop_wait = std::chrono::milliseconds{100};`
- **Notes:** The defaults suit a game; tests shorten them.

### type `UserIdentity`

- **Since:** 0.1.0
- **Params:** `platform`, `user_id`, `account_id` (empty = omitted), `display_name` (empty = omitted), `app_id` (since 0.2.0; empty = omitted; sent as `appId` only when 1..64 of `A-Z a-z 0-9 - _ .`).
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `{"steam", "76561198000000000", "39734272", "Ada", "480"}`
- **Notes:** —

### type `Progress`

- **Since:** 0.1.0
- **Params:** `std::uint32_t current = 0`, `std::uint32_t max = 0`.
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `lapis::rpc::Progress{3, 10}`
- **Notes:** —

### type `Achievement`

- **Since:** 0.1.0
- **Params:** `platform`, `api_name`, `std::optional<system_clock::time_point> unlocked_at`, `std::optional<Progress> progress`.
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `{"steam", "ACH_FIRST_BLOOD", std::nullopt, std::nullopt}`
- **Notes:** Without `unlocked_at` an unlock takes the call time; it is not sent with progress. Progress below `max` is progress, at or above it an unlock; `max` 0 is refused.

### type `RichPresence`

- **Since:** 0.1.0
- **Params:** `platform`, `status`, `std::map<std::string, std::string> fields`.
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `{"steam", "In the caves", {{"level", "3"}}}`
- **Notes:** A full snapshot, not a change to the last one.

### type `StatValue`

- **Since:** 0.2.0
- **Params:** `enum class Kind { Integer, Real } kind`, `std::int64_t integer`, `double real`. Implicitly made from any integer type but `bool` (an `Integer`; an unsigned value above `INT64_MAX` becomes a `Real`) or any floating-point type (a `Real`).
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `lapis::rpc::StatValue kills = 42, accuracy = 0.75;`
- **Notes:** An `Integer` is sent as a JSON integer, a `Real` as a JSON real, even when it is whole (`42.0`).

### type `Stats`

- **Since:** 0.2.0
- **Params:** `platform`, `std::map<std::string, StatValue> values`.
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `{"steam", {{"kills", 42}, {"accuracy", 0.75}}}`
- **Notes:** The latest value of each named stat, not a delta. Names are 1..256 bytes and compared as given.

### type `Notification`

- **Since:** 0.1.0
- **Params:** `enum class Type { AchievementUnlocked, Suspended, Resumed } type`, `api_name` and `unlocked_at` (RFC 3339; both `AchievementUnlocked` only).
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `if (told.type == lapis::rpc::Notification::Type::AchievementUnlocked) { /* told.api_name */ }`
- **Notes:** None is guaranteed to arrive.

### type `State`

- **Since:** 0.1.0
- **Params:** `Disabled` (no usable Config), `Connecting` (also before `start()`), `Connected`, `Stopped` (`stop()` was called or the engine ended the run).
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `lapis::rpc::State::Connected`
- **Notes:** —

### type `Diagnostics`

- **Since:** 0.1.0
- **Params:** `std::uint64_t sent` (requests the engine accepted), `std::uint64_t dropped` (messages given up on), `std::string last_error_code`.
- **Result:** —
- **Errors:** —
- **Events:** —
- **Example:** `d.last_error_code == "ipc.rateLimited"`
- **Notes:** `last_error_code` is the spec's `data.code` or the numeric JSON-RPC code; never the token.
