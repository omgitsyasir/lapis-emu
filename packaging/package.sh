#!/usr/bin/env bash
# Stages, packs and verifies one platform's extension package into build/package/dist.
# lapis-extpack comes from LAPIS_EXTPACK, else it is built from LAPIS_CORE_DIR (default: ../lapis-core).
# Usage: package.sh <windows|linux>
set -euo pipefail

platform="${1:-}"
case "$platform" in
  windows|linux) ;;
  *) echo "usage: package.sh <windows|linux>" >&2; exit 2 ;;
esac
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

extpack="${LAPIS_EXTPACK:-}"
if [ -z "$extpack" ]; then
  core="${LAPIS_CORE_DIR:-$root/../lapis-core}"
  if [ ! -f "$core/Cargo.toml" ]; then
    echo "No lapis-extpack: set LAPIS_EXTPACK, or LAPIS_CORE_DIR to a lapis-core checkout (tried $core)." >&2
    exit 1
  fi
  cargo build --release --locked -p lapis-extpack --manifest-path "$core/Cargo.toml"
  extpack="$core/target/release/lapis-extpack"
  [ -f "$extpack" ] || extpack="$extpack.exe"
fi
[ -f "$extpack" ] || { echo "lapis-extpack not found: $extpack" >&2; exit 1; }

staging="$root/build/package/staging/$platform"
dist="$root/build/package/dist"
zip="$dist/lapis-extension-$platform.zip"

bash "$root/packaging/stage.sh" "$platform"
"$extpack" pack --manifest "$root/lapis-emu-steam/packaging/lapis-extension.$platform.json" \
  --platform "$platform" --root "$staging" --out "$dist"
"$extpack" verify --zip "$zip" --platform "$platform"

echo "Packaged and verified: $zip"
