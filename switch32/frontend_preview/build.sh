#!/bin/sh
# Builds the desktop preview of the home screen (macOS: Homebrew SDL2). The
# stb, glad and pugixml sources come from a checkout with its submodules
# (EXT, default ../../../Vita3K-32/external).
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
EXT="${EXT:-$HERE/../../../Vita3K-32/external}"
FE="$HERE/../../vita3k/switch/frontend"
OUT="${OUT:-$HERE/build}"
mkdir -p "$OUT"
cc -O2 -c "$EXT/glad/src/glad.c" -I"$EXT/glad/include" -o "$OUT/glad.o"
c++ -std=c++20 -O2 -Wall -Wno-unused-function -DPREVIEW_STORE_DIR="\"$HERE/../../data/store\"" \
  -I"$EXT/glad/include" -I"$EXT/stb" -I"$EXT/pugixml/src" $(sdl2-config --cflags) \
  "$HERE/preview.cpp" "$FE/fe_gfx.cpp" "$FE/fe_font.cpp" "$FE/fe_assets.cpp" "$FE/fe_settings.cpp" "$FE/fe_sound.cpp" "$FE/fe_music.cpp" "$FE/fe_install.cpp" "$FE/fe_look.cpp" "$FE/frontend.cpp" \
  "$EXT/pugixml/src/pugixml.cpp" "$OUT/glad.o" \
  $(sdl2-config --libs) -framework OpenGL -o "$OUT/preview"
echo "$OUT/preview"
