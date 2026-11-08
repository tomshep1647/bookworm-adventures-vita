/* menuapp.c - see menuapp.h. Controls: touch = mouse (finger down hovers, lifting over the same button activates),
 * D-pad moves between unlocked items, Cross activates, Start quits (handled by the platform poll as GFX_EV_QUIT). */
#include "menuapp.h"
#include "applog.h"
#include "canvas.h"
#include "engine.h"
#include "fs.h"
#include "gfx.h"
#include "gfx_sw.h"
#include "mainmenu.h"
#include <stdio.h>
#include <string.h>

#define W 800
#define H 600
#define STAT_FRAMES 300

static int g_quit;
static const MenuAppCfg *g_cfg;

static void eng_to_log(const char *line) { log_line("engine: %s", line); }
static double clock_now(void) { return g_cfg->now(); }

static void activate(int b) {
    if (b < 0) return;
    log_line("activated %s%s", mm_name(b), b == MM_QUIT ? " -> quit" : " -> not built yet");
    if (b == MM_QUIT) g_quit = 1;   /* TODO(verify): the original asked "really quit?" first (MM_REALLY_QUIT_*, not built) */
}

static int handle(MainMenu *m, const GfxEvent *ev) {
    switch (ev->type) {
    case GFX_EV_QUIT: g_quit = 1; return -1;
    case GFX_EV_MOUSE_MOVE: return mm_mouse_move(m, ev->x, ev->y);
    case GFX_EV_MOUSE_DOWN: return mm_mouse_down(m, ev->x, ev->y);
    case GFX_EV_MOUSE_UP: return mm_mouse_up(m, ev->x, ev->y);
    case GFX_EV_KEY:
        switch (ev->key) {
        case GFX_KEY_LEFT: return mm_key(m, MMK_LEFT);
        case GFX_KEY_RIGHT: return mm_key(m, MMK_RIGHT);
        case GFX_KEY_UP: return mm_key(m, MMK_UP);
        case GFX_KEY_DOWN: return mm_key(m, MMK_DOWN);
        case GFX_KEY_ENTER: return mm_key(m, MMK_ACTIVATE);
        default: return -1;
        }
    default: return -1;
    }
}

static void log_gc_mem(const char *when) {
    VMGCStats g = vm_gc_stats();
    char mem[240];
    g_cfg->memtext(mem, sizeof mem);
    log_line("%s: gc %lu collections (%lu automatic), total %.1f ms, longest pause %.1f ms, heap %lu KB (peak %lu KB, next at %lu KB)",
             when, g.collections, g.automatic, g.seconds * 1000.0, g.longest * 1000.0,
             (unsigned long)(vm_gc_bytes() / 1024), (unsigned long)(g.peak / 1024), (unsigned long)(g.threshold / 1024));
    log_line("%s: %s", when, mem);
}

int menuapp_run(const MenuAppCfg *cfg) {
    g_cfg = cfg;
    g_quit = 0;
    vm_gc_clock = clock_now;
    eng_set_log(eng_to_log);

    double t0 = cfg->now();
    char err[400];
    if (eng_init(cfg->data, err, sizeof err) != 0) { log_line("eng_init failed: %s", err); return -1; }
    if (!fs_overlay_path() && cfg->overlay) fs_set_overlay(cfg->overlay);
    if (fs_pak_path())
        log_line("pak: %s, %d files, index %lu KB in memory", fs_pak_path(), fs_pak_files(), (unsigned long)(fs_pak_index_bytes() / 1024));
    else log_line("no main.pak: loose files from %s", fs_root());
    if (fs_overlay_path()) log_line("overlay: %s, %d files (served before the pak)", fs_overlay_path(), fs_overlay_files());
    else log_line("overlay: none (the JPEG 2000 images, e.g. the menu background, will not load)");
    int failed = eng_boot();
    log_line("boot: %d failed step(s), %d missing native(s), %.2f s", failed, eng_missing_count(), cfg->now() - t0);
    log_gc_mem("after boot");

    MainMenu m;
    mm_init(&m, "Lex");                /* TODO: the real profile (users/NAME.dat) and its name */
    mm_read_profile(&m);
    Canvas c;
    if (canvas_init(&c, W, H) != 0) { log_line("out of memory for the %dx%d canvas", W, H); return -1; }
    if (gfx_init("Bookworm Adventures (rebuild)", W, H, 960, 544) != 0) { log_line("gfx_init failed"); canvas_free(&c); return -1; }
    GfxTexture *screen = gfx_texture_create(W, H, c.px);
    int cx, cy, cw, ch;
    gfxsw_canvas_rect(&cx, &cy, &cw, &ch);
    log_line("screen: canvas %dx%d at x %d y %d size %dx%d on %dx%d, nearest-neighbour software scaling", W, H, cx, cy, cw, ch, cfg->fb->w, cfg->fb->h);

    char id1[16], id2[16];
    snprintf(id1, sizeof id1, "%.13s", cfg->build);
    snprintf(id2, sizeof id2, "%.13s", strlen(cfg->build) > 13 ? cfg->build + 13 : "");

    double sum_work = 0, worst_work = 0, sum_frame = 0, worst_frame = 0, sum_draw = 0, first_work = 0;
    int worst_work_at = 0, frames = 0;
    double frame_start = cfg->now();
    log_line("menu loop: start");
    while (!g_quit && (cfg->max_frames == 0 || frames < cfg->max_frames)) {
        cfg->poll();
        GfxEvent ev;
        while (gfx_poll(&ev) != GFX_EV_NONE) activate(handle(&m, &ev));
        if (g_quit) break;

        double a = cfg->now();
        mm_draw(&m, &c);
        double b = cfg->now();
        gfx_texture_update(screen, c.px);
        gfx_clear(0, 0, 0);
        gfx_draw(screen, 0, 0, W, H, 0, 0, W, H);
        fb_text(cfg->fb, 6, 6, "bookworm-vita", FB_RGB(200, 200, 200), 1);
        fb_text(cfg->fb, 6, 18, "build", FB_RGB(200, 200, 200), 1);
        fb_text(cfg->fb, 6, 30, id1, FB_RGB(255, 255, 255), 1);
        if (id2[0]) fb_text(cfg->fb, 6, 42, id2, FB_RGB(255, 255, 255), 1);
        fb_text(cfg->fb, 6, cfg->fb->h - 18, "Start: quit", FB_RGB(200, 200, 200), 1);
        double work_end = cfg->now();
        gfx_present();                  /* waits for vblank, so frame time is capped at 16.7 ms */
        double end = cfg->now();

        frames++;
        if (frames <= STAT_FRAMES) {
            double work = work_end - frame_start, frame = end - frame_start;
            /* "work" = input + menu draw + scale + text, "frame" = loop to loop including the vblank wait */
            if (frames == 1) first_work = work;
            sum_work += work; sum_frame += frame; sum_draw += b - a;
            if (work > worst_work) { worst_work = work; worst_work_at = frames; }
            if (frame > worst_frame) worst_frame = frame;
            if (frames == STAT_FRAMES) {
                log_line("menu frames 1..%d: work avg %.2f ms worst %.2f ms (frame %d; frame 1 = %.2f ms, loads images on first use), "
                         "menu draw avg %.2f ms, frame time incl. vblank avg %.2f ms worst %.2f ms",
                         STAT_FRAMES, sum_work * 1000 / STAT_FRAMES, worst_work * 1000, worst_work_at, first_work * 1000,
                         sum_draw * 1000 / STAT_FRAMES, sum_frame * 1000 / STAT_FRAMES, worst_frame * 1000);
                log_gc_mem("after 300 frames");
            }
        }
        frame_start = end;
    }
    log_line("menu loop: end after %d frames", frames);
    log_gc_mem("at exit");
    gfx_texture_destroy(screen);
    gfx_shutdown();
    canvas_free(&c);
    eng_shutdown();
    return 0;
}
