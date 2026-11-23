/* audio_sdl.c - the mixer (audio.c) on an SDL2 audio device: 44.1 kHz stereo, 16-bit, the device's callback calls audio_mix, the control calls take SDL's
 * device lock. Used by the PC game and the Vita app (SDL2 for the Vita drives SceAudio). */
#include "audio.h"
#include "audio_sdl.h"
#include <SDL.h>
#include <string.h>

static SDL_AudioDeviceID g_dev;
static SDL_Thread *g_pf; static SDL_atomic_t g_pf_stop; static SDL_mutex *g_rd;
static void rd_lock(void) { SDL_LockMutex(g_rd); }
static void rd_unlock(void) { SDL_UnlockMutex(g_rd); }
static int pf_run(void *u) {                       /* T35: every sound effect decoded in the background, a little at a time */
    (void)u;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    while (!SDL_AtomicGet(&g_pf_stop) && audio_prefetch_step()) SDL_Delay(1);   /* the game thread logs audio_stats (not thread-safe to log here) */
    return 0;
}
int audio_sdl_prefetch(void (*set_read_lock)(void (*)(void), void (*)(void))) {
    if (!g_dev || g_pf) return -1;
    if (!(g_rd = SDL_CreateMutex())) return -1;
    if (set_read_lock) set_read_lock(rd_lock, rd_unlock);
    SDL_AtomicSet(&g_pf_stop, 0);
    g_pf = SDL_CreateThread(pf_run, "audio-prefetch", NULL);
    return g_pf ? 0 : -1;
}
static void cb(void *u, Uint8 *stream, int len) { (void)u; audio_mix((int16_t *)stream, len / 4); }
static void lock(void) { if (g_dev) SDL_LockAudioDevice(g_dev); }
static void unlock(void) { if (g_dev) SDL_UnlockAudioDevice(g_dev); }

int audio_sdl_open(AudioReadFn read, char *info, int infosz) {
    if (info && infosz) info[0] = 0;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { if (info) snprintf(info, (size_t)infosz, "SDL audio: %s", SDL_GetError()); return -1; }
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = cb;
    audio_init(44100, read, lock, unlock);           /* before the device starts calling back */
    g_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!g_dev) { if (info) snprintf(info, (size_t)infosz, "SDL_OpenAudioDevice: %s", SDL_GetError()); return -1; }
    if (have.freq != want.freq || have.format != want.format || have.channels != 2) {
        SDL_CloseAudioDevice(g_dev); g_dev = 0;
        if (info) snprintf(info, (size_t)infosz, "audio device offers %d Hz, format 0x%x, %d channel(s): not supported", have.freq, have.format, have.channels);
        return -1;
    }
    SDL_PauseAudioDevice(g_dev, 0);
    if (info) snprintf(info, (size_t)infosz, "audio: %d Hz stereo, %d-frame buffer (%s)", have.freq, have.samples, SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    return 0;
}
void audio_sdl_close(void) {
    if (!g_dev) return;
    if (g_pf) { SDL_AtomicSet(&g_pf_stop, 1); SDL_WaitThread(g_pf, NULL); g_pf = NULL; }   /* before the samples are freed */
    SDL_PauseAudioDevice(g_dev, 1);
    audio_shutdown();
    SDL_CloseAudioDevice(g_dev); g_dev = 0;
}
