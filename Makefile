# bookworm-vita: PC build of the script VM and tests. (Vita build is added later with VitaSDK.)
CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
B      := build
VMSRC  := src/vm/lvm.c src/vm/lcompile.c
RESSRC := src/res/fs.c src/res/resources.c src/res/image.c
RESHDR := src/res/fs.h src/res/resources.h src/res/image.h
RESINC := -Isrc/res -Ithird_party/stb

# SDL2 is only needed for the PC frontend; everything else builds without it.
SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell sdl2-config --libs 2>/dev/null)

.PHONY: all extract test test-gc clean resview
all: $(B)/vmtest $(B)/vmcall $(B)/restest

$(B)/vmtest: $(VMSRC) src/vm/lvm.h tests/vmtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmtest.c -o $@ -lm
$(B)/vmcall: $(VMSRC) src/vm/lvm.h tests/vmcall.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -Isrc/vm $(VMSRC) tests/vmcall.c -o $@ -lm
$(B)/restest: $(RESSRC) $(RESHDR) tests/restest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) $(RESSRC) tests/restest.c -o $@ -lm

# PC viewer: shows one image from resources.xml in an SDL2 window
resview: $(B)/resview
$(B)/resview: $(RESSRC) $(RESHDR) src/gfx/gfx.h src/gfx/gfx_sdl.c src/pc/resview.c | $(B)
	@command -v sdl2-config >/dev/null || { echo "SDL2 not found: sudo apt install libsdl2-dev"; exit 1; }
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx $(SDL_CFLAGS) $(RESSRC) src/gfx/gfx_sdl.c src/pc/resview.c -o $@ $(SDL_LIBS) -lm
$(B):
	mkdir -p $(B)

# Needs your own copy of the game: put main.pak in input/
extract:
	python3 tools/unpak.py input/main.pak $(B)/extracted

test: all
	scripts/run_vmtest.sh

# Same tests with a collection at every safepoint, under AddressSanitizer/UBSan: any GC rooting bug shows up as
# a use-after-free here. Slow (minutes); run it after touching the GC, the stack discipline or a native that calls Lua.
GCFLAGS := -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer -DLVM_GC_STRESS
test-gc: | $(B)
	$(CC) $(GCFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmtest.c -o $(B)/vmtest-gc -lm
	$(CC) $(GCFLAGS) -std=gnu99 -Isrc/vm $(VMSRC) tests/vmcall.c -o $(B)/vmcall-gc -lm
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) $(RESSRC) tests/restest.c -o $(B)/restest-gc -lm
	VMTEST=$(B)/vmtest-gc VMCALL=$(B)/vmcall-gc RESTEST=$(B)/restest-gc scripts/run_vmtest.sh

clean:
	rm -rf $(B)
