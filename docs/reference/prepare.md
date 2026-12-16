# Prepare program

Since 0.3.0, lapis-emu-steam implements lapis-core's overlay `prepare` call
([lapis-extension-sidecar.md @ v0.1.0-beta.8](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.8/protocol/v1/lapis-extension-sidecar.md#prepare-host-to-sidecar))
with its own program, `bin/lapis-emu-prepare.exe` (Windows) and `bin/lapis-emu-prepare`
(Linux), built from `lapis-emu-steam/prepare/`. Before each launch of a game the pack is bound
to, the engine runs it once; it writes the emulator's `steam_settings/` files
([steam-settings.md](steam-settings.md)) into the staging folder, and the engine lays them over
the game with the pack's own files.

Both manifest templates ([packaging.md](packaging.md)) declare it as `entryPoints[0]` and set
`overlay.prepare: true` and `overlay.prepareOptional: false`. A failed prepare stops the launch
(`overlay.prepareFailed`): without its `steam_settings/` the emulator would run with GBE's
defaults (every DLC unlocked, a random SteamID kept globally, no app id), which is wrong and
silent.

Sidecar error codes (`error.data.code`) must match `^[a-z0-9][a-z0-9._-]{0,63}$`, lowercase
only, so the launcher's `emulator.invalidAppId` became `emulator.invalid_app_id` here. The
codes are listed below; `just docs-check` finds every `emulator.*` literal in
`lapis-emu-steam/prepare/src/`.

### contract `prepare`

- **Since:** 0.3.0
- **Params:** The request's params. Read: `canonicalId` (string, `steam:<app id>`), `installDir` (string, only to refuse a `stagingDir` inside it), `stagingDir` (string, absolute, existing), `targetDirs` (array of string), `achievements` (`apiName`, `name`, `description`, `hidden`, `iconPath`), `dlc` (`canonicalId`, `name`, `owned`; `storeId` is type-checked only), `stats` (`apiName`, `type`, `default`), `language` (BCP 47 tag), `storeIdentity` (`platform`, `userId`, `displayName`). Ignored: `protocolVersion`, `dataDir`, `gameId`, `title`, `metadata`, `achievements[].unlockedAt`, `storeIdentity.accountId` and any member it does not know.
- **Result:** `{"files": [...]}`: for each target folder `D` (deduplicated ignoring ASCII case, first spelling kept), in this order, `D/steam_settings/steam_appid.txt`, `configs.user.ini`, `configs.app.ini`, `achievements.json` (when there are achievements), `achievement_images/<n>.<ext>` (one per usable icon), `stats.json` (when a stat is written). `D` is left out for `""`. See [steam-settings.md](steam-settings.md) for the contents.
- **Errors:** A JSON-RPC error with `data.code` one of `emulator.parse_error`, `emulator.unknown_method`, `emulator.invalid_params`, `emulator.invalid_app_id`, `emulator.unsafe_path`, `emulator.write_failed`, `emulator.result_too_large` (entries below). Messages are English, never carry identity values and name a path only when it is a `targetDirs` entry or a prepared file's path relative to `stagingDir`.
- **Events:** Log lines on stderr, each prefixed `lapis-emu-prepare: ` (the transfer or launch log shows them as `[stderr] ...`): a summary such as `wrote 8 files in 2 folders for steam:70`, `icons left out: the file list would exceed 1 MiB`, `stat <n> skipped: unknown type`. Never the request, identity values or the environment.
- **Example:**
  ```
  {"jsonrpc":"2.0","id":1,"method":"prepare","params":{"canonicalId":"steam:70","installDir":"/games/hl","stagingDir":"/data/stage/hl","targetDirs":[""],"achievements":[],"stats":[],"dlc":[]}}
  {"jsonrpc":"2.0","id":1,"result":{"files":["steam_settings/steam_appid.txt","steam_settings/configs.user.ini","steam_settings/configs.app.ini"]}}
  ```
- **Notes:** One line in, one line out: it reads one request line from stdin (it does not wait for EOF; a trailing `\r` is dropped), writes exactly one compact response line ending in `\n` to stdout and exits 0, after an error response too (2 only when stdout cannot be written). It writes only inside `stagingDir`: never into `installDir` or `dataDir`, never through a link, and it reads no environment variable (so `LAPIS_IPC_TOKEN` or secrets cannot leak). Every check runs before anything is written. An empty `targetDirs` succeeds with `files: []`. When the response would pass the 1 MiB line limit of `prepare`, icons are left out (`icon` `""`); if it is still too long the run fails with `emulator.result_too_large`. The engine's 1 GiB total cap is the engine's (`overlay.prepareTooLarge`). The response's `id` echoes the request's when it is an integer or a string, else `1`. Built for x64 only (Windows `/MT`, Linux with static libstdc++/libgcc); Windows on ARM runs it emulated.

### error `emulator.parse_error`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32700`, `retryable: false`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32700,"message":"the request is not one JSON object on one line","data":{"code":"emulator.parse_error","retryable":false}}}`
- **Notes:** stdin ended before a line, or the line is not one JSON object.

### error `emulator.unknown_method`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32601`, `retryable: false`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32601,"message":"only the method prepare is known","data":{"code":"emulator.unknown_method","retryable":false}}}`
- **Notes:** `method` is missing or is not `prepare`.

### error `emulator.invalid_params`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32602`, `retryable: false`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32602,"message":"targetDirs is not an array of strings","data":{"code":"emulator.invalid_params","retryable":false}}}`
- **Notes:** `params` is not an object; `canonicalId` or `stagingDir` is not a string; `targetDirs` is not an array of strings; `achievements`, `dlc` or `stats` is present but not an array of objects; an entry has a wrong type (`apiName` must be a non-empty string; `name`, `description`, `iconPath`, `storeId` a string or null; `hidden`, `owned` a boolean or null; `dlc[].canonicalId` and `stats[].type` strings); `installDir` or `language` is present, not null and not a string; `storeIdentity` is present, not null and not an object, or its `userId` is not a string. Unknown members are ignored everywhere.

### error `emulator.invalid_app_id`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32000`, `retryable: false`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"canonicalId is not a Steam app id ('steam:' and 1 to 10 digits)","data":{"code":"emulator.invalid_app_id","retryable":false}}}`
- **Notes:** `canonicalId` is not `steam:` followed by 1 to 10 ASCII digits, not all zeros (the launcher's rule, which reported `emulator.invalidAppId`). Nothing is written.

### error `emulator.unsafe_path`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32000`, `retryable: false`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"targetDirs entry \"../x\" is not a safe relative folder","data":{"code":"emulator.unsafe_path","retryable":false}}}`
- **Notes:** `stagingDir` is not an absolute path to an existing folder, or is `installDir` or inside it (when `installDir` is absolute and exists); a `targetDirs` entry is not `""` or `/`-separated segments without empty, `.` or `..` segments, `\`, `:` or control characters, a segment ending in `.` or a space, or a reserved Windows name (`CON`, `PRN`, `AUX`, `NUL`, `COM1`–`COM9`, `LPT1`–`LPT9`, with or without an extension), or starts with `.lapis-vanilla`; a prepared file's path would be over 240 bytes (lapis-core's overlay path limit); a folder to write is a link, not a folder, or resolves outside `stagingDir`; a file to write already exists as a link. Nothing (more) is written.

### error `emulator.write_failed`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32000`, `retryable: true`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"writing a file in the staging folder failed","data":{"code":"emulator.write_failed","retryable":true}}}`
- **Notes:** Creating a folder, writing a file or copying a usable icon into `stagingDir` failed (disk full, permissions), or the run failed unexpectedly. Files already written are left; the engine empties and removes `stagingDir`.

### error `emulator.result_too_large`

- **Since:** 0.3.0
- **Params:** —
- **Result:** JSON-RPC code `-32000`, `retryable: false`.
- **Errors:** —
- **Events:** The engine fails the launch with `overlay.prepareFailed`.
- **Example:** `{"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"the list of prepared files would exceed 1 MiB","data":{"code":"emulator.result_too_large","retryable":false}}}`
- **Notes:** Even without icons the response line would pass the 1 MiB stdout line limit of `prepare` (thousands of target folders). Checked before anything is written.
