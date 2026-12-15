#!/usr/bin/env bash
# Builds and runs the tests of lapis-emu-steam on Linux, x64 and x86. Windows runs
# them from scripts/verify.ps1.
#   run.sh bridge   the bridge and manifest tests, which need no third-party code
#   run.sh smoke    drives the libraries that build.sh made
set -euo pipefail

tests="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$tests/../.." && pwd)"
mode="${1:-}"
if [[ "$mode" != bridge && "$mode" != smoke ]]; then
    echo "usage: run.sh bridge|smoke" >&2
    exit 1
fi

for arch in x64 x86; do
    build="$root/build/emu-tests-$arch"
    flags=""
    if [[ "$arch" == x86 ]]; then flags="-m32"; fi
    cmake -S "$tests" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS="$flags"

    if [[ "$mode" == bridge ]]; then
        cmake --build "$build" --parallel --target test_bridge test_bridge_stats test_manifest
        ctest --test-dir "$build" --output-on-failure --no-tests=error
    else
        cmake --build "$build" --parallel --target emu_smoke
        library="$root/lapis-emu-steam/build/linux/gmake/release/regular/$arch/libsteam_api.so"
        "$build/emu_smoke" "$library" "$tests/exports.txt" "$build/smoke"
        "$build/emu_smoke" "$library" "$tests/exports.txt" "$build/smoke" --offline
    fi
done
