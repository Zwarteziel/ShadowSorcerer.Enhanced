#!/bin/sh
# Cross-compile Shadow Sorcerer Enhanced for Windows (x86-64) with mingw-w64,
# a static SDL3 and a static Munt (libmt32emu), on ZWZ.DOS.Enhanced.Core.
set -e
CC=${CC:-x86_64-w64-mingw32-gcc}
CXX=${CXX:-x86_64-w64-mingw32-g++}
RC=${RC:-x86_64-w64-mingw32-windres}
SDL=${SDL:-/opt/sdl3-win}
C=${C:-core}
CORE_CPU=386; CORE_SOUND="mt32 ogg"
MT32=${MT32:-/opt/mt32emu-win}
. $C/core.sh   # CORE_INC, CORE_SRC, CORE_HEADLESS_SRC, CORE_LIBS
GAME_SRC="src/game.c src/journal.c src/iteminfo.c src/lore.c src/heroinfo.c src/speed.c src/path.c src/spells.c src/keys.c src/sfx.c src/council.c src/menu.c"
CFLAGS="-O2 -std=gnu11 -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-parentheses -Wno-format-truncation"
mkdir -p build/win build/obj-win
$RC -I src src/sse.rc -O coff -o build/win/sse_res.o
objs=""
for f in $CORE_SRC $GAME_SRC; do
  o=build/obj-win/$(echo $f | tr '/' '_' | sed 's/\.c$/.o/')
  $CC $CFLAGS -I$SDL/include $CORE_INC -Isrc -c $f -o $o
  objs="$objs $o"
done
$CXX -o build/win/ShadowSorcerer-Enhanced.exe $objs build/win/sse_res.o \
  $SDL/lib/libSDL3.a $CORE_LIBS -lm -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 \
  -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8 -mwindows -static -static-libgcc -static-libstdc++
x86_64-w64-mingw32-strip build/win/ShadowSorcerer-Enhanced.exe
echo "built build/win/ShadowSorcerer-Enhanced.exe"
# test runner without a window (Linux): build/headless <gamedir> <ms> <script> [loglevel] [args]
MT32=${MT32_LIN:-/opt/mt32emu-lin}
. $C/core.sh
mkdir -p build/obj-lin
objs=""
for f in $CORE_HEADLESS_SRC $GAME_SRC; do
  o=build/obj-lin/$(echo $f | tr '/' '_' | sed 's/\.c$/.o/')
  cc -O2 -std=gnu11 -w $CORE_INC -Isrc -c $f -o $o
  objs="$objs $o"
done
g++ -o build/headless $objs $CORE_LIBS -lm -lpthread && echo "built build/headless"
