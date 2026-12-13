#!/usr/bin/env bash
# Lays out the files of one platform's extension package, exactly the ones its manifest
# template (lapis-emu-steam/packaging/lapis-extension.<platform>.json) refers to. lapis-extpack
# lists every file under the staging folder, so nothing else may be put there.
# It does not build: run lapis-emu-steam/build.sh (or build.ps1) first.
# Usage: stage.sh <windows|linux> [out]
set -euo pipefail

platform="${1:-}"
out="${2:-}"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
emu="$root/lapis-emu-steam"

case "$platform" in
  windows)
    build="$emu/build/win/vs2022/release/regular"
    build_script="lapis-emu-steam/build.ps1"
    names=(steam_api64.dll steam_api.dll)
    sources=("$build/x64/steam_api64.dll" "$build/x86/steam_api.dll")
    ;;
  linux)
    # x64 only: the manifest cannot select by architecture and both builds are libsteam_api.so.
    build="$emu/build/linux/gmake/release/regular"
    build_script="lapis-emu-steam/build.sh"
    names=(libsteam_api.so)
    sources=("$build/x64/libsteam_api.so")
    ;;
  *)
    echo "usage: stage.sh <windows|linux> [out]" >&2
    exit 2
    ;;
esac

for source in "${sources[@]}"; do
  if [ ! -f "$source" ]; then
    echo "Missing build output for $platform: $source" >&2
    echo "Build it first with $build_script." >&2
    exit 1
  fi
done
shipped=(NOTICE.txt LICENSE CREDITS.md)
for name in "${shipped[@]}"; do
  [ -f "$emu/$name" ] || { echo "Missing $emu/$name" >&2; exit 1; }
done

if [ -n "$out" ]; then
  target="$out"
  if [ -e "$target" ] && [ -n "$(ls -A "$target")" ]; then
    echo "Refusing to stage into $target: it is not empty." >&2
    exit 1
  fi
else
  target="$root/build/package/staging/$platform"
  rm -rf "$target"
fi

mkdir -p "$target/bin"
for i in "${!names[@]}"; do
  cp "${sources[$i]}" "$target/bin/${names[$i]}"
done
for name in "${shipped[@]}"; do
  cp "$emu/$name" "$target/$name"
done

echo "Staged $platform package in $target"
(cd "$target" && find . -type f | sed 's|^\./|  |' | sort)
