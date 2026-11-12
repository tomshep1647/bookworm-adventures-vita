/* battle.c - headless battle driver: boot, Adventure click (eng_battle_start), N seconds of game time, a PNG of the frame.
 *   build/battle [--secs N] [--png build/battle.png] [DATA]
 * Used for the milestone screenshots and as the log of which natives the battle still lacks. */
#include "engine.h"
#include "fs.h"
#include "painter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *data = "input/main.pak", *png = "build/battle.png";
    double secs = 2;
    const char *evals[16]; int nev = 0, dump = 0; const char *dump_path = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--dump-data") && i + 1 < argc) { dump = 1; dump_path = argv[++i]; }
        else if (!strcmp(argv[i], "--eval") && i + 1 < argc && nev < 16) evals[nev++] = argv[++i];
        else if (!strcmp(argv[i], "--png") && i + 1 < argc) png = argv[++i];
        else data = argv[i];
    }
    char err[400];
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    int failed = eng_boot();
    printf("boot: %d failed step(s), %d missing native(s)\n", failed, eng_missing_count());
    if (dump) {      /* data only: the battle is started (creatures read the player) but nothing is drawn */
        if (eng_battle_start() != 0) { fprintf(stderr, "battle start failed\n"); return 1; }
        int dr = eng_dump_data(dump_path);
        printf("dump: %s (%s), %d missing native(s)\n", dump_path, dr == 0 ? "ok" : "FAILED", eng_missing_count());
        eng_shutdown();
        return dr ? 1 : 0;
    }
    int rc = eng_battle_start();
    printf("battle start: %s, %d missing native(s)\n", rc == 0 ? "ok" : "FAILED", eng_missing_count());
    Canvas c;
    canvas_init(&c, 800, 600);
    CanvasPainter cp;
    canvas_painter_init(&cp, &c);
    eng_set_painter(&cp.base);
    for (double t = 0; t < secs; t += 0.02) eng_battle_update(0.02);
    for (int i = 0; i < nev; i++) { char o[400]; eng_eval(evals[i], o, sizeof o); printf("eval %s => %s\n", evals[i], o); }
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    eng_battle_draw(&cp.base);
    canvas_write_png(&c, png);
    printf("wrote %s after %.1f s of game time, %d missing native(s)\n", png, secs, eng_missing_count());
    canvas_free(&c);
    eng_shutdown();
    return rc ? 1 : 0;
}
