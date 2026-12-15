# steam_settings/

The emulator reads its configuration from a `steam_settings/` folder beside each replaced
`steam_api` library (`steam_api64.dll`, `steam_api.dll`, `libsteam_api.so`). Lapis writes four
files there.

Today lapis-launcher writes them (`src-tauri/src/emulator_files.rs`, as overlay text files
handed to lapis-core) at launch. From P3 the emulator writes them itself: TODO (P3).

Only these four files are Lapis surface. The rest of GBE's `steam_settings` format is
inherited and not documented here.

### file `steam_settings/steam_appid.txt`

- **Since:** 0.1.0
- **Params:** —
- **Result:** The Steam app id followed by `\n`.
- **Errors:** An app id that is not 1 to 10 digits fails with the engine error `emulator.invalidAppId`, and none of the four files is generated.
- **Events:** —
- **Example:**
  ```
  480
  ```
- **Notes:** Emulator writes: TODO (P3).

### file `steam_settings/configs.user.ini`

- **Since:** 0.1.0
- **Params:** —
- **Result:** `[user::general]` with `account_name`, `account_steamid` (SteamID64) and `language`.
- **Errors:** —
- **Events:** The bridge reports this identity as `method userIdentity` ([bridge.md](bridge.md)).
- **Example:**
  ```
  [user::general]
  account_name=Ada
  account_steamid=76561198000000000
  language=english
  ```
- **Notes:** `[user::saves]` is never written, so saves stay in the emulator's own folder and the install's tree hash is unchanged. Emulator writes: TODO (P3).

### file `steam_settings/configs.app.ini`

- **Since:** 0.1.0
- **Params:** —
- **Result:** `[app::dlcs]` with `unlock_all=0`, then one `<dlc id>=<name>` line per owned DLC (ids that are not 1 to 10 digits are skipped; `=` and control characters are removed from names).
- **Errors:** —
- **Events:** —
- **Example:**
  ```
  [app::dlcs]
  unlock_all=0
  1234560=Soundtrack
  ```
- **Notes:** Emulator writes: TODO (P3).

### file `steam_settings/achievements.json`

- **Since:** 0.1.0
- **Params:** —
- **Result:** A JSON array (pretty-printed) of `{name, displayName, description, hidden, icon, icongray}`; `hidden` is `"0"` or `"1"`, the icons are `""`.
- **Errors:** Not written when there are no achievements, or when the text would exceed 256 KiB. Without it the emulator still reports unlocks and progress by API name ([bridge.md](bridge.md)); the game just sees no achievements defined.
- **Events:** Unlocks and progress are reported as `method achievementUnlocked` whether or not they are defined here.
- **Example:**
  ```
  [{"name":"ACH_FIRST_BLOOD","displayName":"First blood","description":"Win a fight","hidden":"0","icon":"","icongray":""}]
  ```
- **Notes:** `name` is the achievement's API name. Emulator writes: TODO (P3). The launcher's note for an omitted file ("they will not be reported") is out of date since P2-emu-01: TODO (P2-emu-01, lapis-launcher `emulator_files.rs`).
