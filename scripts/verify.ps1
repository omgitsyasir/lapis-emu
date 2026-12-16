# Builds and tests every target, for x64 and x86. Runs in Windows PowerShell 5.1 too,
# so this file stays ASCII.
# -Target rpc is what needs no third-party code: shared/lapis-rpc-cpp, the tests of
# the emulator's bridge (CMake) and the overlay prepare program's tests (x64 only).
# emu is lapis-emu-steam (Premake), its prepare program and its smoke test.
param(
    [ValidateSet('all', 'rpc', 'emu')]
    [string]$Target = 'all'
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$source = Join-Path $root 'shared/lapis-rpc-cpp'

Write-Host 'Running lapis-emu verification...'

# cmake and ctest from PATH, else the ones that come with Visual Studio.
function Find-Tool([string]$name) {
    $found = Get-Command $name -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($found) { return $found.Source }

    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $cmake = & $vswhere -latest -products * -find '**\CMake\bin\cmake.exe' |
            Select-Object -First 1
        if ($cmake) {
            $tool = Join-Path (Split-Path -Parent $cmake) "$name.exe"
            if (Test-Path $tool) { return $tool }
        }
    }
    Write-Host "$name not found: install CMake, or Visual Studio with its C++ CMake tools."
    exit 1
}

# A native command that fails does not stop a PowerShell script by itself.
function Invoke-Step([string]$tool, [string[]]$arguments) {
    & $tool @arguments
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAILED ($LASTEXITCODE): $(Split-Path -Leaf $tool) $($arguments -join ' ')"
        exit 1
    }
}

$cmake = Find-Tool 'cmake'
$ctest = Find-Tool 'ctest'
$tests = Join-Path $root 'lapis-emu-steam/tests'

if ($Target -ne 'emu') {
    foreach ($arch in 'x64', 'Win32') {
        $build = Join-Path $root "build/rpc-cpp-$arch"
        Invoke-Step $cmake @('-S', $source, '-B', $build, '-A', $arch)
        Invoke-Step $cmake @('--build', $build, '--config', 'Release', '--parallel')
        Invoke-Step $ctest @('--test-dir', $build, '-C', 'Release', '--output-on-failure', '--no-tests=error')

        $build = Join-Path $root "build/emu-tests-$arch"
        Invoke-Step $cmake @('-S', $tests, '-B', $build, '-A', $arch)
        Invoke-Step $cmake @('--build', $build, '--config', 'Release', '--parallel',
            '--target', 'test_bridge', 'test_bridge_stats', 'test_manifest')
        Invoke-Step $ctest @('--test-dir', $build, '-C', 'Release', '--output-on-failure', '--no-tests=error')
    }

    # The prepare program runs on the host, which is 64-bit: x64 only.
    $build = Join-Path $root 'build/prepare-tests-x64'
    Invoke-Step $cmake @('-S', (Join-Path $root 'lapis-emu-steam/prepare'), '-B', $build, '-A', 'x64')
    Invoke-Step $cmake @('--build', $build, '--config', 'Release', '--parallel')
    Invoke-Step $ctest @('--test-dir', $build, '-C', 'Release', '--output-on-failure', '--no-tests=error')
}

# Throws when a step fails.
if ($Target -ne 'rpc') {
    & (Join-Path $root 'lapis-emu-steam/build.ps1')

    $outputs = Join-Path $root 'lapis-emu-steam/build/win/vs2022/release/regular'
    $exports = Join-Path $tests 'exports.txt'
    foreach ($arch in 'x64', 'Win32') {
        $dll = if ($arch -eq 'x64') { 'x64/steam_api64.dll' } else { 'x86/steam_api.dll' }
        $library = Join-Path $outputs $dll
        $build = Join-Path $root "build/emu-tests-$arch"
        Invoke-Step $cmake @('-S', $tests, '-B', $build, '-A', $arch)
        Invoke-Step $cmake @('--build', $build, '--config', 'Release', '--parallel', '--target', 'emu_smoke')
        $smoke = Join-Path $build 'Release/emu_smoke.exe'
        $work = Join-Path $build 'smoke'
        Invoke-Step $smoke @($library, $exports, $work)
        Invoke-Step $smoke @($library, $exports, $work, '--offline')
    }
}

Write-Host 'Verification passed (x64 and Win32; prepare x64).'
exit 0
