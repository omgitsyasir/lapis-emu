# Lays out the files of one platform's extension package, exactly the ones its manifest
# template (lapis-emu-steam/packaging/lapis-extension.<platform>.json) refers to. lapis-extpack
# lists every file under the staging folder, so nothing else may be put there.
# It does not build: run lapis-emu-steam/build.ps1 (or build.sh) first.
# Works in Windows PowerShell 5.1 and pwsh, so this file stays ASCII.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('windows', 'linux')]
    [string]$Platform,
    [string]$Out
)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$emu = Join-Path $root 'lapis-emu-steam'

# bin/ name -> build output, per platform. Linux ships both builds of libsteam_api.so, in
# bin/x86 and bin/x64; the manifest's replace rules pick one by the game file's arch.
if ($Platform -eq 'windows') {
    $build = Join-Path $emu 'build/win/vs2022/release/regular'
    $buildScript = 'lapis-emu-steam/build.ps1'
    $binaries = [ordered]@{
        'steam_api64.dll'       = Join-Path $build 'x64/steam_api64.dll'
        'steam_api.dll'         = Join-Path $build 'x86/steam_api.dll'
        'lapis-emu-prepare.exe' = Join-Path $emu 'build/prepare/win-x64/Release/lapis-emu-prepare.exe'
    }
} else {
    $build = Join-Path $emu 'build/linux/gmake/release/regular'
    $buildScript = 'lapis-emu-steam/build.sh'
    $binaries = [ordered]@{
        'x86/libsteam_api.so' = Join-Path $build 'x86/libsteam_api.so'
        'x64/libsteam_api.so' = Join-Path $build 'x64/libsteam_api.so'
        'lapis-emu-prepare'   = Join-Path $emu 'build/prepare/linux-x64/lapis-emu-prepare'
    }
}

foreach ($name in $binaries.Keys) {
    if (-not (Test-Path -LiteralPath $binaries[$name] -PathType Leaf)) {
        Write-Host "Missing build output for $Platform : $($binaries[$name])"
        Write-Host "Build it first with $buildScript."
        exit 1
    }
}
$shipped = 'NOTICE.txt', 'LICENSE', 'CREDITS.md'
foreach ($name in $shipped) {
    if (-not (Test-Path -LiteralPath (Join-Path $emu $name) -PathType Leaf)) {
        Write-Host "Missing $emu/$name"
        exit 1
    }
}

if ($Out) {
    $target = [System.IO.Path]::GetFullPath($Out)
    if ((Test-Path -LiteralPath $target) -and
        (Get-ChildItem -LiteralPath $target -Force | Select-Object -First 1)) {
        Write-Host "Refusing to stage into $target : it is not empty."
        exit 1
    }
} else {
    $target = Join-Path $root "build/package/staging/$Platform"
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
}

New-Item -ItemType Directory -Force -Path (Join-Path $target 'bin') | Out-Null
foreach ($name in $binaries.Keys) {
    $destination = Join-Path $target "bin/$name"
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destination) | Out-Null
    Copy-Item -LiteralPath $binaries[$name] -Destination $destination
}
foreach ($name in $shipped) {
    Copy-Item -LiteralPath (Join-Path $emu $name) -Destination (Join-Path $target $name)
}

Write-Host "Staged $Platform package in $target"
Get-ChildItem -LiteralPath $target -Recurse -File | ForEach-Object {
    Write-Host ("  " + $_.FullName.Substring($target.Length + 1).Replace('\', '/'))
}
exit 0
