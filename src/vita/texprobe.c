/* texprobe.c - Vita only. Hold R at launch. Measures how much texture memory SDL2's GXM renderer really hands out.
 * SDL (src/render/vitagxm/SDL_render_vita_gxm_memory.c, SDL2 branch) takes ALL free CDRAM as one texture pool when the first
 * texture is created, and falls back to separate main-memory blocks (logging "CDRAM texture allocation failed") when the pool is
 * full. This creates 4 MB textures (1024x1024 ABGR, exact size) until SDL_CreateTexture fails (or MAX_TEX), logs the count and total and
 * where the CDRAM pool ran out, frees them, then a second pass logs the time of each creation and of one 4 MB upload.
 * docs/vita.md has the analysis; the numbers come from the owner's log. */
#include <SDL.h>
#include <psp2/kernel/sysmem.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/kernel/processmgr.h>
#include "applog.h"
#include "texprobe.h"

static int g_fallback_warnings;

static void log_hook(void *ud, int category, SDL_LogPriority pr, const char *msg) {
    (void)ud; (void)category; (void)pr;
    if (strstr(msg, "CDRAM texture allocation failed")) g_fallback_warnings++;
    log_line("SDL: %.150s", msg);
}

static int free_kb(int cdram) {
    SceKernelFreeMemorySizeInfo fm;
    memset(&fm, 0, sizeof fm);
    fm.size = sizeof fm;
    if (sceKernelGetFreeMemorySize(&fm) < 0) return -1;
    return (cdram ? fm.size_cdram : fm.size_user) / 1024;
}

int texprobe_run(void) {
    enum { MAX_TEX = 100 };               /* 400 MB: far more than the Vita has, so a failure ends pass 1 first */
    static SDL_Texture *tex[MAX_TEX];
    int n = 0, first_fallback = -1;
    SDL_LogSetOutputFunction(log_hook, NULL);
    log_line("texprobe: free before SDL: cdram %d KB, user %d KB", free_kb(1), free_kb(0));
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { log_line("texprobe: SDL_Init: %s", SDL_GetError()); return -1; }
    SDL_Window *win = SDL_CreateWindow("probe", 0, 0, 960, 544, SDL_WINDOW_SHOWN);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!ren) { log_line("texprobe: renderer: %s", SDL_GetError()); return -1; }
    log_line("texprobe: renderer up: free cdram %d KB, user %d KB (the display buffers are already taken)", free_kb(1), free_kb(0));
    /* pass 1: how many fit */
    while (n < MAX_TEX) {
        tex[n] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, 1024, 1024);
        if (!tex[n]) { log_line("texprobe: SDL_CreateTexture #%d failed: %s", n + 1, SDL_GetError()); break; }
        n++;
        if (n == 1) log_line("texprobe: first texture made: free cdram %d KB (SDL's pool now holds all of it)", free_kb(1));
        if (g_fallback_warnings && first_fallback < 0) { first_fallback = n; log_line("texprobe: texture #%d fell back to main memory; free user %d KB", n, free_kb(0)); }
        if (n % 8 == 0) log_line("texprobe: %d textures (%d MB), free user %d KB", n, n * 4, free_kb(0));
    }
    int in_pool = first_fallback >= 0 ? first_fallback - 1 : n;
    log_line("texprobe: PASS1 RESULT %d x 4 MB = %d MB created in total; %d MB (%d textures) in SDL's CDRAM pool (%s); free user %d KB",
             n, n * 4, in_pool * 4, in_pool, first_fallback >= 0 ? "pool full, SDL fell back" : "pool never filled", free_kb(0));
    unsigned long long t0 = sceKernelGetProcessTimeWide();
    for (int i = 0; i < n; i++) SDL_DestroyTexture(tex[i]);
    log_line("texprobe: freed %d textures in %lu us; free user %d KB", n, (unsigned long)(sceKernelGetProcessTimeWide() - t0), free_kb(0));
    /* pass 2: time of each creation (and one 4 MB upload), same count as pass 1 */
    unsigned char *px = (unsigned char *)calloc(1, 4u << 20);
    int m = 0;
    g_fallback_warnings = 0;
    unsigned long total_c = 0, total_u = 0, worst_c = 0, worst_u = 0;
    for (; m < n; m++) {
        t0 = sceKernelGetProcessTimeWide();
        tex[m] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, 1024, 1024);
        unsigned long tc = (unsigned long)(sceKernelGetProcessTimeWide() - t0), tu = 0;
        if (!tex[m]) { log_line("texprobe: pass 2 #%d failed: %s", m + 1, SDL_GetError()); break; }
        if (px) { t0 = sceKernelGetProcessTimeWide(); SDL_UpdateTexture(tex[m], NULL, px, 1024 * 4); tu = (unsigned long)(sceKernelGetProcessTimeWide() - t0); }
        total_c += tc; total_u += tu; if (tc > worst_c) worst_c = tc; if (tu > worst_u) worst_u = tu;
        log_line("texprobe: pass 2 #%d create %lu us, upload %lu us%s", m + 1, tc, tu, g_fallback_warnings ? " (fallback seen so far)" : "");
    }
    log_line("texprobe: PASS2 RESULT %d textures: create avg %lu us worst %lu us; upload avg %lu us worst %lu us",
             m, m ? total_c / (unsigned long)m : 0, worst_c, m ? total_u / (unsigned long)m : 0, worst_u);
    free(px);
    for (int i = 0; i < m; i++) SDL_DestroyTexture(tex[i]);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
