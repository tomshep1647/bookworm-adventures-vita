/* audiotest.c - the mixer (src/audio/audio.c) on the owner's data: an effect from the pak decodes and plays (non-silent output, then silence when it ends),
 * pitch shifts change its length, a looped voice keeps going, a fade ends it; a song from the overlay (music/subsong_NN.ogg, make overlay) streams,
 * a second song crossfades over it, a queued song starts after a non-looping one. No audio device: audio_mix is called directly. Skipped without data. */
#include "audio.h"
#include "fs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, passes;
static void check(int ok, const char *what) { if (ok) passes++; else { fails++; printf("FAIL audiotest: %s\n", what); } }
static double rms(int frames) {
    int16_t *b = (int16_t *)malloc((size_t)frames * 4); double s = 0;
    audio_mix(b, frames);
    for (int i = 0; i < 2 * frames; i++) s += (double)b[i] * b[i];
    free(b);
    return sqrt(s / (2.0 * frames));
}
static int frames_until_silent(int max) {      /* 441-frame blocks until a block is silent */
    for (int k = 0; k < max; k++) if (rms(441) < 1) return k;
    return -1;
}

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : "input/main.pak";
    char err[200];
    if (fs_mount(data, err, sizeof err) != 0) { printf("audiotest: skipped (%s)\n", err); return 0; }
    fs_set_overlay("build/overlay");
    audio_init(44100, fs_read, NULL, NULL);
    audio_sample_path(1, "sounds/click1");          /* 0.26 s, 32 kHz mono OGG */
    audio_sample_path(2, "sounds/nope_not_there");
    audio_sample_path(3, "sounds/Arrow_Shot_01");     /* T35: left for the prefetch */
    audio_sample_path(4, "SOUNDS/arrow_shot_01");     /* T35: the same file under another id (case differs): shares 3's decode */
    check(audio_play(2, 1, 0, 0, 0) < 0, "a missing file does not play");
    check(audio_play(1, 1, 0, 0, 0) >= 0, "click1 plays");
    check(rms(441) > 100, "click1 is heard");
    int n0 = frames_until_silent(200);
    check(n0 > 0 && n0 < 60, "click1 ends after ~0.26 s");
    audio_play(1, 1, 0, 12, 0);                      /* an octave up: half as long */
    int n1 = frames_until_silent(200);
    check(n1 > 0 && n1 <= n0 / 2 + 2, "an octave up plays in about half the time");
    audio_play(1, 1, 0, 0, 1);                       /* looped */
    rms(44100);
    check(audio_is_playing(1) && rms(441) > 1, "a looped voice keeps playing");
    audio_fade_out(1, 2.0);                          /* gone in 0.5 s */
    rms(44100);
    check(!audio_is_playing(1), "a fade ends the voice");
    audio_play_delayed(1, 0.5, 0);
    audio_tick(0.3); check(!audio_is_playing(1), "a delayed sound waits");
    audio_tick(0.3); check(audio_is_playing(1), "and then plays");
    audio_stop(1);
    AudioStats st = audio_stats();
    check(st.decoded >= 1 && st.decode_fail >= 1, "stats count decodes and failures");
    /* T35: the prefetch decodes what nobody has claimed (Arrow_Shot_01 here; click1 and the missing one are settled), then reports nothing left; a play
     * after it decodes nothing on the game thread */
    unsigned long sync0 = st.sync_decodes;
    int steps = 0; while (audio_prefetch_step()) steps++;
    check(steps == 1 && !audio_prefetch_step(), "the prefetch decodes the one effect left, then stops");
    check(audio_play(3, 1, 0, 0, 0) >= 0 && audio_stats().sync_decodes == sync0, "a prefetched effect plays without decoding on the game thread");
    audio_stop(3);
    unsigned long dec0 = audio_stats().decoded;
    check(audio_play(4, 1, 0, 0, 0) >= 0 && audio_stats().decoded == dec0 && audio_stats().sync_decodes == sync0, "an id with the same file shares its decode");
    audio_stop(4);

    if (!fs_exists("music/subsong_00.ogg")) { printf("audiotest: music skipped (no overlay music: make overlay)\n"); }
    else {
        audio_music_play("music/subsong_01.ogg", 0, 1);
        rms(44100 / 2);
        check(rms(4410) > 100, "a song streams");
        check(strstr(audio_music_current(), "subsong_01") != NULL, "the current song is known");
        audio_music_play("music/subsong_02.ogg", 0.5, 1);   /* crossfade */
        rms(44100);
        check(strstr(audio_music_current(), "subsong_02") != NULL && rms(4410) > 100, "a second song crossfades in");
        audio_music_play("music/subsong_04.ogg", 0, 0);     /* the 2.5 s jingle, then the queued song */
        audio_music_queue("music/subsong_01.ogg", 0, 1);
        for (int k = 0; k < 40; k++) { rms(4410); audio_tick(0.1); }   /* 4 s */
        check(strstr(audio_music_current(), "subsong_01") != NULL, "the queued song follows the jingle");
        audio_music_stop(0.2);
        rms(44100);
        check(audio_music_current()[0] == 0 && rms(4410) < 1, "stop fades the music out");
    }
    audio_shutdown();
    printf("audiotest: %d passed, %d failed\n", passes, fails);
    return fails != 0;
}
