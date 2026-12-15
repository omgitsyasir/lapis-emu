# just recipes

Recipes of the root [justfile](../../justfile). On Windows they run in Windows PowerShell; recipes
marked `[windows]`/`[unix]` have a variant per OS.

### recipe `verify`

- **Since:** 0.1.0
- **Params:** —
- **Result:** Builds and tests everything: lapis-rpc-cpp (CMake + ctest), the bridge tests, the emulator build and its smoke test.
- **Errors:** Exits non-zero on the first failing build or test.
- **Events:** —
- **Example:** `just verify`
- **Notes:** Windows runs `scripts/verify.ps1` (premake build, several minutes); Unix runs the CMake, `lapis-emu-steam/tests/run.sh` and `build.sh` steps. Does not run `docs-check`.

### recipe `stage`

- **Since:** 0.1.0
- **Params:** `platform`: `windows` or `linux`.
- **Result:** Lays out exactly the files the platform's manifest refers to in `build/package/staging/<platform>` (replacing it).
- **Errors:** Missing build output (build first with `lapis-emu-steam/build.ps1` or `build.sh`) or missing `NOTICE.txt`, `LICENSE`, `CREDITS.md`.
- **Events:** —
- **Example:** `just stage windows`
- **Notes:** Does not build. Runs `packaging/stage.ps1` or `stage.sh`.

### recipe `package`

- **Since:** 0.1.0
- **Params:** `platform`: `windows` or `linux`.
- **Result:** Stages, then packs, signs and verifies `build/package/dist/lapis-extension-<platform>.zip` with `lapis-extpack`.
- **Errors:** `LAPIS_SIGNING_KEY` unset; no `lapis-extpack` (neither `LAPIS_EXTPACK` nor a lapis-core checkout at `LAPIS_CORE_DIR`); any staging, cargo, pack or verify failure.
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
