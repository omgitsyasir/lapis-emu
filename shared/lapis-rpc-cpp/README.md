# lapis-rpc-cpp

A small C++17 client for Lapis local IPC, version 1: how a game emulator talks to the engine
that started the game. The wire format is defined by `lapis-core`, in
`protocol/v1/lapis-ipc.md`.

It never blocks or crashes the host game, and does nothing when the game was not started by
Lapis. It prints nothing, writes no files and never puts the token anywhere but the `hello`
line.

## Use

```cpp
#include "lapis/rpc/client.hpp"

auto client = std::make_unique<lapis::rpc::Client>();  // reads the environment
client->start();

client->user_identity({"steam", "76561198000000000", "39734272", "Ada", "480"});
client->achievement_unlocked({"steam", "ACH_FIRST_BLOOD", std::nullopt, std::nullopt});
client->achievement_unlocked({"steam", "ACH_COLLECTOR", std::nullopt, lapis::rpc::Progress{3, 10}});
client->rich_presence({"steam", "In the caves", {{"level", "3"}}});
client->stats_updated({"steam", {{"kills", 42}, {"accuracy", 0.75}}});
client->save_flush("steam");
client->suspend_request("steam");

// From your own loop:
lapis::rpc::Notification told;
while (client->poll_notification(told)) { /* ... */ }

client->stop();
```

With CMake: `add_subdirectory(shared/lapis-rpc-cpp)` and link `lapis::rpc`.

## What a call means

- `true` means **accepted for delivery**, not delivered. `false` means the client is disabled
  or stopped, the input is invalid, or (`suspend_request` only) it is not connected.
- A call checks its input, copies it under a short lock and wakes the I/O thread. It does no
  IO. Calls made before `start()` are queued.
- Text that is too long is cut at a code point boundary, and bytes that are not UTF-8 are
  replaced. Identifiers (`user_id`, `account_id`, `api_name`) are never changed to fit: the
  call returns `false` instead.
- Achievement progress with a `max` of 0 also returns `false`: the engine refuses it.
- An invalid `app_id` is left out of the identity, not refused: the engine would refuse the
  whole call. Stat names are never cut either: an entry whose name is empty or over 256 bytes
  is dropped, as is a real that is not finite; `stats_updated` returns `false` when nothing is
  left.

## Delivery

One request is in flight at a time. While there is no connection, messages wait:

- A newer message about the same thing replaces the waiting one. Progress never replaces a
  waiting unlock, and of two unlocks the earlier time is kept.
- Identity goes first. Rich presence is sent at most once a second for each platform, and a
  snapshot equal to the last one is ignored.
- After a reconnect the last identity and presence are sent again. A request that was in
  flight is repeated, except a suspend, which is never sent late.
- Stats are coalesced per platform: the latest value of each name, at most one call per
  `stats_interval` (1 s) and at most 100 entries a call; a larger update goes in several calls,
  one an interval (all at once when stopping). They are not resent after a reconnect. An
  engine before IPC 1.1 answers `-32601`; then stats for that platform are dropped until the
  next connection. At most 10000 names a run; values of new names past that are dropped.
- At most `max_pending` (4096) messages wait; then the oldest is dropped.

`diagnostics()` counts accepted and dropped messages and keeps the last error code. What is
still waiting after `stop()` has spent `stop_flush` (500 ms) is lost.

The engine allows a run 100 requests at once and then 20 a second, so a large burst of
unlocks takes a while.

## Threads and lifetime

- Every call is safe from any thread and throws nothing.
- `start()` makes one I/O thread. It never calls your code; take notifications with
  `poll_notification()`.
- **Never construct, start, stop or destroy a `Client` from `DllMain` or a static
  destructor.** Joining a thread under the loader lock deadlocks, and at process exit Windows
  has already killed the thread. In a DLL, create the `Client` on the heap, call `stop()`
  from the DLL's shutdown export, and leak it if that export is never called.
- `stop()` waits at most `stop_wait` (750 ms) and then leaves the thread behind. Don't unload
  the DLL while that could happen.

## Adopting it in lapis-emu-steam (M2)

- The sources compile with only `include/`, `src/` and `third_party/` on the include path,
  with no generated headers, so premake can glob `src/*.cpp`. Each platform file guards
  itself. `third_party/nlohmann` is private to the library.
- The CMake build uses the static MSVC runtime (`LAPIS_RPC_STATIC_RUNTIME`), as GBE does.
- Keep a thin adapter in `lapis_bridge/`: start in the `Steam_Client` constructor, stop in
  `SteamAPI_Shutdown`, poll in `Steam_User_Stats::steam_run_callback`.
- The adapter owns the Steam specifics. `SetRichPresence` key/value changes become a full
  `RichPresence` (`status` key to `status`, the rest to `fields`). The platform is `steam`,
  and `account_id` is the low 32 bits of the SteamID64.
- Call `save_flush` after remote storage writes and stats saves; bursts are coalesced.

## Trying it

`lapis_rpc_probe [seconds] [--suspend]` sends one of each message and prints notifications
and diagnostics. Start it from Lapis, or set `LAPIS_IPC_ENDPOINT` and `LAPIS_IPC_TOKEN`.

## Tests

`just verify` from the repository root builds and tests x64 and x86. `test_client_stats` covers
stats end to end, and `test_fixtures` replays lapis-core's conformance fixtures, vendored in
`tests/fixtures/` (see its `SOURCE.txt`); `just fixtures-check` compares them with lapis-core.
