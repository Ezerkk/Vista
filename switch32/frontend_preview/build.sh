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
# The Store's real catalog, flattened for the preview (it has no JSON reader).
python3 - "$HERE/../../data/store/ports.json" "$OUT/ports.tsv" <<'PY'
import json, sys
ports = json.load(open(sys.argv[1]))["ports"]
clean = lambda v: str(v if v is not None else "").replace("\t", " ").replace("\n", " ")
with open(sys.argv[2], "w") as f:
    for p in ports:
        size = p["assets"][0]["size"] if p.get("assets") else 0
        row = [p["repo"], p.get("title", ""), p["name"], p["author"], p["kind"], p.get("tag", ""), p.get("published", ""), p.get("icon", ""),
               p.get("art", ""), p.get("summary", ""), p.get("needs", ""), p.get("needs_size", ""), p.get("data_folder", ""),
               p.get("downloads", 0), "1" if p.get("free") else "0", size, p.get("category", ""), p.get("showcase", 0),
               "1" if p.get("prefer_official") else "0"]
        f.write("\t".join(clean(v) for v in row) + "\n")
# Their releases' notes (line breaks as \n) for the version history.
with open(sys.argv[2].replace("ports.tsv", "releases.tsv"), "w") as f:
    for p in ports:
        for r in p.get("releases", []):
            notes = r.get("notes", "").replace("\t", " ").replace("\n", "\\n")
            f.write("\t".join([p["repo"], clean(r.get("tag")), clean(r.get("name")), clean(r.get("published")), notes]) + "\n")
PY
cc -O2 -c "$EXT/glad/src/glad.c" -I"$EXT/glad/include" -o "$OUT/glad.o"
c++ -std=c++20 -O2 -Wall -Wno-unused-function -DPREVIEW_STORE_DIR="\"$HERE/../../data/store\"" \
  -I"$EXT/glad/include" -I"$EXT/stb" -I"$EXT/pugixml/src" $(sdl2-config --cflags) \
  "$HERE/preview.cpp" "$FE/fe_gfx.cpp" "$FE/fe_font.cpp" "$FE/fe_assets.cpp" "$FE/fe_settings.cpp" "$FE/fe_sound.cpp" "$FE/fe_music.cpp" "$FE/fe_qr.cpp" "$FE/fe_stream.cpp" "$FE/fe_lang.cpp" "$FE/fe_install.cpp" "$FE/fe_look.cpp" "$FE/frontend.cpp" \
  "$EXT/pugixml/src/pugixml.cpp" "$OUT/glad.o" \
  $(sdl2-config --libs) -framework OpenGL -o "$OUT/preview"
# The home screen's sounds, made here and shipped in the app's assets, so its
# first start (the setup's opening card) has them at once (data/home, not in git).
mkdir -p "$HERE/../../data/home"
"$OUT/preview" --write-sound-cache "$HERE/../../data/home/sounds.bin"
echo "$OUT/preview"
