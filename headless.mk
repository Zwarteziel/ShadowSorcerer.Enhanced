# Headless test runner (Linux): make -f headless.mk
CC ?= gcc
CXX ?= g++
MT32 ?= /opt/mt32emu-lin
CFLAGS ?= -O2 -g -std=gnu11 -Wall -Wno-unused-function -Wno-misleading-indentation -Wno-parentheses -Wno-format-truncation -I$(MT32)/include
SRC = src/cpu.c src/machine.c src/hle.c src/journal.c src/iteminfo.c src/lore.c src/heroinfo.c src/speed.c src/path.c src/spells.c src/keys.c src/sfx.c src/ogg.c src/music.c src/oplmus.c third_party/opl3.c
build/headless: $(SRC) tools/headless.c src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c tools/headless.c -o build/headless.o
	cd build && $(CC) $(CFLAGS) $(addprefix ../,$(SRC)) -c
	$(CXX) -o $@ build/headless.o $(addprefix build/,$(notdir $(SRC:.c=.o))) $(MT32)/lib/libmt32emu.a -lm
