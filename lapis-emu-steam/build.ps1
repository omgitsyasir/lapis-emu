# Builds steam_api64.dll (x64) and steam_api.dll (x86) with VS 2022, and the overlay
# prepare program lapis-emu-prepare.exe (x64) with CMake.
# Runs in Windows PowerShell 5.1 too, so this file stays ASCII.
param([switch]$DepsOnly)

$ErrorActionPreference = 'Stop'

# A native command that fails does not stop a PowerShell script by itself.
# 'Continue' keeps 5.1 from turning redirected stderr output into an exception.
function Invoke-Step([string]$tool, [string[]]$arguments) {
    $ErrorActionPreference = 'Continue'
    & $tool @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "FAILED ($LASTEXITCODE): $(Split-Path -Leaf $tool) $($arguments -join ' ')"
    }
}

# Clones every pin of third-party.lock into third-party/, at exactly that commit.
function Get-ThirdParty {
    $repo = $null
    foreach ($line in Get-Content 'third-party.lock') {
        $name, $value = -split $line
        if (-not $name) { continue }
        if ($name -eq 'repo') { $repo = $value; continue }

        # Test for .git first: without it git would answer for the lapis-emu repo.
        if (Test-Path (Join-Path $name '.git')) {
            # A fetch that was cut short has no HEAD yet: rev-parse prints nothing.
            $head = & { $ErrorActionPreference = 'Continue'; git -C $name rev-parse -q --verify HEAD }
            if ($head -eq $value) { continue }
        }
        Write-Host "Fetching $name at $value"
        New-Item -ItemType Directory -Force $name | Out-Null
        Invoke-Step 'git' @('-C', $name, 'init', '-q')
        Invoke-Step 'git' @('-C', $name, 'config', 'core.autocrlf', 'false')
        Invoke-Step 'git' @('-C', $name, 'fetch', '-q', '--depth', '1', $repo, $value)
        Invoke-Step 'git' @('-C', $name, 'checkout', '-q', '--force', '--detach', $value)
    }
}

function Get-DepsHash {
    $bytes = [System.IO.File]::ReadAllBytes((Join-Path $PSScriptRoot 'premake5-deps.lua')) +
        [System.IO.File]::ReadAllBytes((Join-Path $PSScriptRoot 'third-party.lock'))
    $sha = [System.Security.Cryptography.SHA256]::Create()
    return [System.BitConverter]::ToString($sha.ComputeHash([byte[]]$bytes)).Replace('-', '')
}

# The premake scripts use paths relative to the working directory.
Push-Location $PSScriptRoot
$oldGenerator = $env:CMAKE_GENERATOR
try {
    Get-ThirdParty
    $premake = Join-Path $PSScriptRoot 'third-party/common/win/premake/premake5.exe'
    $env:CMAKE_GENERATOR = 'Visual Studio 17 2022'

    $stamp = 'build/deps/win/vs2022/.lapis-stamp'
    $hash = Get-DepsHash
    if ((Test-Path $stamp) -and ((Get-Content $stamp -Raw).Trim() -eq $hash)) {
        Write-Host 'Third-party dependencies are up to date.'
    } else {
        if (Test-Path $stamp) { Remove-Item $stamp }
        Invoke-Step $premake @('--file=premake5-deps.lua', '--64-build', '--32-build',
            '--all-ext', '--all-build', '--clean', '--j=4', '--os=windows', 'vs2022')
        Set-Content -Path $stamp -Value $hash -Encoding Ascii
    }
    if ($DepsOnly) { return }

    $version = & { $ErrorActionPreference = 'Continue'; git rev-parse --short HEAD }
    if (-not $version) { $version = 'dev' }
    Invoke-Step $premake @('--file=premake5.lua', '--genproto', '--winrsrc',
        "--emubuild=$version", '--os=windows', 'vs2022')

    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'vswhere not found: install Visual Studio 2022 or its Build Tools.' }
    $msbuild = & $vswhere -latest -products * -version '[17,18)' `
        -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' |
        Select-Object -First 1
    if (-not $msbuild) { throw 'MSBuild of Visual Studio 2022 not found.' }

    $threads = [Math]::Max(1, [int][Math]::Floor([Environment]::ProcessorCount * 0.7))
    foreach ($platform in 'x64', 'Win32') {
        Invoke-Step $msbuild @('/nologo', '/m:1', "/p:CL_MPCount=$threads", '/v:minimal',
            "/p:Configuration=release,Platform=$platform", '/target:api_regular',
            'build/project/vs2022/win/gbe.sln')
    }

    foreach ($dll in 'x64/steam_api64.dll', 'x86/steam_api.dll') {
        $output = "build/win/vs2022/release/regular/$dll"
        if (-not (Test-Path $output)) { throw "Build succeeded but $output is missing." }
    }

    # The prepare program: cmake from PATH, else the one that comes with Visual Studio.
    $cmake = Get-Command 'cmake' -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1 | ForEach-Object { $_.Source }
    if (-not $cmake) {
        $cmake = & $vswhere -latest -products * -find '**\CMake\bin\cmake.exe' | Select-Object -First 1
    }
    if (-not $cmake) { throw 'cmake not found: install CMake, or Visual Studio with its C++ CMake tools.' }
    Invoke-Step $cmake @('-S', 'prepare', '-B', 'build/prepare/win-x64', '-A', 'x64',
        '-DLAPIS_PREPARE_BUILD_TESTS=OFF')
    Invoke-Step $cmake @('--build', 'build/prepare/win-x64', '--config', 'Release',
        '--target', 'lapis-emu-prepare', '--parallel')
    $output = 'build/prepare/win-x64/Release/lapis-emu-prepare.exe'
    if (-not (Test-Path $output)) { throw "Build succeeded but $output is missing." }
    Write-Host 'lapis-emu-steam built (x64 and x86, prepare program x64).'
} finally {
    $env:CMAKE_GENERATOR = $oldGenerator
    Pop-Location
}
