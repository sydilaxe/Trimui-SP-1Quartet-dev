# Quartet for the TrimUI Brick Pro (MustardOS).
#   make            cross-compile with zig -> build/trimui/quartet
#   make package    build/Quartet-mustardos.muxapp
#   make test       the app against SP-1s running the firmware's own code; pictures of its pages in build/shots
#   make manual     build/Quartet-Manual.pdf from README.md, with those pictures
#   make desktop    a build for this computer (needs SDL2 dev files); QUARTET_WINDOWED=1 to run it in a window
# zig: ZIG=/path/to/zig, or `pip install ziglang==0.14.1` (used as `python3 -m ziglang`)
ZIG     ?= $(shell command -v zig 2>/dev/null || echo python3 -m ziglang)
ZT      := aarch64-linux-gnu.2.28
CC      ?= cc
CORE    := src/units.c src/params.c src/play.c src/sounds.c src/scenes.c src/app.c src/ui.c lib/brickio/padnav.c
SRC     := src/main.c src/brick_input.c src/update.c lib/brickio/midi.c lib/brickio/appupdate.c lib/brickio/https.c $(CORE)
VERSION ?= $(shell sed -n 's/^\#define QUARTET_VERSION "\([^"]*\)".*/\1/p' src/update.h)
HDR     := $(wildcard src/*.h lib/brickio/*.h)
CFLAGS  ?= -O2
CFLAGS  += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Isrc -Ilib/brickio -DQUARTET_VERSION='"$(VERSION)"'
Q       := third_party/quartet

all: build/trimui/quartet

# Mbed TLS (Apache-2.0) for the updater's HTTPS: a pinned release, fetched, not committed; built for each toolchain
include lib/brickio/tools/mbedtls.mk
build/zig/libmbedtls.a: $(MBED_SRC)
	$(MAKE) -f $(MBED_MK) MBED_OUT=build/zig CC="$(ZIG) cc -target $(ZT) -mcpu=cortex_a53" AR="$(ZIG) ar"
build/host/libmbedtls.a: $(MBED_SRC)
	$(MAKE) -f $(MBED_MK) MBED_OUT=build/host CC="$(CC)" AR=ar

# against a stand-in libSDL2-2.0.so.0: the device's own is loaded at run time
build/trimui/quartet: $(SRC) $(HDR) build/sdl2/libSDL2-2.0.so.0 build/zig/libmbedtls.a
	@mkdir -p build/trimui
	$(ZIG) cc -target $(ZT) -mcpu=cortex_a53 $(CFLAGS) $(MBED_INC) -Ithird_party/SDL2-2.30.9-headers -o $@ $(SRC) build/zig/libmbedtls.a build/sdl2/libSDL2-2.0.so.0 \
		-lm -lpthread -Wl,--allow-shlib-undefined -s
build/sdl2/libSDL2-2.0.so.0: tools/mksdlstub.py $(SRC)
	@mkdir -p build/sdl2
	python3 tools/mksdlstub.py build/sdl2/sdl2_stub.c $(SRC)
	$(ZIG) cc -target $(ZT) -shared -Wl,-soname,libSDL2-2.0.so.0 -o $@ build/sdl2/sdl2_stub.c

desktop: $(SRC) $(HDR) build/host/libmbedtls.a
	@mkdir -p build/desktop
	$(CC) $(CFLAGS) $(MBED_INC) $(shell sdl2-config --cflags | sed 's|-I\([^ ]*\)/SDL2|-I\1|') -o build/desktop/quartet $(SRC) \
		build/host/libmbedtls.a $(shell sdl2-config --libs) -lm -lpthread

package: build/trimui/quartet
	rm -rf build/mux build/Quartet-mustardos.muxapp
	mkdir -p build/mux/Quartet/glyph
	cp build/trimui/quartet mustardos/*.sh mustardos/cacert.pem LICENSE build/mux/Quartet/
	cp $(MBED_DIR)/LICENSE build/mux/Quartet/LICENSE-mbedtls.txt
	echo $(VERSION) > build/mux/Quartet/VERSION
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
	$(CC) -g -fsanitize=address,undefined $(CFLAGS) -Wno-misleading-indentation -o $@ test/app_test.c $(CORE) -lm -ldl

# the update, installed over an older folder from a stand-in for GitHub
UPDATER := lib/brickio/https.c lib/brickio/appupdate.c src/update.c test/main_update.c
build/quartet_update: $(UPDATER) $(HDR) build/host/libmbedtls.a
	$(CC) $(CFLAGS) $(MBED_INC) -o $@ $(UPDATER) build/host/libmbedtls.a -lpthread
update-test: build/quartet_update
	sh test/update_test.sh
manual: test
	python3 tools/manual.py --shots build/shots --out build/Quartet-Manual.pdf
version:
	@echo $(VERSION)

clean:
	rm -rf build
.PHONY: all desktop package test manual update-test version clean
