# CLAUDE.md — `lapis-emu`

## Repo Purpose & Layout
Monorepo for Lapis game emulator extensions and their shared C++ IPC client.
- `shared/lapis-rpc-cpp/` — Shared JSON-RPC 2.0 client over native local IPC (Windows Named Pipes, Linux Unix domain sockets) matching `lapis-core`'s `protocol/` wire spec (`6i`).
- `lapis-emu-steam/` — Refactored GBE fork producing `steam_api64.dll` / `steam_api.dll` / `libsteam_api.so` plus `manifest.json` (`6f` `overlay.add` + `beside` rules).
- `docs/reference/` — Reference docs for every public surface, checked by `just docs-check` (keep them updated in the same change).
- `packaging/` — Scripts to stage, pack and hash-verify release archives for `lapis-core` (`6k`).
- `_upstream/` — **Read-only** gitignored reference copy of the previous `gbe_fork`. Never edit files in `_upstream/` or assume it exists in CI.

## Engineering Guardrails
- **No built-in overlay:** Do not port `overlay_experimental/` from `_upstream/`. Visuals and toasts belong exclusively in `lapis-hud`.
- **IPC contract is authoritative:** All wire messages (`hello`, `userIdentity`, `achievementUnlocked`, `richPresence`, `saveFlush`, `suspendRequest`, `statsUpdated`) must conform strictly to `lapis-core/protocol/`. Authenticate with `LAPIS_IPC_TOKEN` on `LAPIS_IPC_ENDPOINT`.
- **Non-blocking & crash-safe:** IPC failures, timeouts, or a missing endpoint must never crash or stall the host game. Degrade gracefully to offline/no-IPC mode.
- **No host pollution:** Never write outside the game/Lapis-configured save paths or leak `LAPIS_IPC_TOKEN` into logs or diagnostics.
- **Keep files focused:** Target ~300 lines per source/test file for newly written code (`shared/lapis-rpc-cpp/`, `lapis_bridge/`, packaging).

## Workflow (Planner → Worker → Auditor)
Every non-trivial change follows the Full Track workflow on `dev`:

1. **Planner (fresh session):**
   - Inspect current code, `_upstream/` (if porting), and the roadmap/spec.
   - Write the concrete, file-level implementation and verification plan to `.lapis/plan.json`.
   - Run `just prompt-worker` to generate the Worker handoff prompt.
   - Do **not** edit source files during planning.

2. **Worker (fresh session):**
   - Implement `.lapis/plan.json` strictly within scope.
   - Run `just verify` and `just docs-check` and confirm all unit tests, builds and docs checks pass.
   - Record a concise summary of changed files and test results in `.lapis/change.json`.
   - Do **not** commit or push.

3. **Auditor (fresh session):**
   - Review `git diff` against `.lapis/plan.json`, `.lapis/change.json`, and this `CLAUDE.md`.
   - Run `just verify` and `just docs-check` independently.
   - Write `.lapis/audit.json` with `{ "verdict": "pass" | "fail", "findings": [...] }`.

4. **Ship (human or explicit approval only):**
   - Only when `.lapis/audit.json` has `"verdict": "pass"`, run `just ship-push` to re-verify, clean `.lapis/` transient files, commit, and push to `dev`.