# lapis-emu-steam

The Lapis Steam API emulator: a stripped copy of GBE (`gbe_fork`) that builds `steam_api64.dll`,
`steam_api.dll` and `libsteam_api.so`.

## Provenance and license

Ported from `gbe_fork` commit `9e4b2a5a`, itself a fork of Mr. Goldberg's Steam emulator. Licensed LGPL-3.0:
see [LICENSE](LICENSE) and [CREDITS.md](CREDITS.md). The credits are upstream's, so they also list components
that are no longer built here.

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
- The old `lapis_bridge` IPC transport and its `LAPIS_*` environment overrides. What is left in
  [lapis_bridge/lapis_bridge.h](lapis_bridge/lapis_bridge.h) is a set of empty hooks, to be implemented on top of
  `shared/lapis-rpc-cpp`.
