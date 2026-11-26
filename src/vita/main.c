#include <time.h>
/* main.c - Vita test build: a framebuffer screen that shows images from resources.xml and can run the
 * script VM check (tests/vmtest.c, every script's main chunk) on the device.
 *
 * No libraries beyond VitaSDK's own stubs: the screen is drawn in software (swfb.c) and handed to SceDisplay.
 * Game data is read from DATA_ROOT/main.pak (the game's own pak, read in place), or from the extracted files
 * in DATA_ROOT if there is no pak. Nothing from the pak is in the VPK.
 *
 * Log: DATA_ROOT/log.txt through applog.c, one sceIoOpen/Write/Close per line (no stdio, nothing buffered), so it
 * survives crashes. The earlier build reopened stdout and stderr onto the same file with freopen and left a 0-byte
 * log on the device; see docs/vita.md. The log status (OK with line/byte count, or FAILED with the error) is on screen.
 *
 * Default mode: the main menu (menuapp.c) through SDL2's renderer (GXM, gfx_sdl.c): 800x600 canvas, bilinear to 960x544,
 *   letterboxed to 725x544. Touch = mouse, D-pad moves between unlocked items, Cross activates, Start quits.
 * Hold L while launching: the old test screen instead. Its controls: Left/Right previous/next image, L/R jump 10,
 *   Triangle run the VM check (once), Start quit.
 */
#include "engine.h"
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/power.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "applog.h"
#include "swfb.h"
#include "fs.h"
#include "gfx.h"
#include "menuapp.h"
#include "padrep.h"
#include "texprobe.h"
#include "viewer.h"

#define DATA_ROOT "ux0:data/bookworm"
#define SCREEN_W 960
#define SCREEN_H 544
#define FB_BYTES (SCREEN_W * SCREEN_H * 4)
#define FB_BLOCK ((FB_BYTES + 0x3FFFF) & ~0x3FFFF)   /* CDRAM blocks are 256 KiB aligned */

/* The VM recurses in C (vm_call) with sizeable locals; the default main thread stack is too small for it. */
const SceSize sceUserMainThreadStackSize = 1024 * 1024;

#ifndef BUILD_ID
#define BUILD_ID "dev"
#endif
#ifndef TITLE_ID
#define TITLE_ID "?"
#endif

int vmtest_main(int argc, char **argv);
#define VM_CHURN "2000"   /* tests/vmtest.c, compiled with -Dmain=vmtest_main */

static void *g_fb[2];
static int g_cur;

static int display_init(void) {
    for (int i = 0; i < 2; i++) {
        SceUID uid = sceKernelAllocMemBlock("bookworm_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, FB_BLOCK, NULL);
        if (uid < 0) { log_line("sceKernelAllocMemBlock(fb%d) = 0x%08X", i, (unsigned)uid); return -1; }
        int r = sceKernelGetMemBlockBase(uid, &g_fb[i]);
        if (r < 0) { log_line("sceKernelGetMemBlockBase(fb%d) = 0x%08X", i, (unsigned)r); return -1; }
        memset(g_fb[i], 0, FB_BYTES);
    }
    return 0;
}
/* copy the finished frame into the back framebuffer and flip on the next vblank */
static void display_show(const uint32_t *frame) {
    int back = g_cur ^ 1;
    memcpy(g_fb[back], frame, FB_BYTES);
    SceDisplayFrameBuf fb;
    memset(&fb, 0, sizeof fb);
    fb.size = sizeof fb;
    fb.base = g_fb[back];
    fb.pitch = SCREEN_W;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width = SCREEN_W;
    fb.height = SCREEN_H;
    int r = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    if (r < 0) { static int logged; if (!logged++) log_line("sceDisplaySetFrameBuf = 0x%08X", (unsigned)r); }
    sceDisplayWaitVblankStart();
    g_cur = back;
}

#define GREEN FB_RGB(120, 230, 120)
#define RED FB_RGB(255, 90, 90)
#define LINE_VM 0
#define LINE_MEM 1
#define LINE_LOG 2

static void set_line(Viewer *v, int i, uint32_t color, const char *text, int to_log) {
    snprintf(v->line[i], sizeof v->line[i], "%.190s", text);
    v->line_color[i] = color;
    if (to_log) log_line("%s", text);
}

/* the log's own status, refreshed before every frame */
static void show_log_status(Viewer *v) {
    set_line(v, LINE_LOG, log_ok() ? GREEN : RED, log_status(), 0);
}

static void memory_text(char *buf, size_t sz) {
    struct mallinfo mi = mallinfo();
    SceKernelFreeMemorySizeInfo fm;
    memset(&fm, 0, sizeof fm);
    fm.size = sizeof fm;
    if (sceKernelGetFreeMemorySize(&fm) >= 0)
        snprintf(buf, sz, "memory: malloc %d KB in use (arena %d KB); free: user %d KB, cdram %d KB, phycont %d KB",
                 mi.uordblks / 1024, mi.arena / 1024, fm.size_user / 1024, fm.size_cdram / 1024, fm.size_phycont / 1024);
    else
        snprintf(buf, sz, "memory: malloc %d KB in use (arena %d KB)", mi.uordblks / 1024, mi.arena / 1024);
}

static void show_memory(Viewer *v) {
    char buf[200];
    memory_text(buf, sizeof buf);
    set_line(v, LINE_MEM, 0, buf, 1);
}

/* one line per image shown: size, read and decode time in ms, and which files (and from where) were used */
static void log_image(const Viewer *v) {
    const ImgInfo *in = &v->info;
    char files[600];
    snprintf(files, sizeof files, "%s:%s%s%s%s%s", in->color_src[0] ? in->color_src : "-", in->color[0] ? in->color : "-",
             in->mask[0] ? "  mask " : "", in->mask[0] ? in->mask_src : "", in->mask[0] ? ":" : "", in->mask);
    if (v->have_img)
        log_line("show %s: %dx%d, read %.1f ms, decode %.1f ms  [%s]%s%s", v->m.res[v->idx].id, v->img.w, v->img.h,
                 in->read_ms, in->decode_ms, files, v->img_msg[0] ? "  " : "", v->img_msg);
    else
        log_line("show %s: FAILED %s (read %.1f ms, decode %.1f ms)", v->m.res[v->idx].id, v->img_msg, in->read_ms, in->decode_ms);
}

static void run_vm_check(Viewer *v) {
    /* with main.pak the script list comes from the pak index ("-"); with loose files from filelist.txt */
    /* argv[3]: GC churn rounds after loading (DupTable copies on top of the live heap, see tests/vmtest.c) */
    char *argv[] = {"vmtest", DATA_ROOT, fs_pak_path() ? "-" : DATA_ROOT "/filelist.txt", VM_CHURN, NULL};
    if (!fs_pak_path()) {
        FILE *f = fopen(argv[2], "r");
        if (!f) { set_line(v, LINE_VM, RED, "VM check: no main.pak and no " DATA_ROOT "/filelist.txt", 1); return; }
        fclose(f);
    }
    char mem[200];
    memory_text(mem, sizeof mem);
    log_line("--- VM check: start (script list: %s) ---", argv[2]);
    log_line("before VM check: %s", mem);
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    int rc = vmtest_main(4, argv);   /* its report lines go to the log (vmtest.c, VMTEST_LOG) */
    SceUInt64 t1 = sceKernelGetProcessTimeWide();
    fs_mount(DATA_ROOT, NULL, 0);   /* vmtest_main mounted it again; reset to a clean state for the viewer */
    char buf[160];
    snprintf(buf, sizeof buf, "VM check: %s (rc %d) in %.2f s", rc == 0 ? "all scripts loaded and ran" : "FAILED", rc,
             (double)(t1 - t0) / 1e6);
    set_line(v, LINE_VM, rc == 0 ? GREEN : RED, buf, 1);
    show_memory(v);
    log_line("--- VM check: end ---");
}

static double now_s(void) { return (double)sceKernelGetProcessTimeWide() / 1e6; }

/* menu mode: D-pad and left stick -> GFX_KEY_* with repeat (padrep.h); Cross/Start on the edge; Select toggles the touch debug mode.
 * Touch comes from SDL's finger events inside gfx_sdl.c. */
static void poll_input(void) {
    static unsigned prev;
    static PadRep rep;
    static PadStick stick;
    static double last_raw_log; static int log_lx = -999, log_ly = -999, was_cal;
    static int panel_logged;
    SceCtrlData pad;
    memset(&pad, 0, sizeof pad);
    sceCtrlPeekBufferPositive(0, &pad, 1);
    unsigned pressed = pad.buttons & ~prev;
    prev = pad.buttons;
    if (!panel_logged) {                 /* once: what the front panel reports (for the touch mapping, see docs/mainmenu.md) */
        panel_logged = 1;
        SceTouchPanelInfo pi;
        memset(&pi, 0, sizeof pi);
        int r = sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &pi);
        log_line("front touch panel (rc 0x%X): active area x %d..%d y %d..%d, display area x %d..%d y %d..%d", (unsigned)r, pi.minAaX, pi.maxAaX,
                 pi.minAaY, pi.maxAaY, pi.minDispX, pi.maxDispX, pi.minDispY, pi.maxDispY);
    }
    if ((pressed & SCE_CTRL_START) && !eng_dialog_open()) gfx_post_quit();   /* T38: not while a dialog (or the system keyboard over it) is up: Start reached the app through the keyboard */
    if (pressed & SCE_CTRL_SELECT) menuapp_toggle_debug();
    double tnow = now_s();
    unsigned dirs = padstick_update(&stick, pad.lx, pad.ly, tnow);
    if (stick.calibrated && !was_cal) {
        was_cal = 1;
        log_line("left stick calibrated: resting position %d,%d (nominal 128,128) from %d samples, spread x %d y %d; dead zone %d press / %d release around it",
                 stick.cx, stick.cy, stick.n, stick.maxx - stick.minx, stick.maxy - stick.miny, PADSTICK_PRESS, PADSTICK_RELEASE);
    }
    if (menuapp_debug_on() && (abs(pad.lx - log_lx) >= 3 || abs(pad.ly - log_ly) >= 3) && tnow - last_raw_log >= 0.1) {   /* debug mode (Select): raw stick values */
        last_raw_log = tnow; log_lx = pad.lx; log_ly = pad.ly;
        log_line("stick raw lx %d ly %d; centre %d,%d%s; offset %d,%d; dirs 0x%X", pad.lx, pad.ly, stick.calibrated ? stick.cx : 128, stick.calibrated ? stick.cy : 128,
                 stick.calibrated ? "" : " (not calibrated yet)", pad.lx - (stick.calibrated ? stick.cx : 128), pad.ly - (stick.calibrated ? stick.cy : 128), dirs);
    }
    if (pad.buttons & SCE_CTRL_LEFT) dirs |= PADREP_LEFT;
    if (pad.buttons & SCE_CTRL_RIGHT) dirs |= PADREP_RIGHT;
    if (pad.buttons & SCE_CTRL_UP) dirs |= PADREP_UP;
    if (pad.buttons & SCE_CTRL_DOWN) dirs |= PADREP_DOWN;
    unsigned fire = padrep_update(&rep, dirs, tnow);
    if (fire & PADREP_LEFT) gfx_post_key(GFX_KEY_LEFT);
    if (fire & PADREP_RIGHT) gfx_post_key(GFX_KEY_RIGHT);
    if (fire & PADREP_UP) gfx_post_key(GFX_KEY_UP);
    if (fire & PADREP_DOWN) gfx_post_key(GFX_KEY_DOWN);
    if (pressed & SCE_CTRL_CROSS) gfx_post_key(GFX_KEY_CROSS);       /* menu: activate; battle: add the tile under the cursor */
    if (pressed & SCE_CTRL_CIRCLE) { if (menuapp_debug_on()) menuapp_debug_weak_enemy(); else gfx_post_key(GFX_KEY_CIRCLE); }   /* debug mode (Select): the enemy to a quarter heart (T15: a quick kill) */
    if (pressed & SCE_CTRL_TRIANGLE) { if (menuapp_debug_on()) menuapp_debug_low_health(); else gfx_post_key(GFX_KEY_TRIANGLE); }   /* debug mode (Select): Lex to a quarter heart (testing a defeat) */
    if (pressed & SCE_CTRL_SQUARE) { if (menuapp_debug_on() && !eng_hut_active()) menuapp_debug_unlock_minigames(); else gfx_post_key(GFX_KEY_SQUARE); }   /* debug mode: unlock the mini-games, open the hut (T43) */
    if (pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) log_line("pad: %s pressed (buttons 0x%X)", pressed & SCE_CTRL_LTRIGGER ? "L" : "R", pad.buttons);
    if (pressed & SCE_CTRL_LTRIGGER) gfx_post_key(GFX_KEY_L);
    if (pressed & SCE_CTRL_RTRIGGER) gfx_post_key(GFX_KEY_R);       /* the Hall of Fame: the next page */
}

/* maximum clocks: ARM 444 MHz, bus 222, GPU 222, GPU crossbar 166 (the SDK's documented maxima) */
static void max_clocks(void) {
    log_line("clocks before: arm %d, bus %d, gpu %d, gpu xbar %d MHz", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
             scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
    int r1 = scePowerSetArmClockFrequency(444), r2 = scePowerSetBusClockFrequency(222), r3 = scePowerSetGpuClockFrequency(222),
        r4 = scePowerSetGpuXbarClockFrequency(166);
    log_line("clocks set (results 0x%X 0x%X 0x%X 0x%X): arm %d, bus %d, gpu %d, gpu xbar %d MHz", (unsigned)r1, (unsigned)r2, (unsigned)r3,
             (unsigned)r4, scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(),
             scePowerGetGpuXbarClockFrequency());
}

#include "audio_sdl.h"
#include "fs.h"
static int open_audio(char *info, int infosz) {       /* T30: the game's sound; T35: its effects decoded in the background from here on */
    int r = audio_sdl_open(fs_read, info, infosz);
    if (r == 0 && audio_sdl_prefetch(fs_set_lock) != 0) { size_t l = strlen(info); snprintf(info + l, (size_t)infosz - l, "; effect prefetch thread NOT started"); }
    return r;
}
static int run_menu(void) {
    max_clocks();
    eng_seed_random((unsigned long)sceKernelGetProcessTimeWide() ^ (unsigned long)time(NULL) * 2654435761u);   /* T32: a different board each game */
    eng_options_file = DATA_ROOT "/options.txt";     /* T36: the Options dialog's settings */
    eng_users_dir = DATA_ROOT;                       /* T38: the users (users.txt) and their profiles; the first keeps profile.dat (T8) */
    MenuAppCfg cfg = {DATA_ROOT, BUILD_ID, now_s, memory_text, poll_input, NULL, 0, open_audio};
    int rc = menuapp_run(&cfg);
    log_line("exit from the menu (rc %d); %s", rc, log_ok() ? "log OK" : log_first_error());
    return rc;
}

int main(void) {
    /* log first, so even an early failure leaves a trace */
    log_start(DATA_ROOT "/log.txt", "bookworm-vita test build " BUILD_ID " (title " TITLE_ID ")");
    log_line("log: %s", log_status());

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);   /* analog: the left stick is used in the menu */
    SceCtrlData first;
    memset(&first, 0, sizeof first);
    sceCtrlPeekBufferPositive(0, &first, 1);
    if (first.buttons & SCE_CTRL_RTRIGGER) {         /* R held: texture memory probe (texprobe.c), then quit */
        log_line("R held at launch: texture memory probe");
        texprobe_run();
        log_line("texprobe: done");
        sceKernelExitProcess(0);
        return 0;
    }
    if (!(first.buttons & SCE_CTRL_LTRIGGER)) {      /* menu mode: SDL owns the display */
        run_menu();
        sceKernelExitProcess(0);
        return 0;
    }
    log_line("L held at launch: old test screen (software framebuffer)");

    if (display_init() != 0) { log_line("display init failed, exiting"); sceKernelExitProcess(0); return 0; }

    uint32_t *frame = (uint32_t *)malloc(FB_BYTES);
    if (!frame) { log_line("out of memory for the %d KB frame, exiting", FB_BYTES / 1024); sceKernelExitProcess(0); return 0; }
    Fb fb = {frame, SCREEN_W, SCREEN_H, SCREEN_W};

    static Viewer v;
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    img_clock = log_now;   /* per-image read/decode times */
    viewer_init(&v, DATA_ROOT, "IMAGE_DIALOG");
    SceUInt64 t1 = sceKernelGetProcessTimeWide();
    log_line("data source: %s", v.source);
    if (fs_pak_path())
        log_line("pak: %s, %d files, index %u KB in memory (mounted in %.3f s)", fs_pak_path(), fs_pak_files(),
                 (unsigned)(fs_pak_index_bytes() / 1024), (double)(t1 - t0) / 1e6);
    if (fs_overlay_path()) log_line("overlay: %s, %d files (served before the pak)", fs_overlay_path(), fs_overlay_files());
    else log_line("overlay: none (" DATA_ROOT "/overlay not found; JPEG 2000 images will not load)");
    if (v.have_manifest) {
        int images = 0;
        for (int i = 0; i < v.m.count; i++) images += v.m.res[i].type == RES_IMAGE;
        log_line("resources.xml: %d resources, %d images", v.m.count, images);
    } else {
        log_line("resources.xml / data: %s", v.m.err[0] ? v.m.err : "not loaded");
    }
    set_line(&v, LINE_VM, 0, "Triangle: run the script VM check (takes a while; screen freezes until done)", 0);
    show_memory(&v);

    const char *title = "bookworm-vita test  " BUILD_ID;
    const char *controls = "Left/Right: image   L/R: +-10   Triangle: VM check   Start: quit";
    unsigned prev = 0;
    int dirty = 1, vm_done = 0;
    for (;;) {
        SceCtrlData pad;
        memset(&pad, 0, sizeof pad);
        sceCtrlPeekBufferPositive(0, &pad, 1);
        unsigned pressed = pad.buttons & ~prev;
        prev = pad.buttons;
        if (pressed & SCE_CTRL_START) break;
        if (pressed & SCE_CTRL_RIGHT) { viewer_step(&v, 1); dirty = 1; }
        if (pressed & SCE_CTRL_LEFT) { viewer_step(&v, -1); dirty = 1; }
        if (pressed & SCE_CTRL_RTRIGGER) { viewer_step(&v, 10); dirty = 1; }
        if (pressed & SCE_CTRL_LTRIGGER) { viewer_step(&v, -10); dirty = 1; }
        if ((pressed & SCE_CTRL_TRIANGLE) && !vm_done) {
            vm_done = 1;
            set_line(&v, LINE_VM, FB_RGB(255, 220, 90), "VM check running...", 0);
            show_log_status(&v);
            viewer_draw(&v, &fb, title, controls);
            display_show(frame);
            run_vm_check(&v);
            dirty = 1;
        }
        if (dirty) {
            if (v.have_manifest) log_image(&v);
            show_log_status(&v);
            viewer_draw(&v, &fb, title, controls);
            display_show(frame);
            dirty = 0;
        } else {
            sceDisplayWaitVblankStart();
        }
    }
    log_line("exit (Start pressed); %s", log_ok() ? "log OK" : log_first_error());
    viewer_free(&v);
    free(frame);
    sceKernelExitProcess(0);
    return 0;
}
