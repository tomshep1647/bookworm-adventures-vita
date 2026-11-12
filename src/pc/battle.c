/* battle.c - headless battle driver: boot, Adventure click (eng_battle_start), N seconds of game time, a PNG of the frame.
 *   build/battle [--secs N] [--png build/battle.png] [DATA]
 * Used for the milestone screenshots and as the log of which natives the battle still lacks. */
#include "engine.h"
#include "fs.h"
#include "gfx.h"
#include "painter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *data = "input/main.pak", *png = "build/battle.png";
    double secs = 2;
    const char *evals[16]; int nev = 0, dump = 0; const char *dump_path = NULL, *script = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--board") && i + 1 < argc) eng_battle_fix_board(argv[++i]);
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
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
    if (script) {      /* input as a list of commands: click X Y [BUTTON] | key NAME | wait SECS | word  (separated by ;) */
        char buf[1000]; snprintf(buf, sizeof buf, "%s", script);
        char *next;
        for (char *cmd = buf; cmd && *cmd; cmd = next) {     /* not strtok: the engine uses it */
            next = strchr(cmd, ';');
            if (next) *next++ = 0;
            int x, y, b = 1; double w; char nm[32];
            if (sscanf(cmd, " click %d %d %d", &x, &y, &b) >= 2) { eng_battle_mouse_move(x, y); eng_battle_mouse(x, y, b, 1); eng_battle_mouse(x, y, b, 0); }
            else if (sscanf(cmd, " move %d %d", &x, &y) == 2) eng_battle_mouse_move(x, y);
            else if (sscanf(cmd, " wait %lf", &w) == 1) for (double t = 0; t < w; t += 0.02) eng_battle_update(0.02);
            else if (sscanf(cmd, " key %31s", nm) == 1) {
                static const struct { const char *n; int k; } keys[] = {{"enter", GFX_KEY_ENTER}, {"4", GFX_KEY_4}, {"backspace", GFX_KEY_BACKSPACE}, {"square", GFX_KEY_SQUARE},
                    {"circle", GFX_KEY_CIRCLE}, {"triangle", GFX_KEY_TRIANGLE}, {"cross", GFX_KEY_CROSS}, {"left", GFX_KEY_LEFT}, {"right", GFX_KEY_RIGHT}, {"up", GFX_KEY_UP}, {"down", GFX_KEY_DOWN}, {"l", GFX_KEY_L}};
                for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) if (!strcmp(nm, keys[i].n)) eng_battle_key(keys[i].k);
            } else if (sscanf(cmd, " dict %31s", nm) == 1) printf("dict: %s => %d\n", nm, eng_dict_check(nm));
            else if (strstr(cmd, "word")) { char wb[64]; int v, l, n = eng_battle_word(wb, sizeof wb, &v, &l); printf("word: tiles=%d text=%s valid=%d attack_lit=%d\n", n, wb, v, l); }
        }
    }
    for (int i = 0; i < nev; i++) { char o[400]; eng_eval(evals[i], o, sizeof o); printf("eval %s => %s\n", evals[i], o); }
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    eng_battle_draw(&cp.base);
    canvas_write_png(&c, png);
    printf("wrote %s after %.1f s of game time, %d missing native(s)\n", png, secs, eng_missing_count());
    canvas_free(&c);
    eng_shutdown();
    return rc ? 1 : 0;
}
