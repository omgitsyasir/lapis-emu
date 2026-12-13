# lapis-emu-steam

The Lapis Steam API emulator: a stripped copy of GBE (`gbe_fork`) that builds `steam_api64.dll`,
`steam_api.dll` and `libsteam_api.so`.

## Provenance and license

Ported from `gbe_fork` commit `9e4b2a5a`, itself a fork of Mr. Goldberg's Steam emulator. Licensed LGPL-3.0:
see [LICENSE](LICENSE) and [CREDITS.md](CREDITS.md). The credits are upstream's, so they also list components
that are no longer built here.

## Reporting to Lapis

[lapis_bridge](lapis_bridge/lapis_bridge.h) tells `lapis-core` about the run over
[shared/lapis-rpc-cpp](../shared/lapis-rpc-cpp): who is playing, achievement unlocks and progress, rich presence and
written saves, and it applies the achievements that `lapis-core` reports back. It is active only when
`LAPIS_IPC_ENDPOINT` and `LAPIS_IPC_TOKEN` are set, which `lapis-core` does for the games it starts. Without them,
or while nothing listens there, the library behaves as it would alone.

The bridge only reports the emulator's identity. To choose the player's name and Steam ID, the host writes
`steam_settings/configs.user.ini` (`[user::general]` `account_name`, `account_steamid`), for example through the
`extra_files` of an overlay binding.

Achievements are only known, and so only reported, when `steam_settings/achievements.json` defines them.

## Extension package

[packaging/lapis-extension.windows.json](packaging/lapis-extension.windows.json) and
[packaging/lapis-extension.linux.json](packaging/lapis-extension.linux.json) are templates of the `lapis-extension.json`
manifest: an overlay that swaps the game's Steam library for the length of a run and puts [NOTICE.txt](NOTICE.txt)
beside it. `lapis-extpack` (lapis-core) fills in `files`, `platforms`, `publisherKey` and `signature` when it packs.

- `lapis-extension-windows.zip` holds `bin/steam_api64.dll` (replaces `steam_api64.dll`), `bin/steam_api.dll`
  (replaces `steam_api.dll`), `NOTICE.txt`, `LICENSE`, `CREDITS.md` and the filled-in `lapis-extension.json`.
- `lapis-extension-linux.zip` holds `bin/libsteam_api.so`, `NOTICE.txt`, `LICENSE`, `CREDITS.md` and the manifest.

The overlay schema cannot select a file by architecture, and the 32-bit and 64-bit Linux builds are both named
`libsteam_api.so`, so the Linux package ships the x64 build only. While it is applied it replaces whatever
`libsteam_api.so` the game ships, so a 32-bit native Linux game will not start: do not bind it to 32-bit Linux games.

## Packaging and releasing

- `just stage <windows|linux>` lays out the package files under `build/package/staging/<platform>` from the build
  outputs (it does not build).
- `just package <windows|linux>` stages, packs, signs and verifies into `build/package/dist`. It needs
  `LAPIS_SIGNING_KEY` (the seed from `lapis-extpack keygen`) and either `LAPIS_EXTPACK` (path to `lapis-extpack`) or
  `LAPIS_CORE_DIR` (a lapis-core checkout, default `../lapis-core`, where it is built). Never commit a seed file.
- CI's `package-check` job packs and verifies both packages with an ephemeral key made for that run.
- `.github/workflows/release.yml` runs on `v*` tags and calls lapis-core's `extension-release.yml`. The seed is the
  secret `LAPIS_SIGNING_KEY` of the `release` environment and the public key is the repository variable
  `LAPIS_PUBLISHER_KEY`. The release has `lapis-extension-windows.zip`, `lapis-extension-linux.zip` and `SHA256SUMS`.

## Building

Windows needs Visual Studio 2022 or its Build Tools (x64 and x86 C++ tools) and `git`:

```powershell
./build.ps1
```

Linux needs `git`, `make` and the multilib toolchain (package list in
[`.github/workflows/lapis-emu-deps.yml`](../.github/workflows/lapis-emu-deps.yml)):

```sh
bash build.sh
```

`just verify` at the repository root runs this along with the other targets.

The first run clones the pins of [third-party.lock](third-party.lock) into `third-party/` and builds the
dependencies into `build/deps/`, which takes about 20 minutes. Later runs reuse them until `premake5-deps.lua` or
`third-party.lock` changes. `-DepsOnly` (`--deps-only`) stops after the dependencies.

Outputs:

| Platform | File |
| --- | --- |
| Windows x64 | `build/win/vs2022/release/regular/x64/steam_api64.dll` |
| Windows x86 | `build/win/vs2022/release/regular/x86/steam_api.dll` |
| Linux x64 | `build/linux/gmake/release/regular/x64/libsteam_api.so` |
| Linux x86 | `build/linux/gmake/release/regular/x86/libsteam_api.so` |

## What was removed from upstream

- Every project except the regular `steam_api` library: experimental, steamclient, old lib, overlay renderer,
  networking sockets, tools and tests. No ARM64.
- The in-game overlay and everything only it used: its settings, sounds, fonts and `auto_accept_invite.txt`.
  Visuals belong to `lapis-hud`. `configs.overlay.ini` is still read for `[overlay::appearance]` `Icon_Size`.
- The DOS stub change and the fake code signing certificate.
- The old `lapis_bridge` IPC transport and its `LAPIS_*` environment overrides. See below for what replaced it.
