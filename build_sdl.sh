#!/bin/bash
# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
# Builds the SDL2 version of the port for Linux, or for Windows with MinGW.
#   ./build_sdl.sh linux                      needs gcc and SDL2 (Debian/Ubuntu: sudo apt install libsdl2-dev)
#   ./build_sdl.sh windows SDL2-2.30.9        needs x86_64-w64-mingw32-gcc and the SDL2 "devel-mingw" package unpacked here
# Output: dist/linux/ or dist/windows/, with your cv.nes copied from rom/ (a personal build: don't share it).
set -e
cd "$(dirname "$0")"
T=${1:-linux}
[ -f rom/cv.nes ] || { echo "Missing rom/cv.nes: put your own copy of the patched ROM there (see \"Getting the ROM\" in README.md)."; exit 1; }
SHA=$(python3 -c "import hashlib,sys; print(hashlib.sha1(open(sys.argv[1],'rb').read()[16:]).hexdigest())" rom/cv.nes)
if ! grep -q "$SHA" gen/cv_tables.c 2>/dev/null || [ tools/recomp.py -nt gen/cv_tables.c ]; then   # first build, a different ROM, or a newer recompiler
  python3 tools/recomp.py rom/cv.nes gen tools/profile_t2.txt || exit 1
fi
OBJ=build/$T; OUT=dist/$T
mkdir -p "$OBJ" "$OUT"
if [ "$T" = windows ]; then
  SDL=${2:-SDL2-2.30.9}/x86_64-w64-mingw32
  CC=x86_64-w64-mingw32-gcc
  SDLC="-I$SDL/include/SDL2 -Dmain=SDL_main"
  SDLL="-L$SDL/lib -lmingw32 -lSDL2main -lSDL2 -mwindows -static-libgcc"
  EXE=$OUT/Multivania.exe
  # the app icon: see icon/README.md (first match wins)
  ICO=mac/icon/multivania.ico
  if [ -f mac/local/multivania.ico ]; then ICO=mac/local/multivania.ico
  elif [ -f icon/multivania.ico ]; then ICO=icon/multivania.ico
  elif [ -f icon/icon.png ]; then
    if python3 -c "from PIL import Image; Image.open('icon/icon.png').convert('RGBA').save('$OBJ/multivania.ico', sizes=[(16,16),(32,32),(48,48),(64,64),(128,128),(256,256)])" 2>/dev/null; then ICO=$OBJ/multivania.ico
    elif command -v convert >/dev/null && convert icon/icon.png -define icon:auto-resize=256,128,64,48,32,16 "$OBJ/multivania.ico" 2>/dev/null; then ICO=$OBJ/multivania.ico
    else echo "To use icon/icon.png on Windows, install Pillow (pip install pillow) or ImageMagick. Using the default icon."; fi
  fi
  printf 'IDI_ICON1 ICON "%s"\n' "$(pwd)/$ICO" > "$OBJ/icon.rc"
  x86_64-w64-mingw32-windres "$OBJ/icon.rc" -O coff -o "$OBJ/icon.o"
else
  CC=${CC:-gcc}
  SDLC="$(sdl2-config --cflags)"
  SDLL="$(sdl2-config --libs)"
  EXE=$OUT/multivania
fi
pids=()
for f in gen/*.c; do
  o="$OBJ/$(basename "$f" .c).o"
  if [ ! -f "$o" ] || [ "$f" -nt "$o" ]; then $CC -O1 -w -Isrc -c "$f" -o "$o" & pids+=($!); fi
done
for f in runtime extra_players sha1; do $CC -O2 -w -Isrc -c src/$f.c -o "$OBJ/$f.o" & pids+=($!); done
$CC -O2 -w -Isrc $SDLC -c src/main_sdl.c -o "$OBJ/main_sdl.o" & pids+=($!)
echo "Compiling..."
for p in "${pids[@]}"; do wait "$p"; done
$CC -s -o "$EXE" "$OBJ"/*.o $SDLL -lm
[ -f rom/cv.nes ] && cp rom/cv.nes "$OUT/"
[ "$T" = windows ] && cp "${2:-SDL2-2.30.9}/x86_64-w64-mingw32/bin/SDL2.dll" "$OUT/"
echo "Built $EXE"
