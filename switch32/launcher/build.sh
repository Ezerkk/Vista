#!/bin/sh
# build.sh -- builds vista.nro, the 64-bit launcher (devkitPro's devkita64
# image, or the devkitA64 in $DEVKITPRO with LOCAL=1). Its romfs carries the
# 32-bit core (../../build32/vita3k32.nsp, from ../../build32.sh) and the core's
# assets with a stamp the launcher compares against the SD card's copy.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD32="${BUILD32:-$HERE/../../build32}"
SHA256="shasum -a 256"
command -v shasum > /dev/null || SHA256=sha256sum
[ -f "$BUILD32/vita3k32.nsp" ] || { echo "build the core first (../../build32.sh)" >&2; exit 1; }
rm -rf "$HERE/romfs"
mkdir -p "$HERE/romfs"
cp "$BUILD32/vita3k32.nsp" "$HERE/romfs/vita3k32.nsp"
cp -R "$BUILD32/assets" "$HERE/romfs/assets"
rm -f "$HERE/romfs/assets/.stamp" "$HERE/romfs/assets/.files"
cp "$HERE/icon.jpg" "$HERE/romfs/icon.jpg"
# The list of the assets with a hash each (vista_assets.h: only what changed is copied),
# and the stamp, a hash over it. One process hashes them all: one for each file takes
# minutes on Windows.
(cd "$HERE/romfs/assets" && find . -type f | LC_ALL=C sort | tr '\n' '\0' | xargs -0 $SHA256 | sed 's/ [ *]/ /') > "$HERE/romfs/files"
mv "$HERE/romfs/files" "$HERE/romfs/assets/.files"
$SHA256 < "$HERE/romfs/assets/.files" | cut -d' ' -f1 > "$HERE/romfs/assets/.stamp"
# The NRO's make rule does not look at the romfs: drop the old one so a new
# core always gets packed.
rm -f "$HERE/vista.nro" "$HERE/vista.nacp" "$HERE/vita3k32.nro"
# The home screen's music synthesizer, played while the launcher updates Vista.
mkdir -p "$HERE/shared"
cp "$HERE/../../vita3k/switch/frontend/fe_music.cpp" "$HERE/../../vita3k/switch/frontend/fe_music.h" "$HERE/shared/"
# The HOME Menu shortcuts' installer, for Vista's own icon.
for f in switch_forwarder.cpp switch_forwarder.h switch_forwarder_structs.h forwarder_stub.h switch32_support.h vista_version.h; do
  cp "$HERE/../../vita3k/switch/$f" "$HERE/shared/"
done
[ -z "$LOCAL" ] || exec make -C "$HERE" "$@"
exec docker run --rm --platform linux/amd64 -v "$HERE:/work" -w /work devkitpro/devkita64:latest bash -lc "make $*"
