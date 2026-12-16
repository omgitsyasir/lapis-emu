# just recipes

Recipes of the root [justfile](../../justfile). On Windows they run in Windows PowerShell; recipes
marked `[windows]`/`[unix]` have a variant per OS.

### recipe `verify`

- **Since:** 0.1.0
- **Params:** —
- **Result:** Builds and tests everything: lapis-rpc-cpp (CMake + ctest), the bridge tests, the prepare program's tests (`lapis-emu-steam/prepare`, CMake + ctest, x64), the emulator build (the prepare program included) and its smoke test.
- **Errors:** Exits non-zero on the first failing build or test.
- **Events:** —
- **Example:** `just verify`
- **Notes:** Windows runs `scripts/verify.ps1` (premake build, several minutes; its `rpc` part builds and runs the prepare tests in `build/prepare-tests-x64`); Unix runs the CMake, `lapis-emu-steam/tests/run.sh`, prepare (`build/prepare-tests`) and `build.sh` steps. Does not run `docs-check`.

### recipe `stage`

- **Since:** 0.1.0
- **Params:** `platform`: `windows` or `linux`.
- **Result:** Lays out exactly the files the platform's manifest refers to in `build/package/staging/<platform>` (replacing it).
- **Errors:** Missing build output (build first with `lapis-emu-steam/build.ps1` or `build.sh`) or missing `NOTICE.txt`, `LICENSE`, `CREDITS.md`.
- **Events:** —
- **Example:** `just stage windows`
- **Notes:** Does not build. Runs `packaging/stage.ps1` or `stage.sh`. Stages `bin/lapis-emu-prepare(.exe)` (the prepare program) and, for linux, `bin/x86/libsteam_api.so` and `bin/x64/libsteam_api.so`.

### recipe `package`

- **Since:** 0.1.0
- **Params:** `platform`: `windows` or `linux`.
- **Result:** Stages, then packs and verifies `build/package/dist/lapis-extension-<platform>.zip` with `lapis-extpack`.
- **Errors:** No `lapis-extpack` (neither `LAPIS_EXTPACK` nor a lapis-core checkout at `LAPIS_CORE_DIR`); any staging, cargo, pack or verify failure.
- **Events:** —
- **Example:** `just package linux`
- **Notes:** Runs `packaging/package.ps1` or `package.sh`. See [env-vars.md](env-vars.md) and [packaging.md](packaging.md).

### recipe `docs-check`

- **Since:** 0.1.0
- **Params:** —
- **Result:** Runs `scripts/docs_check.py`: prints `docs-check: OK (<n> entries)` and exits 0, or one problem per line and exits 1.
- **Errors:** Undocumented or stale surfaces, duplicates, unknown kinds, missing labels, unlinked files, missing source files.
- **Events:** —
- **Example:** `just docs-check`
- **Notes:** Uses `python` on Windows, `python3` on Unix; stdlib only. `python scripts/docs_check.py --self-test` tests the checker. Non-blocking in CI until P2.

### recipe `fixtures-check`

- **Since:** 0.2.0
- **Params:** `*args`, passed to `scripts/fixtures_check.py`: `--core DIR` (the lapis-core checkout; else `LAPIS_CORE_DIR`, else `../lapis-core`), `--ref REF` (read lapis-core at that rev with `git show`, never checking anything out), `--require` (fail instead of skipping when there is no lapis-core), `--update` (copy the vendored files, and the missing watched ones, from lapis-core first), `--self-test` (the checker's own tests).
- **Result:** Compares the fixtures vendored in `shared/lapis-rpc-cpp/tests/fixtures/` with lapis-core's `protocol/v1/fixtures/` (CRLF and LF alike): prints `fixtures-check: OK (<n> files, <source>)` and exits 0, or `fixtures-check: skipped (no lapis-core at <path>)` and exits 0.
- **Errors:** Exits 1 with one line per problem: a vendored file that differs or is gone upstream, a lapis-core `ipc/user-identity-*`, `ipc/stats-updated-*` or `sidecar/prepare/*` fixture that is not vendored, a `SOURCE.txt` tag that differs from `LAPIS_CORE_REF` in `verify.yml`; or no lapis-core with `--require`.
- **Events:** —
- **Example:** `just fixtures-check --ref v0.1.0-beta.8`
- **Notes:** Standard-library Python. CI runs it with `--require` in the `package-check` job against the pinned tag, and its self-test in the `docs` job. The `ipc/` fixtures are replayed by the `test_fixtures` test of lapis-rpc-cpp, the `sidecar/prepare/` ones by lapis-emu-prepare's `test_end_to_end` and `test_request`.

### recipe `prompt-worker`

- **Since:** 0.1.0
- **Params:** —
- **Result:** Prints the Worker handoff prompt.
- **Errors:** `.lapis/plan.json` missing.
- **Events:** —
- **Example:** `just prompt-worker`
- **Notes:** PowerShell only. Part of the Planner → Worker → Auditor workflow in `CLAUDE.md`.

### recipe `prompt-auditor`

- **Since:** 0.1.0
- **Params:** —
- **Result:** Prints the Auditor handoff prompt.
- **Errors:** `.lapis/change.json` missing.
- **Events:** —
- **Example:** `just prompt-auditor`
- **Notes:** PowerShell only.

### recipe `ship-push`

- **Since:** 0.1.0
- **Params:** `message`: the commit message.
- **Result:** Re-runs `just verify`, deletes `.lapis/plan.json`, `change.json`, `audit.json`, commits everything and pushes to `dev`.
- **Errors:** `.lapis/audit.json` missing, its `verdict` not `pass`, or `verify` failing.
- **Events:** —
- **Example:** `just ship-push "docs: add docs/reference"`
- **Notes:** PowerShell only. Human or explicit approval only.
