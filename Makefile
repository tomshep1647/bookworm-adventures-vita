# bookworm-vita: PC build of the script VM and tests. (Vita build is added later with VitaSDK.)
CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
B      := build
VMSRC  := src/vm/lvm.c src/vm/lcompile.c
RESSRC := src/res/fs.c src/res/pak.c src/res/resources.c src/res/image.c src/res/font.c
RESHDR := src/res/fs.h src/res/pak.h src/res/resources.h src/res/image.h src/res/font.h
GFXSRC := src/gfx/canvas.c src/gfx/painter.c
ANIMSRC := src/anim/pam.c
ENGSRC = src/engine/engine.c src/engine/fastpath.c src/engine/ticksched.c src/engine/gridcur.c src/engine/curtain.c src/audio/audio.c $(VMSRC) $(RESSRC) $(GFXSRC) $(ANIMSRC)
SCRSRC = src/screens/mainmenu.c
.DEFAULT_GOAL := all
ENGINC_FILES := src/engine/battle.inc src/engine/options.inc src/engine/reallyquit.inc src/engine/users.inc src/engine/statsbook.inc src/engine/sdialog.inc src/engine/minigame.inc src/engine/hut.inc src/engine/cutscene.inc src/engine/hof.inc src/engine/credits.inc   # included into engine.c
src/engine/engine.c: $(ENGINC_FILES)   # an included file changed: engine.c counts as changed, so every binary built from it is rebuilt
	@touch $@
ENGINC = -Isrc/audio -Isrc/anim -Isrc/engine -Isrc/vm -Isrc/gfx -Isrc/screens $(RESINC)
RESINC := -Isrc/res -Ithird_party/stb

# SDL2 is only needed for the PC frontend; everything else builds without it.
SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell sdl2-config --libs 2>/dev/null)

.PHONY: soak all extract test test-gc clean resview overlay fontsheet pseudo exe-api boot findpos menushot game bench

# pseudo-Lua of every script into build/pseudo (reading aid, tools/pseudo.py)
pseudo:
	cd $(B)/extracted/scripts && find . -name '*.luc' | while read f; do o=../../pseudo/$${f%.luc}.lua; \
	  mkdir -p "$$(dirname "$$o")"; python3 ../../../tools/pseudo.py "$$f" > "$$o"; done
	@echo "pseudo-Lua in $(B)/pseudo"
# exe names vs script calls (needs the owner's build/exe_strings_ascii.txt; never commit it)
exe-api:
	python3 tools/exe_api.py $(B)/exe_strings_ascii.txt $(B)/pseudo
all: $(B)/audiotest $(B)/pamscripts $(B)/pamnative $(B)/pamtest_c $(B)/pamdump $(B)/vitamenu $(B)/menuinput $(B)/vmtest $(B)/vmcall $(B)/restest $(B)/paktest $(B)/vmtest-pak $(B)/logtest $(B)/fonttest $(B)/fontsheet $(B)/boot $(B)/menushot $(B)/battle $(B)/soak $(B)/fxtest $(B)/fasttest $(B)/schedtest $(B)/gridcurtest $(B)/canvastest $(if $(SDL_LIBS),$(B)/game)

$(B)/vmtest: $(VMSRC) src/vm/lvm.h tests/vmtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmtest.c -o $@ -lm
# VM microbenchmarks (PC; tests/vmbench.c). tools/bench_ab.py A B compares two vmbench builds.
bench: $(B)/vmbench
	$(B)/vmbench
$(B)/vmbench: $(VMSRC) src/vm/lvm.h tests/vmbench.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmbench.c -o $@ -lm
# T30: the mixer on real data (an effect from the pak, a song from the overlay): decodes, mixes, crossfades, queues (tests/audiotest.c)
$(B)/audiotest: src/audio/audio.c src/audio/audio.h $(RESSRC) tests/audiotest.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE -Isrc/audio $(RESINC) src/audio/audio.c $(RESSRC) tests/audiotest.c -o $@ -lm
$(B)/fasttest: $(VMSRC) src/vm/lvm.h src/engine/fastpath.c src/engine/fastpath.h tests/fasttest.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -Isrc/vm -Isrc/engine $(VMSRC) src/engine/fastpath.c tests/fasttest.c -o $@ -lm
$(B)/canvastest: $(GFXSRC) src/gfx/canvas.h src/gfx/painter.h tests/canvastest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx $(GFXSRC) tests/canvastest.c -o $@ -lm
$(B)/gridcurtest: src/engine/gridcur.c src/engine/gridcur.h tests/gridcurtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -Isrc/engine src/engine/gridcur.c tests/gridcurtest.c -o $@
$(B)/schedtest: src/engine/ticksched.c src/engine/ticksched.h tests/schedtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -Isrc/engine src/engine/ticksched.c tests/schedtest.c -o $@ -lm
$(B)/vmcall: $(VMSRC) src/vm/lvm.h tests/vmcall.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -Isrc/vm $(VMSRC) tests/vmcall.c -o $@ -lm
$(B)/restest: $(RESSRC) $(RESHDR) tests/restest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) $(RESSRC) tests/restest.c -o $@ -lm

$(B)/paktest: $(RESSRC) $(RESHDR) tests/paktest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) $(RESSRC) tests/paktest.c -o $@ -lm
# vmtest reading the scripts through fs (main.pak or loose files), as the Vita build does
$(B)/vmtest-pak: $(VMSRC) src/vm/lvm.h $(RESSRC) $(RESHDR) tests/vmtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE -DVMTEST_PAK -Isrc/vm $(RESINC) $(VMSRC) $(RESSRC) tests/vmtest.c -o $@ -lm

# the PAM player: synthetic-file unit test, and a one-frame renderer for tests/pamplayer_test.py
PAMDEPS := src/anim/pam.c src/anim/pam.h $(RESSRC) $(RESHDR) $(GFXSRC) src/gfx/*.h
$(B)/pamtest_c: $(PAMDEPS) tests/pamtest_c.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx -Isrc/anim $(RESSRC) $(GFXSRC) src/anim/pam.c tests/pamtest_c.c -o $@ -lm
$(B)/pamdump: $(PAMDEPS) src/pc/pamdump.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx -Isrc/anim $(RESSRC) $(GFXSRC) src/anim/pam.c src/pc/pamdump.c -o $@ -lm
# widescreen scene previews (docs/widescreen.md): make widebg -> build/widebg_out/*.png (from the game's art: git-ignored)
$(B)/widebg: $(PAMDEPS) src/pc/widebg.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx -Isrc/anim $(RESSRC) $(GFXSRC) src/anim/pam.c src/pc/widebg.c -o $@ -lm
widebg: $(B)/widebg
	python3 tools/widebg.py
.PHONY: widebg

$(B)/pamnative: $(ENGSRC) src/engine/engine.h $(wildcard src/anim/*.h src/gfx/*.h) tests/pamnative.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/pamnative.c -o $@ -lm

$(B)/pamscripts: $(ENGSRC) src/engine/engine.h $(wildcard src/anim/*.h src/gfx/*.h) tests/pamscripts.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/pamscripts.c -o $@ -lm

# bitmap fonts + canvas
$(B)/fonttest: $(RESSRC) $(RESHDR) $(GFXSRC) src/gfx/canvas.h tests/fonttest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx $(RESSRC) $(GFXSRC) tests/fonttest.c -o $@ -lm
# every manifest font rendered to build/fontsheet.png (no window needed)
$(B)/fontsheet: $(RESSRC) $(RESHDR) $(GFXSRC) src/gfx/canvas.h src/pc/fontsheet.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx $(RESSRC) $(GFXSRC) src/pc/fontsheet.c -o $@ -lm
fontsheet: $(B)/fontsheet
	$(B)/fontsheet

# the game's start-up without a window (docs/mainmenu.md step 1)
$(B)/battle: $(ENGSRC) $(SCRSRC) $(ENGINC_FILES) src/pc/battle.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) src/pc/battle.c -o $@ -lm
$(B)/boot: $(ENGSRC) src/engine/engine.h src/vm/lvm.h $(RESHDR) src/gfx/canvas.h src/pc/boot.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) src/pc/boot.c -o $@ -lm
boot: $(B)/boot
	$(B)/boot

# the main menu rendered to PNGs (idle, each hover, diff against the native screenshot)
$(B)/menushot: $(ENGSRC) $(SCRSRC) src/engine/engine.h src/screens/mainmenu.h src/vm/lvm.h $(RESHDR) src/pc/menushot.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) $(SCRSRC) src/pc/menushot.c -o $@ -lm
menushot: $(B)/menushot
	$(B)/menushot

# the PC game window (SDL2): boot + main menu. make game runs it; --selftest drives it with scripted events
$(B)/game: $(ENGSRC) $(SCRSRC) $(ENGINC_FILES) src/engine/engine.h src/screens/mainmenu.h src/gfx/gfx.h src/gfx/gfx_util.h src/gfx/gfx_sdl.c src/gfx/painter_gfx.c src/gfx/painter.h src/vita/menuapp.c src/audio/audio_sdl.c src/pc/game.c | $(B)
	@command -v sdl2-config >/dev/null || { echo "SDL2 not found: sudo apt install libsdl2-dev"; exit 1; }
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) -Isrc/vita -I$(VFONT_DIR) $(SDL_CFLAGS) $(ENGSRC) $(SCRSRC) src/gfx/gfx_sdl.c src/gfx/painter_gfx.c src/vita/menuapp.c src/vita/vplayer_none.c src/vita/swfb.c src/vita/font8x8.c src/vita/applog.c src/audio/audio_sdl.c src/pc/game.c -o $@ $(SDL_LIBS) -lm -pthread   # T48: the Vita app's menu loop (menuapp) with sound
game: $(B)/game
	$(B)/game

# main-menu element positions in a native screenshot (owner's reference/native/menu.png; never commit it)
$(B)/findpos: $(RESSRC) $(RESHDR) $(GFXSRC) src/gfx/canvas.h src/pc/findpos.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx $(RESSRC) $(GFXSRC) src/pc/findpos.c -o $@ -lm
findpos: $(B)/findpos
	$(B)/findpos reference/native/menu.png input/main.pak $(B)/findpos_menu.png IMAGE_MM_LOGO IMAGE_MM_TOME \
	  'IMAGE_MM_LOCKED_LEFT*3' 'IMAGE_MM_LOCKED_RIGHT*3'

# menu input rules on PC (mapping, touch snapping, D-pad navigation, key repeat): tests/menuinput.c
$(B)/menuinput: $(ENGSRC) $(SCRSRC) src/vita/gfx_sw.c src/vita/applog.c tests/menuinput.c $(wildcard src/vita/*.h src/gfx/*.h src/screens/*.h src/engine/*.h) | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) -Isrc/vita $(ENGSRC) $(SCRSRC) src/vita/gfx_sw.c src/vita/applog.c tests/menuinput.c -o $@ -lm -pthread

# the Vita menu mode on PC: touch mapping checks, then the real menu loop on the software backend (tests/vitamenu.c)
$(B)/vitamenu: $(ENGSRC) $(SCRSRC) src/gfx/painter_gfx.c src/vita/gfx_sw.c src/vita/menuapp.c src/vita/swfb.c src/vita/font8x8.c src/vita/applog.c tests/vitamenu.c $(wildcard src/vita/*.h src/gfx/*.h src/screens/*.h src/engine/*.h) | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) -Isrc/vita -I$(VFONT_DIR) $(ENGSRC) $(SCRSRC) src/gfx/painter_gfx.c src/vita/gfx_sw.c src/vita/menuapp.c src/vita/vplayer_none.c src/vita/swfb.c src/vita/font8x8.c src/vita/applog.c tests/vitamenu.c -o $@ -lm -pthread

# the Vita app's line logger, PC backend
$(B)/fxtest: $(ENGSRC) $(SCRSRC) $(ENGINC_FILES) tests/fxtest.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/fxtest.c -o $@ -lm
$(B)/soak: $(ENGSRC) $(SCRSRC) $(ENGINC_FILES) tests/soak.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/soak.c -o $@ -lm
$(B)/logtest: src/vita/applog.c src/vita/applog.h tests/logtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -D_DEFAULT_SOURCE -Isrc/vita src/vita/applog.c tests/logtest.c -o $@ -pthread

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

# JPEG 2000 images -> PNG overlay (build/overlay; copy it to ux0:data/bookworm/overlay/). Checked by restest.
overlay: $(B)/restest
	tools/jp2overlay.sh $(B)/extracted $(B)/overlay
	tools/music_render.sh $(B)/extracted $(B)/overlay
	mkdir -p $(B)/overlay/properties
	[ ! -f input/BookwormAdventures.exe ] || python3 tools/exe_letterfreq.py input/BookwormAdventures.exe $(B)/overlay/properties/letterfreq.txt
	[ ! -f input/BookwormAdventures.exe ] || python3 tools/exe_loadtips.py input/BookwormAdventures.exe $(B)/overlay/properties/loadingtips.txt
	[ ! -f input/BookwormAdventures.exe ] || python3 tools/exe_text.py input/BookwormAdventures.exe $(B)/overlay/properties/exetext.txt
	$(B)/restest $(if $(wildcard input/main.pak),input/main.pak,$(B)/extracted) $(B)/overlay | grep -E '^(overlay|images|timing|FAIL|[0-9]+ passed)'

test: all
	scripts/run_vmtest.sh

# Same tests with a collection at every safepoint, under AddressSanitizer/UBSan: any GC rooting bug shows up as
# a use-after-free here. Slow (minutes); run it after touching the GC, the stack discipline or a native that calls Lua.
GCFLAGS := -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer -DLVM_GC_STRESS
GCIFLAGS := $(subst -DLVM_GC_STRESS,-DLVM_GC_STRESS_INC=7,$(GCFLAGS))
soak: $(B)/soak
	$(B)/soak --soft

test-gc: | $(B)
	$(CC) $(GCFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmtest.c -o $(B)/vmtest-gc -lm
	$(CC) $(GCFLAGS) -std=gnu99 -Isrc/vm $(VMSRC) tests/vmcall.c -o $(B)/vmcall-gc -lm
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) $(RESSRC) tests/restest.c -o $(B)/restest-gc -lm
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) $(RESSRC) tests/paktest.c -o $(B)/paktest-gc -lm
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE -DVMTEST_PAK -Isrc/vm $(RESINC) $(VMSRC) $(RESSRC) tests/vmtest.c -o $(B)/vmtest-pak-gc -lm
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE -Isrc/vita src/vita/applog.c tests/logtest.c -o $(B)/logtest-gc -pthread
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx $(RESSRC) $(GFXSRC) tests/fonttest.c -o $(B)/fonttest-gc -lm
	$(CC) $(GCFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) src/pc/boot.c -o $(B)/boot-gc -lm
	$(CC) $(GCFLAGS) -std=c99 -D_DEFAULT_SOURCE $(RESINC) -Isrc/gfx -Isrc/anim $(RESSRC) $(GFXSRC) src/anim/pam.c tests/pamtest_c.c -o $(B)/pamtest_c-gc -lm && $(B)/pamtest_c-gc | tail -1
	$(CC) $(GCFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/pamnative.c -o $(B)/pamnative-gc -lm
	$(CC) $(GCFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/pamscripts.c -o $(B)/pamscripts-gc -lm
	PAMSCRIPTS=$(B)/pamscripts-gc PAMNATIVE=$(B)/pamnative-gc VMTEST=$(B)/vmtest-gc VMCALL=$(B)/vmcall-gc RESTEST=$(B)/restest-gc PAKTEST=$(B)/paktest-gc VMTESTPAK=$(B)/vmtest-pak-gc LOGTEST=$(B)/logtest-gc FONTTEST=$(B)/fonttest-gc BOOT=$(B)/boot-gc CHURN=1 \
	  scripts/run_vmtest.sh
	@echo "incremental collector: a slice of collector work at every safepoint, so cycles interleave with every script instruction and a missing write barrier is a use-after-free (vmtest, vmcall, 5000 soak frames)"
	$(CC) $(GCIFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmtest.c -o $(B)/vmtest-gci -lm
	$(CC) $(GCIFLAGS) -std=gnu99 -Isrc/vm $(VMSRC) tests/vmcall.c -o $(B)/vmcall-gci -lm
	$(CC) $(GCIFLAGS) -std=gnu99 -D_DEFAULT_SOURCE $(ENGINC) $(ENGSRC) tests/soak.c -o $(B)/soak-gci -lm
	$(B)/vmtest-gci $(B)/extracted $(B)/filelist.txt | grep -E '^files='
	$(B)/vmcall-gci $(B)/extracted | tail -1
	$(CC) $(GCFLAGS) -std=gnu99 -Isrc/vm -Isrc/engine $(VMSRC) src/engine/fastpath.c tests/fasttest.c -o $(B)/fasttest-gc -lm && $(B)/fasttest-gc $(B)/extracted 400 > $(B)/fasttest-gc.out 2>&1; r=$$?; tail -1 $(B)/fasttest-gc.out; exit $$r
	$(CC) $(GCIFLAGS) -std=gnu99 -Isrc/vm -Isrc/engine $(VMSRC) src/engine/fastpath.c tests/fasttest.c -o $(B)/fasttest-gci -lm && $(B)/fasttest-gci $(B)/extracted 1000 > $(B)/fasttest-gci.out 2>&1; r=$$?; tail -1 $(B)/fasttest-gci.out; exit $$r
	$(if $(wildcard input/main.pak),$(B)/soak-gci --frames 5000 --soft --quiet > $(B)/soak-gci.out 2>&1 || { grep -E 'ERROR|FAIL|#[0-5] ' $(B)/soak-gci.out | head -20; exit 1; }; grep -E '^(gc|soak:)' $(B)/soak-gci.out | cut -c1-260)

clean:
	rm -rf $(B)

# ---------------------------------------------------------------------------------------------------------------
# PS Vita build (VitaSDK, no extra vdpm packages needed yet). Output: build/vita/bookworm-test.vpk
# The VPK holds only our code. Game data: ux0:data/bookworm/main.pak (or the extracted files in that folder).
VITASDK  ?= $(HOME)/vitasdk
VBIN     := $(VITASDK)/bin
VCC      := $(VBIN)/arm-vita-eabi-gcc
VB       := $(B)/vita
VITA_TITLEID := BKWM00001
# T49 (the owner, 2026-11-25): the app is named after the game
VITA_NAME    := Bookworm Adventures Deluxe
VITA_VER     := 01.00
VFONT_DIR    := $(VITASDK)/share/gcc-arm-vita-eabi/samples/common
BUILD_ID     := $(shell git describe --always --dirty 2>/dev/null || echo nogit)
VCFLAGS  := -O2 -Wall -Wextra -std=gnu99 -D_DEFAULT_SOURCE -DBUILD_ID='"$(BUILD_ID)"' -DTITLE_ID='"$(VITA_TITLEID)"' \
            -Isrc/vm -Isrc/res -Isrc/vita -Isrc/anim -Isrc/engine -Isrc/audio -Isrc/gfx -Isrc/screens -Ithird_party/stb -I$(VFONT_DIR) \
            -I$(VITASDK)/arm-vita-eabi/include/SDL2
VITA_SRC := $(VMSRC) $(RESSRC) $(ANIMSRC) src/engine/engine.c src/engine/fastpath.c src/engine/ticksched.c src/engine/gridcur.c src/engine/curtain.c src/audio/audio.c src/audio/audio_sdl.c $(GFXSRC) $(SCRSRC) src/gfx/painter_gfx.c src/gfx/gfx_sdl.c src/vita/menuapp.c src/vita/vplayer_vita.c src/vita/swfb.c src/vita/font8x8.c src/vita/viewer.c src/vita/applog.c src/vita/texprobe.c src/vita/main.c tests/vmtest.c
VITA_OBJ := $(patsubst %.c,$(VB)/obj/%.o,$(VITA_SRC))
# SDL2 (vdpm install sdl2) with the system stubs it needs (sdl2-config --libs lists them)
VITA_LIBS := $(shell $(VITASDK)/arm-vita-eabi/bin/sdl2-config --libs 2>/dev/null) -lSceAvPlayer_stub -lSceDisplay_stub -lSceCtrl_stub -lSceTouch_stub -lScePower_stub -lSceSysmem_stub -lSceLibKernel_stub -lm

# T47: the Flash cutscenes (the owner's input/*.swf) rendered by our tools/swfrender.c and encoded as H.264 into the overlay (never git)
$(B)/swfrender: tools/swfrender.c | $(B)
	$(CC) -O2 -Wall -Wextra -std=c99 -D_DEFAULT_SOURCE $< -o $@ -lm
.PHONY: cutscenes
cutscenes: $(B)/swfrender
	sh tools/cutscenes.sh input build/overlay

.PHONY: vita vita-preview
vita: $(VB)/bookworm-test.vpk

$(VB)/obj/%.o: %.c $(wildcard src/*/*.h) | $(B)
	@mkdir -p $(dir $@)
	@test -x $(VCC) || { echo "arm-vita-eabi-gcc not found; set VITASDK (now $(VITASDK))"; exit 1; }
	$(VCC) $(VCFLAGS) -c $< -o $@
# main.c shows BUILD_ID: rebuild it whenever the ID changes (the stamp is rewritten only when it differs)
$(VB)/build_id.stamp: FORCE
	@mkdir -p $(VB); echo '$(BUILD_ID)' | cmp -s - $@ || echo '$(BUILD_ID)' > $@
$(VB)/obj/src/vita/main.o: $(VB)/build_id.stamp
# make vita VITA_SLOW_PROF=2: the battle profiles the updates of the attack, death and stage change and logs a slow one's top functions (T3 diagnostics;
# slows those updates). The stamp rebuilds menuapp.o when the value changes.
VITA_SLOW_PROF ?= 0
$(VB)/slowprof.stamp: FORCE
	@mkdir -p $(VB); echo '$(VITA_SLOW_PROF)' | cmp -s - $@ || echo '$(VITA_SLOW_PROF)' > $@
$(VB)/obj/src/vita/menuapp.o: $(VB)/slowprof.stamp
$(VB)/obj/src/vita/menuapp.o: VCFLAGS += -DVITA_SLOW_PROF=$(VITA_SLOW_PROF)
# engine.c includes battle.inc: without this the Vita object kept an old battle.inc (the PC rules list it themselves)
$(VB)/obj/src/engine/engine.o: $(ENGINC_FILES)
.PHONY: FORCE
FORCE:
# vmtest.c becomes a function the Vita app calls (Triangle on the test screen)
$(VB)/obj/tests/vmtest.o: VCFLAGS += -Dmain=vmtest_main -DVMTEST_PAK -DVMTEST_LOG

# scripts/vita_link.sh: links, and relinks with a small pad when the code ends too close to the data segment for vita-elf-create's SCE data
$(VB)/bookworm.elf: $(VITA_OBJ) scripts/vita_link.sh
	scripts/vita_link.sh $@ $(VCC) $(VBIN)/arm-vita-eabi-readelf -- $(VITA_OBJ) $(VITA_LIBS)
$(VB)/eboot.bin: $(VB)/bookworm.elf
	$(VBIN)/vita-elf-create $< $(VB)/bookworm.velf
	$(VBIN)/vita-make-fself -s $(VB)/bookworm.velf $@
$(VB)/name.stamp: FORCE
	@mkdir -p $(VB); echo '$(VITA_NAME) $(VITA_TITLEID) $(VITA_VER)' | cmp -s - $@ || echo '$(VITA_NAME) $(VITA_TITLEID) $(VITA_VER)' > $@
$(VB)/param.sfo: $(VB)/name.stamp
	@mkdir -p $(VB)
	$(VBIN)/vita-mksfoex -s APP_VER=$(VITA_VER) -s TITLE_ID=$(VITA_TITLEID) "$(VITA_NAME)" $@
# T49: the icon (the exe's own icon) and the LiveArea (the main menu's background and logo), made from the owner's copy at build time into build/ (never git;
# the owner allowed the game's art in this locally built VPK, 2026-11-25). Without input/BookwormAdventures.exe or the overlay the VPK has the default look.
VITA_EXE := input/BookwormAdventures.exe
VITA_LA  := $(VB)/sce_sys
VITA_LA_FILES := icon0.png livearea/contents/bg.png livearea/contents/startup.png livearea/contents/template.xml
# Otherwise, and always with RELEASE=1 (the public VPK), our own icon and LiveArea from src/vita/livearea (tools/public_livearea.sh): nothing from the game.
VITA_PUB := src/vita/livearea
VITA_LA_DEP  := $(VITA_PUB)/icon0.png
VITA_LA_ARGS := -a $(VITA_PUB)/icon0.png=sce_sys/icon0.png $(foreach f,bg.png startup.png template.xml,-a $(VITA_PUB)/$(f)=sce_sys/livearea/contents/$(f))
ifeq ($(RELEASE),)
ifneq ($(wildcard $(VITA_EXE)),)
ifneq ($(wildcard build/overlay/images/mainmenu/mainmenu_bg.png),)
VITA_LA_DEP  := $(VITA_LA)/icon0.png
VITA_LA_ARGS := $(foreach f,$(VITA_LA_FILES),-a $(VITA_LA)/$(f)=sce_sys/$(f))
endif
endif
endif
$(VITA_LA)/icon0.png: tools/vita_livearea.sh src/vita/livearea/template.xml $(VITA_EXE)
	sh tools/vita_livearea.sh $(VITA_EXE) build/overlay $(VITA_LA)
$(VB)/bookworm-test.vpk: $(VB)/eboot.bin $(VB)/param.sfo $(VITA_LA_DEP)
	rm -f $@
	$(VBIN)/vita-pack-vpk -s $(VB)/param.sfo -b $(VB)/eboot.bin $(VITA_LA_ARGS) $@

# The same test screen rendered on PC to build/vita-preview.ppm (check layout without the device)
vita-preview: $(RESSRC) src/vita/*.c src/vita/*.h | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -D_DEFAULT_SOURCE -Isrc/res -Isrc/vita -Ithird_party/stb -I$(VFONT_DIR) \
	  $(RESSRC) src/vita/swfb.c src/vita/font8x8.c src/vita/viewer.c src/vita/applog.c src/vita/preview_pc.c -o $(B)/vita-preview -lm
	$(B)/vita-preview $(if $(wildcard input/main.pak),input,$(B)/extracted) $(B)/vita-preview.ppm

# The data for the Vita in one step, from the player's own copy in input/ (main.pak, BookwormAdventures.exe, the four .swf cutscenes):
# build/vita-data/bookworm/ holds main.pak and overlay/; copy that folder to ux0:data/ on the Vita. Never shared: it is the game's data.
.PHONY: vita-data
vita-data:
	@test -f input/main.pak || { echo "vita-data: put your game's main.pak (and BookwormAdventures.exe and the .swf files) into input/ first"; exit 1; }
	$(MAKE) extract
	$(MAKE) overlay
	@if ls input/*.swf >/dev/null 2>&1; then $(MAKE) cutscenes; else echo "vita-data: no .swf files in input/: the cutscenes will be skipped"; fi
	rm -rf $(B)/vita-data && mkdir -p $(B)/vita-data/bookworm
	cp input/main.pak $(B)/vita-data/bookworm/
	cp -r $(B)/overlay $(B)/vita-data/bookworm/overlay
	@echo "vita-data: done. Copy the folder $(B)/vita-data/bookworm to ux0:data/ on your Vita (so you have ux0:data/bookworm/main.pak)."
