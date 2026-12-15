# Environment variables

The `LAPIS_*` variables lapis-emu reads. The emulator's inherited GBE environment handling
(`lapis-emu-steam/dll/base.cpp` and others) is not a Lapis surface and is out of scope here.
`LAPIS_CORE_REF` is a CI-only workflow variable, described in [packaging.md](packaging.md).

## Runtime (read by the emulator)

Both are read by `Config::from_environment()` in
[config.cpp](../../shared/lapis-rpc-cpp/src/config.cpp) when the bridge starts
([bridge.md](bridge.md)).

### env `LAPIS_IPC_ENDPOINT`

- **Since:** 0.1.0
- **Params:** Windows: a local named pipe, `\\.\pipe\<name>` (no `\` or `/` in the name). POSIX: an absolute Unix socket path that fits `sun_path`.
- **Result:** Where the client connects.
- **Errors:** Unset or invalid (or `LAPIS_IPC_TOKEN` unset or invalid): the client is `Disabled`, there is no IPC and the game runs unaffected.
- **Events:** —
- **Example:** `LAPIS_IPC_ENDPOINT=\\.\pipe\lapis-ipc-1234`
- **Notes:** Set by lapis-core when it launches the game; see "Finding the engine" in [lapis-ipc.md @ v0.1.0-beta.5](https://github.com/omgitsyasir/lapis-core/blob/v0.1.0-beta.5/protocol/v1/lapis-ipc.md). A remote pipe is never accepted.

### env `LAPIS_IPC_TOKEN`

- **Since:** 0.1.0
- **Params:** The secret of this run, 1..512 bytes.
- **Result:** Sent as `token` in `method hello` ([bridge.md](bridge.md)).
- **Errors:** As `LAPIS_IPC_ENDPOINT`. A wrong token closes the connection without a reply.
- **Events:** —
- **Example:** `LAPIS_IPC_TOKEN=<set by lapis-core>`
- **Notes:** Set by lapis-core. Sent only in `hello`; never logged, printed or put in diagnostics.

## Packaging (read by `packaging/package.ps1`, `package.sh`)

### env `LAPIS_SIGNING_KEY`

- **Since:** 0.1.0
- **Params:** The Ed25519 seed written by `lapis-extpack keygen`.
- **Result:** Signs the package made by `just package <platform>`.
- **Errors:** Unset or empty: the script prints how to create a key and exits 1.
- **Events:** —
- **Example:** `lapis-extpack keygen --out ~/lapis-dev.key` then export the file's content as `LAPIS_SIGNING_KEY`.
- **Notes:** Keep the key file out of the repository; never commit it. In the release workflow it is the `release` environment's secret.

### env `LAPIS_EXTPACK`

- **Since:** 0.1.0
- **Params:** Path to a `lapis-extpack` binary.
- **Result:** Used to pack, sign and verify.
- **Errors:** Path does not exist: the script exits 1.
- **Events:** —
- **Example:** `LAPIS_EXTPACK=../lapis-core/target/release/lapis-extpack.exe`
- **Notes:** When unset, lapis-extpack is built from `LAPIS_CORE_DIR`.

### env `LAPIS_CORE_DIR`

- **Since:** 0.1.0
- **Params:** Path to a lapis-core checkout. Default `../lapis-core` (beside this repo).
- **Result:** `cargo build --release --locked -p lapis-extpack` there, then uses `target/release/lapis-extpack`.
- **Errors:** No `Cargo.toml` there: the script exits 1 naming the path it tried. A cargo failure exits 1.
- **Events:** —
- **Example:** `LAPIS_CORE_DIR=F:/src/lapis-core just package windows`
- **Notes:** Only read when `LAPIS_EXTPACK` is unset. Checking out another core rev there is how to package against unreleased lapis-core ([packaging.md](packaging.md)).
