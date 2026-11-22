/* audio_sdl.c - the mixer (audio.c) on an SDL2 audio device: 44.1 kHz stereo, 16-bit, the device's callback calls audio_mix, the control calls take SDL's
 * device lock. Used by the PC game and the Vita app (SDL2 for the Vita drives SceAudio). */
#include "audio.h"
#include "audio_sdl.h"
#include <SDL.h>
#include <string.h>

static SDL_AudioDeviceID g_dev;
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
    SDL_PauseAudioDevice(g_dev, 1);
    audio_shutdown();
    SDL_CloseAudioDevice(g_dev); g_dev = 0;
}
