/* vplayer_none.c - no video on PC builds (the cutscenes are skipped there; make game, the test app) */
#include <stdio.h>
#include "vplayer.h"
VPlayer *vplayer_open(const char *path, char *err, int errsz) { snprintf(err, (size_t)errsz, "no video player in this build (%s)", path); return NULL; }
int vplayer_frame(VPlayer *v, GfxTexture **tex, int *w, int *h) { (void)v; (void)w; (void)h; *tex = NULL; return 0; }
double vplayer_time(VPlayer *v) { (void)v; return 0; }
void vplayer_seek(VPlayer *v, double sec) { (void)v; (void)sec; }
void vplayer_close(VPlayer *v) { (void)v; }
