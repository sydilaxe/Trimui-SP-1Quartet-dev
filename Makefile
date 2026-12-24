# Quartet for the TrimUI Brick Pro (MustardOS).
#   make            cross-compile with zig -> build/trimui/quartet
#   make package    build/Quartet-mustardos.muxapp
#   make test       the app against SP-1s running the firmware's own code; pictures of its pages in build/shots
#   make desktop    a build for this computer (needs SDL2 dev files); QUARTET_WINDOWED=1 to run it in a window
# zig: ZIG=/path/to/zig, or `pip install ziglang==0.14.1` (used as `python3 -m ziglang`)
ZIG     ?= $(shell command -v zig 2>/dev/null || echo python3 -m ziglang)
ZT      := aarch64-linux-gnu.2.28
CC      ?= cc
CORE    := src/units.c src/params.c src/play.c src/sounds.c src/app.c src/ui.c lib/brickio/padnav.c
SRC     := src/main.c src/brick_input.c lib/brickio/midi.c $(CORE)
HDR     := $(wildcard src/*.h lib/brickio/*.h)
CFLAGS  ?= -O2
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Isrc -Ilib/brickio
Q       := third_party/quartet

all: build/trimui/quartet

# against a stand-in libSDL2-2.0.so.0: the device's own is loaded at run time
build/trimui/quartet: $(SRC) $(HDR) build/sdl2/libSDL2-2.0.so.0
	@mkdir -p build/trimui
	$(ZIG) cc -target $(ZT) -mcpu=cortex_a53 $(CFLAGS) -Ithird_party/SDL2-2.30.9-headers -o $@ $(SRC) build/sdl2/libSDL2-2.0.so.0 \
		-lm -lpthread -Wl,--allow-shlib-undefined -s
build/sdl2/libSDL2-2.0.so.0: tools/mksdlstub.py $(SRC)
	@mkdir -p build/sdl2
	python3 tools/mksdlstub.py build/sdl2/sdl2_stub.c $(SRC)
	$(ZIG) cc -target $(ZT) -shared -Wl,-soname,libSDL2-2.0.so.0 -o $@ build/sdl2/sdl2_stub.c

desktop: $(SRC) $(HDR)
	@mkdir -p build/desktop
	$(CC) $(CFLAGS) $(shell sdl2-config --cflags | sed 's|-I\([^ ]*\)/SDL2|-I\1|') -o build/desktop/quartet $(SRC) \
		$(shell sdl2-config --libs) -lm -lpthread

package: build/trimui/quartet
	rm -rf build/mux build/Quartet-mustardos.muxapp
	mkdir -p build/mux/Quartet/glyph
	cp build/trimui/quartet mustardos/*.sh LICENSE build/mux/Quartet/
	cp mustardos/glyph.svg build/mux/Quartet/glyph/quartet.svg
	chmod +x build/mux/Quartet/*.sh build/mux/Quartet/quartet
	cd build/mux && zip -qrX ../Quartet-mustardos.muxapp Quartet
	@ls -la build/Quartet-mustardos.muxapp

test: build/app_test build/sp1_0.so
	mkdir -p build/shots
	./build/app_test build/test-data build/shots
build/sp1_0.so: test/sp1.c $(wildcard $(Q)/*/*)
	@mkdir -p build
	$(CC) -O2 -std=gnu11 -fno-math-errno -ffp-contract=off -shared -fPIC -I$(Q)/engine -I$(Q)/link -o $@ test/sp1.c $(Q)/engine/west.c $(Q)/link/link.c -lm
	for i in 1 2 3 4; do cp $@ build/sp1_$$i.so; done
build/app_test: test/app_test.c $(CORE) $(HDR)
	@mkdir -p build
	$(CC) -g -fsanitize=address,undefined $(CFLAGS) -o $@ test/app_test.c $(CORE) -lm -ldl

clean:
	rm -rf build
.PHONY: all desktop package test clean
