set windows-shell := ["powershell.exe", "-NoLogo", "-Command"]

# Run all builds and tests
[windows]
verify:
    @& "./scripts/verify.ps1"

# Run all builds and tests
[unix]
verify:
    cmake -S shared/lapis-rpc-cpp -B build/rpc-cpp -DCMAKE_BUILD_TYPE=Release
    cmake --build build/rpc-cpp
    ctest --test-dir build/rpc-cpp --output-on-failure --no-tests=error
    bash lapis-emu-steam/tests/run.sh bridge
    cmake -S lapis-emu-steam/prepare -B build/prepare-tests -DCMAKE_BUILD_TYPE=Release
    cmake --build build/prepare-tests --parallel
    ctest --test-dir build/prepare-tests --output-on-failure --no-tests=error
    bash lapis-emu-steam/build.sh
    bash lapis-emu-steam/tests/run.sh smoke

# Check that docs/reference/ documents every public surface, and nothing that is gone
[windows]
docs-check:
    @python scripts/docs_check.py; exit $LASTEXITCODE

# Check that docs/reference/ documents every public surface, and nothing that is gone
[unix]
docs-check:
    python3 scripts/docs_check.py

# Check the vendored IPC fixtures against lapis-core (LAPIS_CORE_DIR, default ../lapis-core)
[windows]
fixtures-check *args:
    @python scripts/fixtures_check.py {{args}}; exit $LASTEXITCODE

# Check the vendored IPC fixtures against lapis-core (LAPIS_CORE_DIR, default ../lapis-core)
[unix]
fixtures-check *args:
    python3 scripts/fixtures_check.py {{args}}

# Stage the files of an extension package (windows or linux) in build/package/staging
[windows]
stage platform:
    @& "./packaging/stage.ps1" -Platform {{platform}}

# Stage the files of an extension package (windows or linux) in build/package/staging
[unix]
stage platform:
    bash packaging/stage.sh {{platform}}

# Stage, pack and verify an extension package (lapis-extpack from LAPIS_EXTPACK or LAPIS_CORE_DIR)
[windows]
package platform:
    @& "./packaging/package.ps1" -Platform {{platform}}

# Stage, pack and verify an extension package (lapis-extpack from LAPIS_EXTPACK or LAPIS_CORE_DIR)
[unix]
package platform:
    bash packaging/package.sh {{platform}}

# Print a ready-to-paste Worker handoff prompt from .lapis/plan.json
prompt-worker:
    @if (-not (Test-Path ".lapis/plan.json")) { Write-Error "Missing .lapis/plan.json"; exit 1 }
    @Write-Host "Implement the verified plan in .lapis/plan.json following CLAUDE.md. Run 'just verify' until green, write .lapis/change.json, and stop without committing."

# Print a ready-to-paste Auditor handoff prompt
prompt-auditor:
    @if (-not (Test-Path ".lapis/change.json")) { Write-Error "Missing .lapis/change.json"; exit 1 }
    @Write-Host "Audit git diff against .lapis/plan.json, .lapis/change.json, and CLAUDE.md. Run 'just verify' independently and write the verdict to .lapis/audit.json."

# Verify audit pass, re-run checks, clean transient .lapis files, commit, and push to dev
ship-push message:
    @if (-not (Test-Path ".lapis/audit.json")) { Write-Error "Missing .lapis/audit.json"; exit 1 }
    @$audit = Get-Content ".lapis/audit.json" -Raw | ConvertFrom-Json; \
    if ($audit.verdict -ne "pass") { Write-Error "Audit verdict is '$($audit.verdict)', refusing to ship."; exit 1 }
    just verify
    Remove-Item -Force -ErrorAction SilentlyContinue .lapis/plan.json, .lapis/change.json, .lapis/audit.json
    git add -A
    git commit -m "{{message}}"
    git push -u origin dev