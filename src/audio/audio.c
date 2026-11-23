/* audio.c - the software mixer (see audio.h). Portable C99; the only dependency is stb_vorbis (third_party/stb, public domain).
 * Sound effects: decoded whole ahead of use by a prefetch thread (T35; on first use if it has not got there), one copy per file, kept for the run (11.7 MB) (the 156 OGG effects are 2.5 MB compressed). Voices are mixed with linear
 * resampling, a pan and a volume; pitch in semitones (SexyApp's AdjustPitch). Music: OGG streamed from memory, two slots so a new song crossfades over
 * the old one. The lock the host gives (SDL_LockAudioDevice) is held by every control call and by audio_mix. */
#include "audio.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

typedef struct { char *path; int state; int ch, rate; long frames; int16_t *pcm; int owner; } Sample;   /* owner: the id that decodes this path (T35) */   /* state 0 not loaded, 1 ok, -1 failed, 2 being decoded (T35) */
typedef struct { int active, id, loop; const Sample *s; double pos, step; float vol, fade; float pl, pr; } Voice;   /* fade: volume lost per output frame */
typedef struct { int active, loop; unsigned char *data; stb_vorbis *v; int ch, rate; char path[160];
                 float vol, target, rate_pf;          /* volume, where it goes, change per output frame */
                 int16_t buf[2 * 2048]; int nbuf; double pos; int eof; } Music;
typedef struct { int id, then; double t, semis; int waiting_on; float vol, pan; int loop, decoding; } Pending;   /* waiting_on: play `then` after `id` stops
                                                       (chained); decoding: wait until the prefetch thread has decoded `id`, then play it (T35) */

#define MAXV 24
#define MAXP 32
static Sample *g_s; static int g_ns;
static Voice g_v[MAXV];
static Music g_m[2];
static char g_q_path[160]; static double g_q_fade; static int g_q_loop, g_q_on;
static Pending g_p[MAXP]; static int g_np;
static int g_rate = 44100;
static AudioReadFn g_read;
static void (*g_lock)(void), (*g_unlock)(void);
static float g_vol_sfx = 1.0f, g_vol_music = 0.7f;
static AudioStats g_st;
static void lk(void) { if (g_lock) g_lock(); }
static void ulk(void) { if (g_unlock) g_unlock(); }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

int audio_init(int out_rate, AudioReadFn read, void (*lock)(void), void (*unlock)(void)) {
    g_rate = out_rate > 0 ? out_rate : 44100; g_read = read; g_lock = lock; g_unlock = unlock;
    memset(g_v, 0, sizeof g_v); memset(g_m, 0, sizeof g_m); g_np = 0; g_q_on = 0;
    return 0;
}
static void music_free(Music *m) { if (m->v) stb_vorbis_close(m->v); free(m->data); memset(m, 0, sizeof *m); }
void audio_shutdown(void) {
    lk();
    memset(g_v, 0, sizeof g_v);
    for (int i = 0; i < 2; i++) music_free(&g_m[i]);
    ulk();
    for (int i = 0; i < g_ns; i++) { free(g_s[i].path); free(g_s[i].pcm); }
    free(g_s); g_s = NULL; g_ns = 0;
}

void audio_sample_path(int id, const char *path) {
    if (id < 0 || !path) return;
    if (id >= g_ns) {
        int n = id + 64; Sample *ns = (Sample *)realloc(g_s, (size_t)n * sizeof *ns);
        if (!ns) return;
        memset(ns + g_ns, 0, (size_t)(n - g_ns) * sizeof *ns); g_s = ns; g_ns = n;
    }
    if (g_s[id].path) return;
    size_t l = strlen(path) + 1; g_s[id].path = (char *)malloc(l); if (g_s[id].path) memcpy(g_s[id].path, path, l);
    /* T35: the game has ~500 SOUND_ ids over ~160 files: ids with the same file share one decoded copy (the first id with it decodes; on the Vita,
     * decoding per id filled the 128 MB heap). Paths compared without case (the game's paths are Windows paths). */
    g_s[id].owner = id;
    for (int i = 0; i < g_ns; i++) {
        if (i == id || !g_s[i].path || g_s[i].owner != i) continue;
        const char *a = g_s[i].path, *b = path;
        while (*a && *b && (*a | 0x20) == (*b | 0x20)) { a++; b++; }
        if (!*a && !*b) { g_s[id].owner = i; break; }
    }
}

/* RIFF WAVE, PCM 8 or 16 bit */
static int wav_decode(const unsigned char *d, size_t n, int *ch, int *rate, long *frames, int16_t **pcm) {
    if (n < 44 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return -1;
    int fmt_ch = 0, fmt_rate = 0, bits = 0; size_t o = 12;
    while (o + 8 <= n) {
        size_t sz = (size_t)d[o + 4] | (size_t)d[o + 5] << 8 | (size_t)d[o + 6] << 16 | (size_t)d[o + 7] << 24;
        const unsigned char *c = d + o + 8;
        if (!memcmp(d + o, "fmt ", 4) && sz >= 16) { fmt_ch = c[2] | c[3] << 8; fmt_rate = c[4] | c[5] << 8 | c[6] << 16 | c[7] << 24; bits = c[14] | c[15] << 8; }
        else if (!memcmp(d + o, "data", 4) && fmt_ch > 0 && (bits == 8 || bits == 16)) {
            if (sz > n - o - 8) sz = n - o - 8;
            long fr = (long)(sz / (size_t)(fmt_ch * bits / 8));
            int16_t *p = (int16_t *)malloc((size_t)fr * (size_t)fmt_ch * sizeof(int16_t));
            if (!p) return -1;
            for (long i = 0; i < fr * fmt_ch; i++) p[i] = bits == 16 ? (int16_t)(c[2 * i] | c[2 * i + 1] << 8) : (int16_t)((c[i] - 128) << 8);
            *ch = fmt_ch; *rate = fmt_rate; *frames = fr; *pcm = p;
            return 0;
        }
        o += 8 + sz + (sz & 1);
    }
    return -1;
}
/* T35: decoding moved off the game thread. A sample is claimed (state 0 -> 2) under the lock by whoever decodes it: the prefetch thread
 * (audio_prefetch_step, all effects in the background from start-up) or the game thread on a play before the prefetch got there. The decode itself runs
 * outside the lock (it reads through the host's read function: fs_read takes its own lock, fs_set_lock). The array g_s is never resized after the
 * prefetch starts (every path is registered at eng_init, before the audio device opens). */
#define SAMPLE_BUSY ((const Sample *)&g_st)              /* the other thread is decoding it */
static void sample_decode(Sample *s) {
    double t0 = now_ms();
    static const char *const ext[] = {".ogg", ".wav", ""};
    unsigned char *d = NULL; size_t n = 0;
    for (int e = 0; e < 3 && !d; e++) { char p[300]; snprintf(p, sizeof p, "%s%s", s->path, ext[e]); d = g_read ? g_read(p, &n) : NULL; }
    int ch = 0, rate = 0; long frames = 0; int16_t *pcm = NULL;
    if (d && n >= 4 && !memcmp(d, "OggS", 4)) {
        short *out = NULL; int fr = stb_vorbis_decode_memory(d, (int)n, &ch, &rate, &out);
        if (fr > 0 && out) {                              /* T35: stb_vorbis grows its buffer by doubling: trim it to the samples (up to half was slack) */
            frames = fr; pcm = out;
            int16_t *t = (int16_t *)realloc(out, (size_t)fr * (size_t)ch * sizeof *out); if (t) pcm = t;
        } else free(out);
    } else if (d) wav_decode(d, n, &ch, &rate, &frames, &pcm);
    free(d);
    int ok = pcm && ch >= 1 && ch <= 2 && rate > 0;
    if (!ok) { free(pcm); pcm = NULL; }
    double ms = now_ms() - t0;
    lk();
    if (ok) { s->ch = ch; s->rate = rate; s->frames = frames; s->pcm = pcm; s->state = 1;
              g_st.decoded++; g_st.decode_ms += ms; g_st.cache_kb += (int)((size_t)frames * (size_t)ch * 2 / 1024); }
    else { s->state = -1; g_st.decode_fail++; }
    ulk();
}
static const Sample *sample_get(int id) {               /* the game thread: the sample, NULL if it cannot play, SAMPLE_BUSY if the other thread decodes it */
    if (id < 0 || id >= g_ns || !g_s[id].path) return NULL;
    Sample *s = &g_s[g_s[id].owner];
    lk(); int st = s->state; if (st == 0) s->state = 2; ulk();
    if (st == 1) return s;
    if (st == 2) return SAMPLE_BUSY;
    if (st < 0) return NULL;
    sample_decode(s); g_st.sync_decodes++;
    return s->state == 1 ? s : NULL;
}
int audio_prefetch_step(void) {                          /* the prefetch thread: decode the next effect nobody has claimed; 0 when all are done */
    static int next;
    for (; next < g_ns; next++) {
        Sample *s = &g_s[next];
        if (!s->path || s->owner != next) continue;
        lk(); int mine = s->state == 0; if (mine) s->state = 2; ulk();
        if (!mine) continue;
        sample_decode(s); next++;
        return 1;
    }
    return 0;
}

int audio_play(int id, double volume, double pan, double semitones, int loop) {
    const Sample *s = sample_get(id);                     /* decoded outside the lock */
    if (s == SAMPLE_BUSY) {                               /* the prefetch thread is on it: play it from audio_tick once it is decoded */
        for (int i = 0; i < g_np; i++) if (g_p[i].decoding && g_p[i].id == id && loop) return MAXV;   /* a loop asked for twice */
        if (g_np >= MAXP) return -1;
        g_p[g_np++] = (Pending){id, -1, 0.5, semitones, -1, (float)volume, (float)pan, loop, 1};      /* t: given up after 0.5 s */
        g_st.deferred++;
        return MAXV;
    }
    if (!s) return -1;
    lk();
    int k = -1;
    for (int i = 0; i < MAXV; i++) if (!g_v[i].active) { k = i; break; }
    if (k < 0) {                                          /* all busy: take the one nearest its end */
        double best = -1; for (int i = 0; i < MAXV; i++) { double left = (g_v[i].s->frames - g_v[i].pos); if (k < 0 || (!g_v[i].loop && left < best)) { best = left; k = i; } }
    }
    Voice *v = &g_v[k]; memset(v, 0, sizeof *v);
    v->active = 1; v->id = id; v->s = s; v->loop = loop; v->pos = 0;
    v->step = (double)s->rate / g_rate * pow(2.0, semitones / 12.0);
    v->vol = (float)(volume < 0 ? 0 : volume > 1 ? 1 : volume);
    double p = pan < -1 ? -1 : pan > 1 ? 1 : pan;
    v->pl = (float)(p > 0 ? 1 - p : 1); v->pr = (float)(p < 0 ? 1 + p : 1);
    g_st.plays++;
    ulk();
    return k;
}
void audio_stop(int id) { lk(); for (int i = 0; i < MAXV; i++) if (g_v[i].active && g_v[i].id == id) g_v[i].active = 0; ulk(); }
void audio_fade_out(int id, double per_second) {
    lk();
    for (int i = 0; i < MAXV; i++) if (g_v[i].active && g_v[i].id == id) g_v[i].fade = (float)(per_second > 0 ? per_second / g_rate : 1);
    ulk();
}
void audio_set_sample_volume(int id, double volume) {
    lk(); for (int i = 0; i < MAXV; i++) if (g_v[i].active && g_v[i].id == id) g_v[i].vol = (float)(volume < 0 ? 0 : volume > 1 ? 1 : volume); ulk();
}
int audio_is_playing(int id) { int r = 0; lk(); for (int i = 0; i < MAXV; i++) if (g_v[i].active && g_v[i].id == id) r = 1; ulk(); return r; }
void audio_play_delayed(int id, double delay_s, double semitones) {
    if (g_np >= MAXP) return;
    g_p[g_np++] = (Pending){id, -1, delay_s, semitones, -1, 1, 0, 0, 0};
}
void audio_play_chained(int first, int then, double gap_s, double semitones) {
    audio_play(first, 1, 0, semitones, 0);
    if (g_np >= MAXP) return;
    g_p[g_np++] = (Pending){then, -1, gap_s, 0, first, 1, 0, 0, 0};
}
void audio_tick(double dt) {
    for (int i = 0; i < g_np; ) {
        Pending *p = &g_p[i];
        if (p->decoding) {                                 /* T35: waits for the prefetch thread's decode */
            lk(); int st = p->id >= 0 && p->id < g_ns ? g_s[g_s[p->id].owner].state : -1; ulk();
            p->t -= dt;
            if (st == 2 && p->t > 0) { i++; continue; }
            Pending q = *p; g_p[i] = g_p[--g_np];
            if (st == 1) audio_play(q.id, q.vol, q.pan, q.semis, q.loop); else g_st.deferred_dropped += st == 2;
            continue;
        }
        if (p->waiting_on >= 0) { if (audio_is_playing(p->waiting_on)) { i++; continue; } p->waiting_on = -1; }
        p->t -= dt;
        if (p->t <= 0) { audio_play(p->id, 1, 0, p->semis, 0); g_p[i] = g_p[--g_np]; continue; }
        i++;
    }
    if (g_q_on) {                                          /* a queued song: when the current one has ended */
        int busy = 0; lk(); for (int k = 0; k < 2; k++) if (g_m[k].active && g_m[k].target > 0 && !g_m[k].eof) busy = 1; ulk();
        if (!busy) { g_q_on = 0; audio_music_play(g_q_path, g_q_fade, g_q_loop); }
    }
}

/* ---- music ---- */
static int music_fill(Music *m) {                         /* decode the next chunk into buf (keeps buf[last] for interpolation via pos) */
    int got = stb_vorbis_get_samples_short_interleaved(m->v, 2, m->buf, 2 * 2048);
    if (got <= 0 && m->loop) { stb_vorbis_seek_start(m->v); got = stb_vorbis_get_samples_short_interleaved(m->v, 2, m->buf, 2 * 2048); }
    if (got <= 0) { m->eof = 1; m->nbuf = 0; return 0; }
    m->nbuf = got; return got;
}
void audio_music_play(const char *path, double fade_s, int loop) {
    if (!path || !g_read) return;
    size_t n = 0; unsigned char *d = g_read(path, &n);
    if (!d) return;
    int err = 0; stb_vorbis *v = stb_vorbis_open_memory(d, (int)n, &err, NULL);
    if (!v) { free(d); return; }
    stb_vorbis_info inf = stb_vorbis_get_info(v);
    float rate_pf = (float)(fade_s > 0 ? 1.0 / (fade_s * g_rate) : 1.0);
    lk();
    int k = !g_m[0].active ? 0 : !g_m[1].active ? 1 : -1;
    if (k < 0) { music_free(&g_m[g_m[0].target > 0 ? 1 : 0]); k = !g_m[0].active ? 0 : 1; }   /* drop the one already fading */
    for (int i = 0; i < 2; i++) if (i != k && g_m[i].active) { g_m[i].target = 0; g_m[i].rate_pf = rate_pf; }
    Music *m = &g_m[k]; memset(m, 0, sizeof *m);
    m->active = 1; m->loop = loop; m->data = d; m->v = v; m->ch = inf.channels; m->rate = (int)inf.sample_rate;
    snprintf(m->path, sizeof m->path, "%s", path);
    m->vol = fade_s > 0 ? 0 : 1; m->target = 1; m->rate_pf = rate_pf;
    g_q_on = 0;
    ulk();
}
void audio_music_queue(const char *path, double fade_s, int loop) {
    if (!path) return;
    snprintf(g_q_path, sizeof g_q_path, "%s", path); g_q_fade = fade_s; g_q_loop = loop; g_q_on = 1;
}
void audio_music_stop(double fade_s) {
    lk();
    for (int i = 0; i < 2; i++) if (g_m[i].active) { g_m[i].target = 0; g_m[i].rate_pf = (float)(fade_s > 0 ? 1.0 / (fade_s * g_rate) : 1.0); }
    g_q_on = 0;
    ulk();
}
const char *audio_music_current(void) {
    static char cur[160]; cur[0] = 0;
    lk(); for (int i = 0; i < 2; i++) if (g_m[i].active && g_m[i].target > 0) snprintf(cur, sizeof cur, "%s", g_m[i].path); ulk();
    return cur;
}
void audio_set_volumes(double sfx, double music) { lk(); g_vol_sfx = (float)sfx; g_vol_music = (float)music; ulk(); }
AudioStats audio_stats(void) {
    AudioStats s; lk(); s = g_st; s.voices = 0; for (int i = 0; i < MAXV; i++) s.voices += g_v[i].active; ulk(); return s;
}

static inline int16_t clip16(float x) { return x > 32767.f ? 32767 : x < -32768.f ? -32768 : (int16_t)x; }
void audio_mix(int16_t *out, int frames) {
    lk();
    for (int f = 0; f < frames; f++) {
        float l = 0, r = 0;
        for (int i = 0; i < MAXV; i++) {
            Voice *v = &g_v[i];
            if (!v->active) continue;
            const Sample *s = v->s;
            long i0 = (long)v->pos; float t = (float)(v->pos - (double)i0);
            if (i0 >= s->frames) { if (v->loop) { v->pos -= (double)s->frames; i0 = (long)v->pos; } else { v->active = 0; continue; } }
            long i1 = i0 + 1 < s->frames ? i0 + 1 : (v->loop ? 0 : i0);
            float a, b;
            if (s->ch == 1) { a = s->pcm[i0] + (s->pcm[i1] - s->pcm[i0]) * t; b = a; }
            else { a = s->pcm[2 * i0] + (s->pcm[2 * i1] - s->pcm[2 * i0]) * t; b = s->pcm[2 * i0 + 1] + (s->pcm[2 * i1 + 1] - s->pcm[2 * i0 + 1]) * t; }
            float g = v->vol * g_vol_sfx;
            l += a * g * v->pl; r += b * g * v->pr;
            v->pos += v->step;
            if (v->fade > 0) { v->vol -= v->fade; if (v->vol <= 0) v->active = 0; }
        }
        for (int k = 0; k < 2; k++) {
            Music *m = &g_m[k];
            if (!m->active) continue;
            double step = (double)m->rate / g_rate;
            long i0 = (long)m->pos;
            if (i0 + 1 >= m->nbuf) {                        /* refill, carrying the fraction */
                int16_t lastl = m->nbuf ? m->buf[2 * (m->nbuf - 1)] : 0, lastr = m->nbuf ? m->buf[2 * (m->nbuf - 1) + 1] : 0; (void)lastl; (void)lastr;
                m->pos -= (double)(m->nbuf > 0 ? m->nbuf : 0);
                if (m->pos < 0) m->pos = 0;
                if (!music_fill(m)) { if (!m->loop) { music_free(m); } continue; }
                i0 = (long)m->pos;
            }
            float t = (float)(m->pos - (double)i0);
            long i1 = i0 + 1 < m->nbuf ? i0 + 1 : i0;
            float a = m->buf[2 * i0] + (m->buf[2 * i1] - m->buf[2 * i0]) * t, b = m->buf[2 * i0 + 1] + (m->buf[2 * i1 + 1] - m->buf[2 * i0 + 1]) * t;
            float g = m->vol * g_vol_music;
            l += a * g; r += b * g;
            m->pos += step;
            if (m->vol < m->target) { m->vol += m->rate_pf; if (m->vol > m->target) m->vol = m->target; }
            else if (m->vol > m->target) { m->vol -= m->rate_pf; if (m->vol <= m->target) { m->vol = m->target; if (m->target <= 0) { music_free(m); continue; } } }
        }
        out[2 * f] = clip16(l); out[2 * f + 1] = clip16(r);
    }
    g_st.mixed_frames += (unsigned long)frames;
    ulk();
}
