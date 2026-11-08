/* boot.c - run the game's start-up headless and print the boot log (docs/mainmenu.md step 1).
 *   build/boot [DATA]      default: input/main.pak, else build/extracted
 * Exit status: number of failed boot steps. */
#include "engine.h"
#include <stdio.h>

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : NULL;
    if (!data) { FILE *f = fopen("input/main.pak", "rb"); data = f ? "input/main.pak" : "build/extracted"; if (f) fclose(f); }
    char err[400];
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 99; }
    int failed = eng_boot();
    eng_shutdown();
    return failed;
}
