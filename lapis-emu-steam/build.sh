#!/usr/bin/env bash
# Builds libsteam_api.so (x64 and x86) and the overlay prepare program lapis-emu-prepare (x64).
# Run as: bash lapis-emu-steam/build.sh [--deps-only]
set -euo pipefail

deps_only=0
for arg in "$@"; do
    case "$arg" in
        --deps-only) deps_only=1 ;;
        *) echo "invalid arg: $arg" >&2; exit 1 ;;
    esac
done

# The premake scripts use paths relative to the working directory.
cd "$(dirname "${BASH_SOURCE[0]}")"

# Clones every pin of third-party.lock into third-party/, at exactly that commit.
fetch_third_party() {
    local repo="" name value
    while read -r name value || [[ -n "$name" ]]; do
        [[ -z "$name" ]] && continue
        value="${value%$'\r'}"
        if [[ "$name" == repo ]]; then
            repo="$value"
            continue
        fi

        # Test for .git first: without it git would answer for the lapis-emu repo.
        if [[ -e "$name/.git" && "$(git -C "$name" rev-parse -q --verify HEAD || true)" == "$value" ]]; then
            continue
        fi
        echo "Fetching $name at $value"
        mkdir -p "$name"
        git -C "$name" init -q
        git -C "$name" config core.autocrlf false
        git -C "$name" fetch -q --depth 1 "$repo" "$value" </dev/null
        git -C "$name" checkout -q --force --detach "$value"
    done < third-party.lock
}

fetch_third_party

premake=third-party/common/linux/premake/premake5
chmod +x "$premake" third-party/deps/linux/7za/7za third-party/deps/linux/cmake/bin/*
export CMAKE_GENERATOR="Unix Makefiles"
jobs="$(nproc)"
(( jobs > 9 )) && jobs=9   # premake5-deps.lua accepts one digit

stamp=build/deps/linux/gmake/.lapis-stamp
hash="$(cat premake5-deps.lua third-party.lock | sha256sum | cut -d' ' -f1)"
if [[ -f "$stamp" && "$(cat "$stamp")" == "$hash" ]]; then
    echo "Third-party dependencies are up to date."
else
    rm -f "$stamp"
    "$premake" --file=premake5-deps.lua --64-build --32-build --all-ext --all-build --clean --j="$jobs" --os=linux gmake
    echo "$hash" > "$stamp"
fi
if (( deps_only )); then exit 0; fi

version="$(git rev-parse --short HEAD 2>/dev/null || echo dev)"
"$premake" --file=premake5.lua --genproto --emubuild="$version" --os=linux gmake
for config in release_x64 release_x86; do
    make -C build/project/gmake/linux -j "$jobs" config="$config" api_regular
done

for so in x64/libsteam_api.so x86/libsteam_api.so; do
    output="build/linux/gmake/release/regular/$so"
    [[ -f "$output" ]] || { echo "Build succeeded but $output is missing." >&2; exit 1; }
done

# The prepare program, with the cmake from PATH or the one third-party/ brings.
cmake="$(command -v cmake || echo third-party/deps/linux/cmake/bin/cmake)"
"$cmake" -S prepare -B build/prepare/linux-x64 -DCMAKE_BUILD_TYPE=Release -DLAPIS_PREPARE_BUILD_TESTS=OFF
"$cmake" --build build/prepare/linux-x64 --target lapis-emu-prepare --parallel "$jobs"
output=build/prepare/linux-x64/lapis-emu-prepare
[[ -f "$output" ]] || { echo "Build succeeded but $output is missing." >&2; exit 1; }
echo "lapis-emu-steam built (x64 and x86, prepare program x64)."
