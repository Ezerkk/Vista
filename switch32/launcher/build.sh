#!/bin/sh
# build.sh -- builds vista.nro, the 64-bit launcher (devkitPro's devkita64
# image). Its romfs carries the 32-bit core (../../build32/vita3k32.nsp, from
# ../../build32.sh) and the core's assets with a stamp the launcher compares
# against the SD card's copy.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD32="$HERE/../../build32"
[ -f "$BUILD32/vita3k32.nsp" ] || { echo "build the core first (../../build32.sh)" >&2; exit 1; }
rm -rf "$HERE/romfs"
mkdir -p "$HERE/romfs"
cp "$BUILD32/vita3k32.nsp" "$HERE/romfs/vita3k32.nsp"
cp -R "$BUILD32/assets" "$HERE/romfs/assets"
rm -f "$HERE/romfs/assets/.stamp"
# The stamp: a hash over every asset's path and contents.
(cd "$HERE/romfs/assets" && find . -type f | LC_ALL=C sort | while read -r f; do
  printf '%s %s\n' "$(shasum -a 256 "$f" | cut -d' ' -f1)" "$f"
done | shasum -a 256 | cut -d' ' -f1) > "$HERE/romfs/assets/.stamp"
# The NRO's make rule does not look at the romfs: drop the old one so a new
# core always gets packed.
rm -f "$HERE/vista.nro" "$HERE/vita3k32.nro"
# The home screen's music synthesizer, played while the launcher updates Vista.
mkdir -p "$HERE/shared"
cp "$HERE/../../vita3k/switch/frontend/fe_music.cpp" "$HERE/../../vita3k/switch/frontend/fe_music.h" "$HERE/shared/"
exec docker run --rm --platform linux/amd64 -v "$HERE:/work" -w /work devkitpro/devkita64:latest bash -lc "make $*"
