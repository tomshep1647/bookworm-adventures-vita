/* audio_sdl.h - the mixer on an SDL2 audio device (PC game, Vita app) */
#ifndef AUDIO_SDL_H
#define AUDIO_SDL_H
#include "audio.h"
int audio_sdl_open(AudioReadFn read, char *info, int infosz);   /* 0 = playing; info: a line for the log */
void audio_sdl_close(void);
/* T35: a low-priority thread decodes every sound effect ahead of use. set_read_lock: the host's way to make its read function take a lock (fs_set_lock),
 * since the thread reads files while the game does. After audio_sdl_open and after every effect's path is registered. */
int audio_sdl_prefetch(void (*set_read_lock)(void (*)(void), void (*)(void)));
#endif
