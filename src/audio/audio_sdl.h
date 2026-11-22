/* audio_sdl.h - the mixer on an SDL2 audio device (PC game, Vita app) */
#ifndef AUDIO_SDL_H
#define AUDIO_SDL_H
#include "audio.h"
int audio_sdl_open(AudioReadFn read, char *info, int infosz);   /* 0 = playing; info: a line for the log */
void audio_sdl_close(void);
#endif
