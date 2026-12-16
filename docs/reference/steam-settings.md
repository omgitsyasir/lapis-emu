# steam_settings/

The emulator reads its configuration from a `steam_settings/` folder beside each replaced
`steam_api` library (`steam_api64.dll`, `steam_api.dll`, `libsteam_api.so`). Lapis writes
`steam_appid.txt`, `configs.user.ini`, `configs.app.ini`, `achievements.json`,
`achievement_images/<n>.<ext>` and `stats.json` there.

Since 0.3.0 the pack's own prepare program `lapis-emu-prepare` ([prepare.md](prepare.md))
writes them at every launch, once per target folder lapis-core names, into the staging folder
the engine then lays over the game. Before, lapis-launcher wrote the first four
(`src-tauri/src/emulator_files.rs`, which the launcher is to delete). All text files are UTF-8
with `\n` line ends.

Only these files are Lapis surface. The rest of GBE's `steam_settings` format is inherited and
not documented here; GBE files Lapis does not write (`configs.main.ini`,
`supported_languages.txt`, `[user::saves]`, ...) keep GBE's defaults.

### file `steam_settings/steam_appid.txt`

- **Since:** 0.1.0
- **Params:** `canonicalId` of the prepare request.
- **Result:** The Steam app id followed by `\n`.
- **Errors:** A `canonicalId` that is not `steam:` and 1 to 10 digits (not all zeros) fails the prepare with `emulator.invalid_app_id` ([prepare.md](prepare.md)), and no file is written.
- **Events:** —
- **Example:**
  ```
  480
  ```
- **Notes:** Written by the emulator's prepare since 0.3.0.

### file `steam_settings/configs.user.ini`

- **Since:** 0.1.0
- **Params:** `storeIdentity` and `language` of the prepare request.
- **Result:** `[user::general]`, then in this order and only those it has: `account_name`, `account_steamid` (SteamID64) and `language`.
- **Errors:** —
- **Events:** The bridge reports this identity as `method userIdentity` ([bridge.md](bridge.md)).
- **Example:**
  ```
  [user::general]
  account_name=Ada
  account_steamid=76561198000000000
  language=english
  ```
- **Notes:** Written by the emulator's prepare since 0.3.0. The account keys are written only when `storeIdentity` has `platform` `steam` and its trimmed `userId` is the SteamID64 of a personal account (all digits, `76561197960265728` + 1 to `0xFFFFFFFF`); `account_name` is then `displayName` cleaned (control characters and `=` removed, white space trimmed, leading `[`, `#`, `;` dropped, at most 32 characters), or `Player` when that is empty. Otherwise neither key is written: Lapis never invents a SteamID, and GBE picks its own defaults and keeps them in its own global settings folder, not the game's. `language` is always written: the BCP 47 tag mapped to a Steam API name (`en` english, `de` german, `fr` french, `it` italian, `ja` japanese, `ko` koreana, `pl` polish, `ru` russian, `tr` turkish, `uk` ukrainian, `nl` dutch, `sv` swedish, `da` danish, `no`/`nb`/`nn` norwegian, `fi` finnish, `cs` czech, `hu` hungarian, `th` thai, `vi` vietnamese, `ar` arabic, `el` greek, `ro` romanian, `bg` bulgarian, `id`/`in` indonesian; `es` latam for region `419` or a Latin American or US region, else spanish; `pt` brazilian for `BR`, else portuguese; `zh` tchinese for script `Hant` or, without a script, region `TW`, `HK`, `MO`, else schinese); a value that already is one of the 30 Steam names is kept; anything else, or no language, is `english`. `[user::saves]` is never written, so saves stay in the emulator's own folder and the install's tree hash is unchanged.

### file `steam_settings/configs.app.ini`

- **Since:** 0.1.0
- **Params:** `dlc` of the prepare request.
- **Result:** `[app::dlcs]` with `unlock_all=0` (always: GBE's default is to unlock every DLC), then one `<app id>=<name>` line per DLC with `owned` `true` whose `canonicalId` is `steam:<valid app id>`, in request order, each id once; names are cleaned (control characters and `=` removed, white space trimmed).
- **Errors:** —
- **Events:** —
- **Example:**
  ```
  [app::dlcs]
  unlock_all=0
  1234560=Soundtrack
  ```
- **Notes:** Written by the emulator's prepare since 0.3.0.

### file `steam_settings/achievements.json`

- **Since:** 0.1.0
- **Params:** `achievements` of the prepare request.
- **Result:** A JSON array, pretty-printed with two spaces and no trailing newline, of `{name, displayName, description, hidden, icon, icongray}` in request order: `name` is the API name, `displayName` the name (or the API name), `description` the description (or `""`), `hidden` `"0"` or `"1"`, `icon` `achievement_images/<n>.<ext>` when the icon was copied, else `""`, `icongray` `""`.
- **Errors:** Not written when there are no achievements. There is no size cap and no description is dropped.
- **Events:** Unlocks and progress are reported as `method achievementUnlocked` whether or not they are defined here ([bridge.md](bridge.md)).
- **Example:**
  ```
  [
    {
      "name": "ACH_FIRST_BLOOD",
      "displayName": "First blood",
      "description": "Win a fight",
      "hidden": "0",
      "icon": "achievement_images/0.png",
      "icongray": ""
    }
  ]
  ```
- **Notes:** Written by the emulator's prepare since 0.3.0. Byte-compatible with the launcher's `serde_json::to_string_pretty`; the launcher's 256 KiB cap (compact form, descriptions left out, file dropped) is gone. The prepare call has no locked icon, so GBE shows no locked image.

### file `steam_settings/achievement_images/<n>.<ext>`

- **Since:** 0.3.0
- **Params:** `achievements[].iconPath` of the prepare request.
- **Result:** A byte copy of achievement `n`'s icon (`n` is its 0-based index); `<ext>` is the source's extension lower-cased when it is 1 to 8 letters or digits, else the file has no extension.
- **Errors:** An icon that is missing, not absolute, not a regular file or unreadable is left out (`icon` `""`), never an error. A copy that fails fails the prepare with `emulator.write_failed`.
- **Events:** —
- **Example:** `bin/steam_settings/achievement_images/0.png`
- **Notes:** Every icon is left out (and a stderr line says so) when listing them would pass the 1 MiB response line of `prepare`.

### file `steam_settings/stats.json`

- **Since:** 0.3.0
- **Params:** `stats` of the prepare request.
- **Result:** A JSON array, pretty-printed, of `{name, type, default, global}`: `type` is `int`, `float` or `avgrate` (lower-cased), `default` a string (`"0"` when absent), `global` `"0"`.
- **Errors:** Not written when no stat is. A stat of another type is skipped with a stderr line.
- **Events:** —
- **Example:**
  ```
  [
    {
      "name": "KILLS",
      "type": "int",
      "default": "0",
      "global": "0"
    }
  ]
  ```
- **Notes:** lapis-core sends `stats: []` until a provider supplies definitions, so it is not written today.
