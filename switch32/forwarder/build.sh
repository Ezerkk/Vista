#!/bin/sh
# Builds the shortcut program (devkitA64 in Docker) and writes it into the
# core as vita3k/switch/forwarder_stub.h.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
docker run --rm --platform linux/amd64 -v "$HERE:/work" -w /work devkitpro/devkita64:20260219 make
python3 "$HERE/embed.py" "$HERE/out" "$HERE/../../vita3k/switch/forwarder_stub.h"
