/* main.c - Vita test build: a framebuffer screen that shows images from resources.xml and can run the
 * script VM check (tests/vmtest.c, every script's main chunk) on the device.
 *
 * No libraries beyond VitaSDK's own stubs: the screen is drawn in software (swfb.c) and handed to SceDisplay.
 * Game data is read from DATA_ROOT/main.pak (the game's own pak, read in place), or from the extracted files
 * in DATA_ROOT if there is no pak. Nothing from the pak is in the VPK. Output (stdout/stderr, including the VM check) goes to DATA_ROOT/log.txt.
 *
 * Controls: Left/Right previous/next image, L/R jump 10, Triangle run the VM check (once), Start quit.
 */
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "swfb.h"
#include "fs.h"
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

int vmtest_main(int argc, char **argv);   /* tests/vmtest.c, compiled with -Dmain=vmtest_main */

static void *g_fb[2];
static int g_cur;

static int display_init(void) {
    for (int i = 0; i < 2; i++) {
        SceUID uid = sceKernelAllocMemBlock("bookworm_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, FB_BLOCK, NULL);
        if (uid < 0) { printf("sceKernelAllocMemBlock(fb%d) = 0x%08X\n", i, (unsigned)uid); return -1; }
        if (sceKernelGetMemBlockBase(uid, &g_fb[i]) < 0) return -1;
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
    if (r < 0) printf("sceDisplaySetFrameBuf = 0x%08X\n", (unsigned)r);
    sceDisplayWaitVblankStart();
    g_cur = back;
}

static void set_line(Viewer *v, int i, uint32_t color, const char *text) {
    snprintf(v->line[i], sizeof v->line[i], "%s", text);
    v->line_color[i] = color;
    printf("%s\n", text);
}

static void show_memory(Viewer *v) {
    struct mallinfo mi = mallinfo();
    char buf[128];
    snprintf(buf, sizeof buf, "malloc: %d KB in use, %d KB arena", mi.uordblks / 1024, mi.arena / 1024);
    set_line(v, 1, 0, buf);
}

static void run_vm_check(Viewer *v) {
    /* with main.pak the script list comes from the pak index ("-"); with loose files from filelist.txt */
    char *argv[] = {"vmtest", DATA_ROOT, fs_pak_path() ? "-" : DATA_ROOT "/filelist.txt", NULL};
    if (!fs_pak_path()) {
        FILE *f = fopen(argv[2], "r");
        if (!f) { set_line(v, 0, FB_RGB(255, 90, 90), "VM check: no main.pak and no " DATA_ROOT "/filelist.txt"); return; }
        fclose(f);
    }
    printf("--- VM check ---\n");
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    int rc = vmtest_main(3, argv);
    SceUInt64 t1 = sceKernelGetProcessTimeWide();
    fs_mount(DATA_ROOT, NULL, 0);   /* vmtest_main mounted it again; reset to a clean state for the viewer */
    char buf[128];
    snprintf(buf, sizeof buf, "VM check: %s in %.1f s (details in log.txt)", rc == 0 ? "all scripts loaded and ran" : "FAILED",
             (double)(t1 - t0) / 1e6);
    set_line(v, 0, rc == 0 ? FB_RGB(120, 230, 120) : FB_RGB(255, 90, 90), buf);
    show_memory(v);
}

int main(void) {
    /* log first, so even an early failure leaves a trace */
    if (freopen(DATA_ROOT "/log.txt", "w", stdout)) {
        setvbuf(stdout, NULL, _IONBF, 0);
        if (freopen(DATA_ROOT "/log.txt", "a", stderr)) setvbuf(stderr, NULL, _IONBF, 0);
    }
    printf("bookworm-vita test build " BUILD_ID "\n");

    if (display_init() != 0) { sceKernelExitProcess(0); return 0; }
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);

    uint32_t *frame = (uint32_t *)malloc(FB_BYTES);
    if (!frame) { printf("out of memory for frame\n"); sceKernelExitProcess(0); return 0; }
    Fb fb = {frame, SCREEN_W, SCREEN_H, SCREEN_W};

    static Viewer v;
    viewer_init(&v, DATA_ROOT, "IMAGE_DIALOG");
    if (!v.have_manifest) printf("resources.xml: %s\n", v.m.err);
    set_line(&v, 0, 0, "Triangle: run the script VM check (takes a while; screen freezes until done)");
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
            set_line(&v, 0, FB_RGB(255, 220, 90), "VM check running...");
            viewer_draw(&v, &fb, title, controls);
            display_show(frame);
            run_vm_check(&v);
            dirty = 1;
        }
        if (dirty) {
            if (v.have_manifest) printf("show %s: %s\n", v.m.res[v.idx].id, v.have_img ? "ok" : v.img_msg);
            viewer_draw(&v, &fb, title, controls);
            display_show(frame);
            dirty = 0;
        } else {
            sceDisplayWaitVblankStart();
        }
    }
    printf("exit\n");
    viewer_free(&v);
    free(frame);
    sceKernelExitProcess(0);
    return 0;
}
