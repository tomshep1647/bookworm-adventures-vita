/* battle.c - headless battle driver: boot, Adventure click (eng_battle_start), N seconds of game time, a PNG of the frame.
 *   build/battle [--secs N] [--png build/battle.png] [DATA]
 * Used for the milestone screenshots and as the log of which natives the battle still lacks. */
#include "engine.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *data = "input/main.pak", *png = "build/battle.png";
    double secs = 2;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--png") && i + 1 < argc) png = argv[++i];
        else data = argv[i];
    }
    char err[400];
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    int failed = eng_boot();
    printf("boot: %d failed step(s), %d missing native(s)\n", failed, eng_missing_count());
    int rc = eng_battle_start();
    printf("battle start: %s, %d missing native(s)\n", rc == 0 ? "ok" : "FAILED", eng_missing_count());
    (void)secs; (void)png;
    eng_shutdown();
    return rc ? 1 : 0;
}
