# Stages, packs, signs and verifies one platform's extension package into build/package/dist.
# Needs LAPIS_SIGNING_KEY (the seed from `lapis-extpack keygen`). lapis-extpack comes from
# LAPIS_EXTPACK, else it is built from LAPIS_CORE_DIR (default: ../lapis-core).
# Works in Windows PowerShell 5.1 and pwsh, so this file stays ASCII.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('windows', 'linux')]
    [string]$Platform
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot

# A native command that fails does not stop a PowerShell script by itself.
function Invoke-Step([string]$tool, [string[]]$arguments) {
    & $tool @arguments
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAILED ($LASTEXITCODE): $(Split-Path -Leaf $tool) $($arguments -join ' ')"
        exit 1
    }
}

if ([string]::IsNullOrEmpty($env:LAPIS_SIGNING_KEY)) {
    Write-Host 'LAPIS_SIGNING_KEY is not set. Create a key with `lapis-extpack keygen`, keep the file out of'
    Write-Host 'the repository, and export its seed as LAPIS_SIGNING_KEY.'
    exit 1
}

$extpack = $env:LAPIS_EXTPACK
if (-not $extpack) {
    $core = $env:LAPIS_CORE_DIR
    if (-not $core) { $core = Join-Path (Split-Path -Parent $root) 'lapis-core' }
    $manifestPath = Join-Path $core 'Cargo.toml'
    if (-not (Test-Path -LiteralPath $manifestPath)) {
        Write-Host "No lapis-extpack: set LAPIS_EXTPACK, or LAPIS_CORE_DIR to a lapis-core checkout (tried $core)."
        exit 1
    }
    Invoke-Step 'cargo' @('build', '--release', '--locked', '-p', 'lapis-extpack', '--manifest-path', $manifestPath)
    $exe = if ($IsLinux -or $IsMacOS) { 'lapis-extpack' } else { 'lapis-extpack.exe' }
    $extpack = Join-Path $core "target/release/$exe"
}
if (-not (Test-Path -LiteralPath $extpack)) {
    Write-Host "lapis-extpack not found: $extpack"
    exit 1
}

$staging = Join-Path $root "build/package/staging/$Platform"
$dist = Join-Path $root 'build/package/dist'
$zip = Join-Path $dist "lapis-extension-$Platform.zip"
$template = Join-Path $root "lapis-emu-steam/packaging/lapis-extension.$Platform.json"

& (Join-Path $PSScriptRoot 'stage.ps1') -Platform $Platform
if ($LASTEXITCODE -ne 0) { exit 1 }

Invoke-Step $extpack @('pack', '--manifest', $template, '--platform', $Platform, '--root', $staging, '--out', $dist)
Invoke-Step $extpack @('verify', '--zip', $zip, '--platform', $Platform)

Write-Host "Packaged and verified: $zip"
exit 0
