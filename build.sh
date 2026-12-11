#!/bin/sh
# Cross-compile Shadow Sorcerer Enhanced for Windows (x86-64) with mingw-w64,
# a static SDL3 and a static Munt (libmt32emu).
set -e
CC=${CC:-x86_64-w64-mingw32-gcc}
CXX=${CXX:-x86_64-w64-mingw32-g++}
RC=${RC:-x86_64-w64-mingw32-windres}
SDL=${SDL:-/opt/sdl3-win}
MT32=${MT32:-/opt/mt32emu-win}
mkdir -p build/win
$RC -I src src/sse.rc -O coff -o build/win/sse_res.o
cd build/win
$CC -O2 -std=gnu11 -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-parentheses -Wno-format-truncation \
  -I$SDL/include -I$MT32/include -c ../../src/main_sdl.c ../../src/crt_gl.c ../../src/machine.c ../../src/hle.c ../../src/journal.c ../../src/iteminfo.c ../../src/lore.c ../../src/heroinfo.c ../../src/speed.c ../../src/path.c ../../src/spells.c ../../src/keys.c ../../src/sfx.c ../../src/ogg.c \
  ../../src/music.c ../../src/oplmus.c ../../src/cpu.c ../../third_party/opl3.c
cd ../..
$CXX -o build/win/ShadowSorcerer-Enhanced.exe build/win/main_sdl.o build/win/crt_gl.o build/win/machine.o build/win/hle.o build/win/journal.o build/win/iteminfo.o build/win/lore.o build/win/heroinfo.o build/win/speed.o build/win/path.o build/win/spells.o build/win/keys.o build/win/sfx.o build/win/ogg.o \
  build/win/music.o build/win/oplmus.o build/win/cpu.o build/win/opl3.o build/win/sse_res.o \
  $SDL/lib/libSDL3.a $MT32/lib/libmt32emu.a -lm -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 \
  -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8 -mwindows -static -static-libgcc -static-libstdc++
x86_64-w64-mingw32-strip build/win/ShadowSorcerer-Enhanced.exe
echo "built build/win/ShadowSorcerer-Enhanced.exe"
