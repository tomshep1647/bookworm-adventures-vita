/* vplayer.h - a video for the cutscenes (T47). The Vita: SceAvPlayer (hardware H.264) into an NV12 texture (vplayer_vita.c); PC builds: none (vplayer_none.c,
 * vplayer_open returns NULL and the app skips the film). */
#ifndef VPLAYER_H
#define VPLAYER_H
#include "gfx.h"
typedef struct VPlayer VPlayer;
VPlayer *vplayer_open(const char *path, char *err, int errsz);
/* 1 while playing (*tex: the latest frame, or NULL before the first), 0 once the film is over */
int vplayer_frame(VPlayer *v, GfxTexture **tex, int *w, int *h);
double vplayer_time(VPlayer *v);
void vplayer_seek(VPlayer *v, double sec);
void vplayer_close(VPlayer *v);
#endif
