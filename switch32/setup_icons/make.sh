#!/bin/sh
# make.sh -- the setup steps' icons in data/home/setup (256 px squares; the home
# screen rounds their corners as it draws them):
#   system.png    PS Vita system software: a handheld, its screen showing a download
#   compiler.png  shader compiler: the first triangle every graphics program draws
#   name.png      your name (the online ID): a profile card
#   art.png       game art: a fan of covers
#   done.png      all set: a tick
# vita3k-nx.jpg (Vita3K-nx's step) is Vita3K-nx's own icon, switch-launcher/icon.jpg.
# Needs rsvg-convert (librsvg) and ImageMagick.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/../../data/home/setup"
mkdir -p "$OUT"
for name in system art name done; do
  rsvg-convert -w 256 -h 256 "$HERE/$name.svg" -o "$OUT/$name.png"
done
TMP="$(mktemp -d)"
python3 "$HERE/tri.py" "$TMP/compiler.rgba"
magick -size 256x256 -depth 8 "rgba:$TMP/compiler.rgba" "$OUT/compiler.png"
rm -r "$TMP"
cp "$HERE/../../switch-launcher/icon.jpg" "$OUT/vita3k-nx.jpg"
ls -l "$OUT"
