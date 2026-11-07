# bookworm-vita: PC build of the script VM and tests. (Vita build is added later with VitaSDK.)
CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
B      := build
VMSRC  := src/vm/lvm.c src/vm/lcompile.c

.PHONY: all extract test clean
all: $(B)/vmtest $(B)/vmcall

$(B)/vmtest: $(VMSRC) src/vm/lvm.h tests/vmtest.c | $(B)
	$(CC) $(CFLAGS) -std=c99 -Isrc/vm $(VMSRC) tests/vmtest.c -o $@ -lm
$(B)/vmcall: $(VMSRC) src/vm/lvm.h tests/vmcall.c | $(B)
	$(CC) $(CFLAGS) -std=gnu99 -Isrc/vm $(VMSRC) tests/vmcall.c -o $@ -lm
$(B):
	mkdir -p $(B)

# Needs your own copy of the game: put main.pak in input/
extract:
	python3 tools/unpak.py input/main.pak $(B)/extracted

test: all
	scripts/run_vmtest.sh

clean:
	rm -rf $(B)
