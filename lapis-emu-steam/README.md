# lapis-emu-steam

The Lapis Steam API emulator: a stripped copy of GBE (`gbe_fork`) that builds `steam_api64.dll`,
`steam_api.dll` and `libsteam_api.so`, plus `lapis-emu-prepare`, the small program that writes its
`steam_settings/` before each launch ([prepare/](prepare/)).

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

The bridge only reports the emulator's identity. The player's name, Steam ID and language, the owned DLC and the
achievement definitions come from `steam_settings/`, which the pack's prepare program writes before each launch
from what `lapis-core` hands it (see [docs/reference/prepare.md](../docs/reference/prepare.md) and
[steam-settings.md](../docs/reference/steam-settings.md)). Unlocks and progress are reported whether or not
`achievements.json` defines them.

## Extension package

[packaging/lapis-extension.windows.json](packaging/lapis-extension.windows.json) and
[packaging/lapis-extension.linux.json](packaging/lapis-extension.linux.json) are templates of the `lapis-extension.json`
manifest: an overlay that swaps the game's Steam library for the length of a run, puts [NOTICE.txt](NOTICE.txt)
beside it and runs its prepare program (`entryPoints[0]`, `overlay.prepare`) to write `steam_settings/`.
`lapis-extpack` (lapis-core) fills in `files` and `platforms` when it packs.

- `lapis-extension-windows.zip` holds `bin/steam_api64.dll` (replaces `steam_api64.dll`), `bin/steam_api.dll`
  (replaces `steam_api.dll`), `bin/lapis-emu-prepare.exe`, `NOTICE.txt`, `LICENSE`, `CREDITS.md` and the filled-in
  `lapis-extension.json`.
- `lapis-extension-linux.zip` holds `bin/x86/libsteam_api.so`, `bin/x64/libsteam_api.so`, `bin/lapis-emu-prepare`,
  `NOTICE.txt`, `LICENSE`, `CREDITS.md` and the manifest.

Both Linux builds ship: the two replace rules for `libsteam_api.so` carry `arch` `x86` and `x86_64`, and lapis-core
picks the one matching the ELF machine of the game's own library (a game whose library is neither fails the launch
with `overlay.archMismatch`).

## Packaging and releasing

- `just stage <windows|linux>` lays out the package files under `build/package/staging/<platform>` from the build
  outputs (it does not build).
- `just package <windows|linux>` stages, packs and verifies into `build/package/dist`. It needs either
  `LAPIS_EXTPACK` (path to `lapis-extpack`) or `LAPIS_CORE_DIR` (a lapis-core checkout, default `../lapis-core`, where
  it is built).
- CI's `package-check` job packs and verifies both packages.
- `.github/workflows/release.yml` runs on `v*` tags and calls lapis-core's `extension-release.yml`, which packs,
  verifies and publishes the packages. A tag with a pre-release part (`v0.2.0-beta.1`) becomes a GitHub prerelease.
  The release has `lapis-extension-windows.zip`, `lapis-extension-linux.zip` and `SHA256SUMS`.

## Building

Windows needs Visual Studio 2022 or its Build Tools (x64 and x86 C++ tools, and CMake, which comes with its C++
CMake tools) and `git`:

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
| Windows prepare program (x64) | `build/prepare/win-x64/Release/lapis-emu-prepare.exe` |
| Linux prepare program (x64) | `build/prepare/linux-x64/lapis-emu-prepare` |

## What was removed from upstream

- Every project except the regular `steam_api` library: experimental, steamclient, old lib, overlay renderer,
  networking sockets, tools and tests. No ARM64.
- The in-game overlay and everything only it used: its settings, sounds, fonts and `auto_accept_invite.txt`.
  Visuals belong to `lapis-hud`. `configs.overlay.ini` is still read for `[overlay::appearance]` `Icon_Size`.
- The DOS stub change and the fake code signing certificate.
- The old `lapis_bridge` IPC transport and its `LAPIS_*` environment overrides. See below for what replaced it.
