#!/usr/bin/env bash
# build32-msys2.sh -- builds vista.nro on Windows, in MSYS2, without Docker:
# the 32-bit core with mesa-nx's 32-bit SDK, then the 64-bit launcher that
# carries it. ./build32.sh and switch32/launcher/build.sh do the same in Docker.
#
#   DEPS32=<deps32> ./build32-msys2.sh [ninja arguments]
#
# Needs devkitPro (DEVKITPRO, default /opt/devkitpro) with devkitARM, devkitA64,
# libnx and switch-tools, the 32-bit SDK unpacked over it (mesa-nx's
# build-switch32.sh: Mesa, deko3d, libnx32), and MSYS2's cmake, ninja, bison, flex
# and a python with Mako. DEPS32 is the folder with the 32-bit FFmpeg and OpenSSL
# (deps32 in mesa-nx32's release zip), default ../deps32.
# Output: build32/vita3k32.nsp and switch32/launcher/vista.nro.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITARM="$DEVKITPRO/devkitARM" DEVKITA64="$DEVKITPRO/devkitA64"
deps="$(cd "${DEPS32:-$root/../deps32}" && pwd)"
build="${BUILD32:-$root/build32}"

if [[ ! -f "$DEVKITPRO/cmake/Switch32.cmake" ]]; then
    echo "No 32-bit SDK in $DEVKITPRO: unpack mesa-nx's mesa-*-switch32-horizon-sdk.zip there." >&2
    exit 2
fi

# MSYS2's own tools before any other cmake, ninja or git
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$DEVKITA64/bin:/usr/bin:$PATH"
mkdir -p "$build/tmp"
export TMPDIR="$build/tmp"
TEMP="$(cygpath -m "$TMPDIR")"
export TEMP TMP="$TEMP"

if [[ ! -f "$build/build.ninja" ]]; then
    cmake -S "$root" -B "$build" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch32.cmake" \
        -DCMAKE_BUILD_TYPE=Release \
        -DSWITCH32_DEPS="$deps" \
        -DBUILD_TESTING=OFF
fi
ninja -C "$build" "$@" vita3k_nsp

BUILD32="$build" LOCAL=1 "$root/switch32/launcher/build.sh"
python "$root/switch32/check_nro.py" "$root/switch32/launcher/vista.nro" "$build/vita3k32.nsp"
ls -l "$root/switch32/launcher/vista.nro"
