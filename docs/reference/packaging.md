# Packaging and release

lapis-emu-steam ships as a lapis-core extension package, one per platform. The manifest
format is [lapis-extension.schema.json @ v0.1.0-beta.8](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.8/protocol/v1/lapis-extension.schema.json)
(manifest schema version 2; `entryPoints`, `overlay.prepare`, `overlay.prepareOptional` and
`replace[].arch` since v0.1.0-beta.8); releases and package integrity follow
[lapis-extension-releases.md](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.8/protocol/v1/lapis-extension-releases.md) and
[lapis-extension-package.md](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.8/protocol/v1/lapis-extension-package.md).
The scripts are in [packaging/](../../packaging/); recipes in [recipes.md](recipes.md).

## Manifests

Templates in [lapis-emu-steam/packaging/](../../lapis-emu-steam/packaging/). Both have
`schemaVersion` 2, `id` `lapis-emu-steam`, `version` `0.3.0`,
`kind` `Overlay`, `provides` `["overlay:steam-emulator"]` and `permissions` `["gameFiles"]`.
Since 0.3.0 both carry `entryPoints` (the prepare program, [prepare.md](prepare.md)) and
`overlay.prepare: true`, `overlay.prepareOptional: false`: before each launch the engine runs the
program, which writes `steam_settings/` ([steam-settings.md](steam-settings.md)).
Since the v0.3.0-beta.2 release both also declare `overlay.role` `emulator` and `overlay.emulates`
`steam` (core fields since v0.1.0-beta.7): core lists the pack as an emulator, not a patch (its
default), so hosts offer it for binding and read the Steam app id from the game's `steam:`
canonical id. v0.3.0-beta.1 lacked both; `test_manifest` now fails if either is missing.
Packages carry no `publisherKey` or `signature`; `lapis-extpack` fills in only `files` (path,
size, BLAKE3) and `platforms` when it packs.

### manifest `lapis-extension.windows.json`

- **Since:** 0.1.0
- **Params:** `platforms` `["windows"]`; `displayName` "Lapis Steam Emulator"; `entryPoints` `["bin/lapis-emu-prepare.exe"]`.
- **Result:** `overlay.replace`: `steam_api64.dll` from `bin/steam_api64.dll` (x64 build) and `steam_api.dll` from `bin/steam_api.dll` (x86 build), no `arch`. `overlay.add`: `lapis-emu-steam.NOTICE.txt` from `NOTICE.txt`, `beside` each of the two libraries. `overlay.role` `emulator`, `overlay.emulates` `steam`. `overlay.prepare` `true`, `overlay.prepareOptional` `false`. The staging folder also holds `bin/lapis-emu-prepare.exe`.
- **Errors:** `just stage windows` fails when a build output (the prepare program included) or `NOTICE.txt`, `LICENSE`, `CREDITS.md` is missing; `lapis-extpack pack`/`verify` reject a manifest the schema refuses.
- **Events:** —
- **Example:** `just package windows` → `build/package/dist/lapis-extension-windows.zip`
- **Notes:** Every file in the staging folder must be one the manifest refers to.

### manifest `lapis-extension.linux.json`

- **Since:** 0.1.0
- **Params:** `platforms` `["linux"]`; `displayName` "Lapis Steam Emulator"; `entryPoints` `["bin/lapis-emu-prepare"]`.
- **Result:** `overlay.replace`: two rules for `libsteam_api.so`, from `bin/x86/libsteam_api.so` with `arch` `x86` and from `bin/x64/libsteam_api.so` with `arch` `x86_64`. `overlay.add`: `lapis-emu-steam.NOTICE.txt` from `NOTICE.txt` `beside` it. `overlay.role` `emulator`, `overlay.emulates` `steam`. `overlay.prepare` `true`, `overlay.prepareOptional` `false`.
- **Errors:** As the Windows manifest.
- **Events:** —
- **Example:** `just package linux` → `build/package/dist/lapis-extension-linux.zip`
- **Notes:** Since 0.3.0 (P7-emu-01) both builds ship and the engine picks the rule by the ELF machine of the game's `libsteam_api.so`; the former 64-bit-only limit is gone. A game file whose machine is neither x86 nor x86_64 (or cannot be read) fails the launch with `overlay.archMismatch`.

## Release flow

Pushing a `v*` tag (or running `release.yml` by hand with an existing tag) builds both
platforms, stages them as the artifacts `staging-windows` and `staging-linux`, and calls
lapis-core's reusable `extension-release.yml@v0.1.0-beta.8` with `core-ref: v0.1.0-beta.8`. That
workflow packs, verifies and publishes the packages with a `SHA256SUMS` file; no key or secret is
involved. The tag must be `v<semver>`, and its version overrides the template's `version`. A tag
whose version has a pre-release part (`v0.2.0-beta.1`) becomes a GitHub prerelease; a plain
`v<semver>` becomes a stable release. `verify.yml`'s `package-check` job does the same packing
and verification on every push, without publishing.

## Pinned lapis-core

The single pin is **v0.1.0-beta.8**, in three places that are bumped together. The tag must exist
before a change pinning it ships (CI's `package-check` and `release.yml` check it out):

- `.github/workflows/verify.yml`: `env.LAPIS_CORE_REF`
- `.github/workflows/release.yml`: `uses: .../extension-release.yml@v0.1.0-beta.8`
- `.github/workflows/release.yml`: `core-ref: v0.1.0-beta.8`

The fixtures vendored in `shared/lapis-rpc-cpp/tests/fixtures/` move with it: the first line
of their `SOURCE.txt` names the same tag, which `just fixtures-check` checks
([recipes.md](recipes.md)).

Links in this reference to lapis-core documents use the same tag.

## Building against unreleased lapis-core (local development)

The roadmap's §4.3 recipe (a gitignored `.cargo/config.toml` with a `[patch]` pointing at a
local lapis-core) does not apply here: lapis-emu has no Rust crates or `Cargo.toml`, so there is
no such file. Its only build-time dependency on lapis-core is `lapis-extpack`; the manifest
schema and the IPC spec are documents.

The local equivalent: `just package <platform>` uses `LAPIS_EXTPACK` if set, else builds
`lapis-extpack` with cargo from `LAPIS_CORE_DIR` (default `../lapis-core`). Checking out any
lapis-core rev there, or pointing `LAPIS_CORE_DIR` at another checkout, packages against it.
CI always uses the pinned tag. See [env-vars.md](env-vars.md).

```
git -C ../lapis-core checkout main
just package windows
```
