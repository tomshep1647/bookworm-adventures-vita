/* audio.h - the game's sound: a software mixer (portable C99) for the sound effects (OGG Vorbis or WAV from the pak, decoded with stb_vorbis on first use and
 * cached) and the music (OGG files streamed; the game's tracker module is rendered to one OGG per subsong by tools/music_render.sh). The host opens an
 * audio device and calls audio_mix from its audio callback; control calls come from the game thread and are serialised with the lock the host gives.
 * What the exe did (SexyApp + FMOD) and how its calls map here: docs/audio.md. */
#ifndef AUDIO_H
#define AUDIO_H
#include <stddef.h>
#include <stdint.h>

typedef unsigned char *(*AudioReadFn)(const char *path, size_t *len);   /* malloc'd file bytes or NULL (the host's fs_read) */

int audio_init(int out_rate, AudioReadFn read, void (*lock)(void), void (*unlock)(void));
void audio_shutdown(void);
void audio_mix(int16_t *out, int frames);            /* stereo interleaved; the audio thread */
void audio_tick(double dt);                           /* the game thread, every frame: delayed and chained sounds, fades */

/* sound effects: id = the host's sound number (a resource index); path without extension ("sounds/click1"): .ogg then .wav */
void audio_sample_path(int id, const char *path);
int audio_play(int id, double volume, double pan, double semitones, int loop);   /* -1 if it cannot play */
void audio_play_delayed(int id, double delay_s, double semitones);
void audio_play_chained(int first, int then, double gap_s, double semitones);
void audio_stop(int id);
void audio_fade_out(int id, double per_second);       /* volume falls by this much per second, then the voice stops */
void audio_set_sample_volume(int id, double volume);
int audio_is_playing(int id);
/* T35: decode every effect ahead of use, from a second thread (audio_sdl_prefetch starts one): returns 1 after decoding one, 0 when none is left.
 * audio_play on an effect that thread is decoding queues the play (audio_tick starts it once decoded) and returns MAXV-like >= 0. */
int audio_prefetch_step(void);

/* music: one song at a time, crossfaded; path of an OGG file */
void audio_music_play(const char *path, double fade_s, int loop);
void audio_music_queue(const char *path, double fade_s, int loop);   /* starts when the current (non-looping) song ends */
void audio_music_stop(double fade_s);
const char *audio_music_current(void);

void audio_set_volumes(double sfx, double music);
typedef struct { unsigned long plays, decoded, decode_fail, mixed_frames; double decode_ms; int voices, cache_kb;
                 unsigned long sync_decodes, deferred, deferred_dropped; } AudioStats;   /* T35: decodes on the game thread; plays that waited for the prefetch */
AudioStats audio_stats(void);
#endif
