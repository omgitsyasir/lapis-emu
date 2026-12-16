# lapis-emu reference

`docs/reference/` is the reference for every public surface of lapis-emu: the hooks the
emulator calls, the shared IPC client, the wire messages it sends and receives, the
environment variables it and the packaging scripts read, the overlay prepare program
`lapis-emu-prepare` and its error codes, the `steam_settings/` files it writes, the extension
manifests and the `just` recipes. It follows the documentation standard of the Lapis roadmap
(ROADMAP §3) and is kept current in the same change as the code it describes.

## Doc standard

Every surface is one entry with this template:

| Field | Meaning |
| :--- | :--- |
| Name | The entry's heading |
| Since | The `lapis-emu-steam` version that introduced it (the manifest `version` is `0.3.0` today; entries from the first release say `0.1.0`) |
| Params | Inputs: arguments, fields, recipe parameters |
| Result | What it returns or produces |
| Errors | How it fails, and what the caller sees |
| Events | Messages or notifications it causes |
| Example | A short call, command or JSON line |
| Notes | Anything else: call sites, limits, caveats |

`—` means not applicable. A gap is written `TODO (<roadmap id>)`, never left blank.

Protocols owned by another repo are linked at the pinned lapis-core tag, never copied. The
authoritative IPC spec is
[lapis-ipc.md @ v0.1.0-beta.8](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.8/protocol/v1/lapis-ipc.md).

## Entry convention

An entry is a level-3 heading of exactly this form, followed (before the next `##` or `###`
heading) by the seven bullet labels:

```
### <kind> `<name>`

- **Since:** 0.1.0
- **Params:** ...
- **Result:** ...
- **Errors:** ...
- **Events:** ...
- **Example:** ...
- **Notes:** ...
```

Headings inside fenced code blocks are ignored. The kinds:

| Kind | Checked against |
| :--- | :--- |
| `bridge` | Free functions of `lapis-emu-steam/lapis_bridge/lapis_bridge.h` |
| `client` | Public member functions of `lapis::rpc::Client` (`shared/lapis-rpc-cpp/include/lapis/rpc/client.hpp`) |
| `type` | Top-level `struct` / `enum class` of `shared/lapis-rpc-cpp/include/lapis/rpc/types.hpp` |
| `method` | Wire methods the client sends (`shared/lapis-rpc-cpp/src/codec.cpp`, `hello` included) |
| `notification` | Notifications the client accepts (`shared/lapis-rpc-cpp/src/codec.cpp`) |
| `env` | `LAPIS_*` variables read by the bridge, the client and `packaging/*.ps1`, `*.sh` |
| `recipe` | Recipes of the `justfile` |
| `manifest` | Files of `lapis-emu-steam/packaging/*.json` |
| `error` | `emulator.*` data codes in string literals of `lapis-emu-steam/prepare/src/*.cpp`, `*.hpp` |
| `file` | Doc-only: the `steam_settings/` files the prepare program writes |
| `contract` | Doc-only: the `prepare` contract as lapis-emu-steam implements it |

## Checking

`just docs-check` (or `python scripts/docs_check.py`) reports every surface in code that has
no entry, every entry whose surface is gone, duplicates, unknown kinds, missing labels and any
file here that this index does not link. `python scripts/docs_check.py --self-test` runs the
checker's own tests. Standard-library Python 3 only. In CI the `docs` job of `verify.yml` runs
both and is non-blocking until P2.

## Index

| File | Covers |
| :--- | :--- |
| [bridge.md](bridge.md) | The emulator hooks (`lapis_bridge`), the wire messages they send, the notifications they receive |
| [rpc-client.md](rpc-client.md) | `lapis::rpc::Client` and its value types |
| [env-vars.md](env-vars.md) | `LAPIS_*` environment variables, runtime and packaging |
| [steam-settings.md](steam-settings.md) | The `steam_settings/` files the prepare program writes |
| [prepare.md](prepare.md) | The prepare program: contract and error codes |
| [packaging.md](packaging.md) | Extension manifests, release flow, the lapis-core pin, building against unreleased core |
| [recipes.md](recipes.md) | `just` recipes |

## Known gaps

- IPC conformance: `test_fixtures` in lapis-rpc-cpp replays only lapis-core's `hello-ok`, `user-identity-*`,
  `stats-updated-*` and `method-not-found` fixtures; the others: TODO (P0-core-01). The
  `sidecar/prepare/` fixtures are replayed by the prepare program's tests.
