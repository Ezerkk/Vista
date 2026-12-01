#!/bin/sh
# package.sh -- the SD card folder for a test build: builds the launcher NRO
# (which carries the core built by ../build32.sh) and lays out
#   <out>/SD_CARD/switch/vista/vista.nro
#   <out>/SD_CARD/switch/vista/install/
# and refreshes the NRO in ~/thirtytwo/vita3k/SD_CARD (the card's whole layout).
# Default <out>: ../../test_step3.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/../../test_step3}"
"$HERE/launcher/build.sh"
mkdir -p "$OUT/SD_CARD/switch/vista/install"
python3 "$HERE/check_nro.py" "$HERE/launcher/vista.nro" "$HERE/../build32/vita3k32.nsp"
cp "$HERE/launcher/vista.nro" "$OUT/SD_CARD/switch/vista/vista.nro"
# The SD card's layout with the newest NRO, in one fixed place, for copying onto
# the card: only the NRO and the guide are replaced, so whatever is put in its
# folders (games to install, libshacccg.suprx, plugins, SD_CARD/debug) stays.
SD="$HERE/../../SD_CARD"
for folder in install wallpapers music/home music/store vita/ur0/data vita/ux0/app vita/ux0/data vita/ux0/tai vita/ux0/rePatch vita/ux0/reAddcont; do
  mkdir -p "$SD/switch/vista/$folder"
done
cp "$HERE/launcher/vista.nro" "$SD/switch/vista/vista.nro"
cp "$HERE/SD_README.txt" "$SD/WHERE THINGS GO.txt"
# The newest NRO also goes to one fixed place, with its core's build id (what
# boot.log's "core build" line shows).
LATEST="$HERE/../../latest"
mkdir -p "$LATEST"
cp "$HERE/launcher/vista.nro" "$LATEST/vista.nro"
python3 -c "import sys; d=open(sys.argv[1],'rb').read(); print('core build', d[0x40:0x44].hex())" \
  "$HERE/../build32/vita3k/.dkp-generated/vita3k_nsp/main" | tee "$LATEST/BUILD.txt"
ls -l "$OUT/SD_CARD/switch/vista"
