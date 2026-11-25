/* vplayer_vita.c - the cutscenes' videos through SceAvPlayer (T47): the hardware H.264 decoder writes NV12 frames into frame buffers in CDRAM (allocateTexture),
 * which are copied into an SDL NV12 streaming texture (gfx_video_update) when a new one arrives. No sound track (the films have none).
 * Allocation: generic data with memalign; frames in physically contiguous main memory (1 MB blocks): CDRAM is all taken by the GPU here (the app's memory line
 * reads "cdram 0 KB"), and with CDRAM frames the player stopped at once (seen on the Vita). */
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <psp2/avplayer.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/sysmodule.h>
#include "vplayer.h"
#include "applog.h"

struct VPlayer { SceAvPlayerHandle h; GfxTexture *tex; int w, h2; uint64_t last_ts; int got, active, polls; };
static void *av_alloc(void *p, uint32_t align, uint32_t size) { (void)p; return memalign(align < 16 ? 16 : align, size); }
static void av_free(void *p, void *ptr) { (void)p; free(ptr); }
static void *av_alloc_frame(void *p, uint32_t align, uint32_t size) {
    (void)p; (void)align;
    size = (size + 0xFFFFF) & ~0xFFFFFu;
    SceUID b = sceKernelAllocMemBlock("cutscene frame", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, size, NULL);
    if (b < 0) { log_line("cutscene: a %u KB frame buffer could not be allocated (0x%X)", (unsigned)(size / 1024), (unsigned)b); return NULL; }
    void *base = NULL; sceKernelGetMemBlockBase(b, &base);
    return base;
}
static void av_free_frame(void *p, void *ptr) { (void)p; SceUID b = sceKernelFindMemBlockByAddr(ptr, 0); if (b >= 0) sceKernelFreeMemBlock(b); }

VPlayer *vplayer_open(const char *path, char *err, int errsz) {
    static int loaded;
    if (!loaded) { int r = sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER); if (r < 0) { snprintf(err, (size_t)errsz, "AvPlayer module: 0x%X", (unsigned)r); return NULL; } loaded = 1; }
    FILE *f = fopen(path, "rb"); if (!f) { snprintf(err, (size_t)errsz, "no %s", path); return NULL; } fclose(f);
    SceAvPlayerInitData d; memset(&d, 0, sizeof d);
    d.memoryReplacement.allocate = av_alloc; d.memoryReplacement.deallocate = av_free;
    d.memoryReplacement.allocateTexture = av_alloc_frame; d.memoryReplacement.deallocateTexture = av_free_frame;
    d.basePriority = 0xA0; d.numOutputVideoFrameBuffers = 2; d.autoStart = SCE_TRUE; d.debugLevel = 0;
    SceAvPlayerHandle h = sceAvPlayerInit(&d);
    if (h == 0) { snprintf(err, (size_t)errsz, "sceAvPlayerInit failed"); return NULL; }     /* the handle is a pointer (0x8591E180 seen): only 0 fails */
    int r = sceAvPlayerAddSource(h, path);
    if (r < 0) { sceAvPlayerClose(h); snprintf(err, (size_t)errsz, "sceAvPlayerAddSource: 0x%X", (unsigned)r); return NULL; }
    VPlayer *v = calloc(1, sizeof *v); if (!v) { sceAvPlayerClose(h); snprintf(err, (size_t)errsz, "out of memory"); return NULL; }
    v->h = h;
    return v;
}
int vplayer_frame(VPlayer *v, GfxTexture **tex, int *w, int *h) {
    if (!sceAvPlayerIsActive(v->h)) {      /* not active yet right after AddSource (seen on the Vita: over after 0.0 s): wait up to ~5 s for the start */
        *tex = v->tex; *w = v->w; *h = v->h2;
        if (v->active || ++v->polls > 300) { log_line("cutscene: the player is %s (after %d polls)", v->active ? "done" : "not starting", v->polls); return 0; }
        return 1;
    }
    if (!v->active) log_line("cutscene: the player started after %d polls", v->polls);
    v->active = 1;
    SceAvPlayerFrameInfo fi; memset(&fi, 0, sizeof fi);
    if (sceAvPlayerGetVideoData(v->h, &fi) && fi.pData && (!v->got || fi.timeStamp != v->last_ts)) {
        int fw = (int)fi.details.video.width, fh = (int)fi.details.video.height;
        if (!v->tex || fw != v->w || fh != v->h2) { if (v->tex) gfx_texture_destroy(v->tex); v->tex = gfx_video_texture(fw, fh); v->w = fw; v->h2 = fh; }
        if (v->tex) gfx_video_update(v->tex, fi.pData, fw, fi.pData + (size_t)fw * fh, fw);
        v->last_ts = fi.timeStamp; v->got = 1;
    }
    *tex = v->tex; *w = v->w; *h = v->h2;
    return 1;
}
double vplayer_time(VPlayer *v) { return (double)sceAvPlayerCurrentTime(v->h) / 1000.0; }
void vplayer_seek(VPlayer *v, double sec) { sceAvPlayerJumpToTime(v->h, (uint64_t)(sec * 1000)); }
void vplayer_close(VPlayer *v) { if (!v) return; sceAvPlayerStop(v->h); sceAvPlayerClose(v->h); if (v->tex) gfx_texture_destroy(v->tex); free(v); }
