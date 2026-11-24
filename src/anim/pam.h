/* pam.h - PopCap .pam animation player, step 1 (portable C99, no dependencies beyond src/res and src/gfx).
 * Format and evidence: docs/pam.md. Reads version-1 files: parts (image + mask), sprites, main timeline.
 * Step 1: parse, draw list, quad drawing. Step 2 (PamAnim, below): play/stop/reset/clone instances, commands and STOPPED delivered to a
 * callback on the exact frame, label jumps, mod files (.txt: SetPamFile + Remap). The script natives live in src/engine/engine.c.
 *
 * Drawing model: a frame is replayed from frame 0 of its timeline (remove, append, change in that order, as in tools/pamrender.py)
 * into a table of live objects keyed by id; ids are layers (ascending id = drawn first). A sprite object plays its own timeline at
 * (parent_frame - frame_it_was_appended) % frame_count. The draw list is flat: one item per visible part image. */
#ifndef PAM_H
#define PAM_H
#include "image.h"
#include "painter.h"

typedef struct { int id, sprite, res; } PamAppend;
typedef struct { int id, has_rot, has_col; float rot, x, y; unsigned char col[4]; } PamChange;
typedef struct {
    int nrem, napp, nchg;
    int *rem;
    PamAppend *app;
    PamChange *chg;
    char *label;            /* NULL if none (main timelines only) */
    int stop;
    int ncmd;               /* fscommand(command, parameter) pairs, in file order */
    char **cmd, **par;
} PamFrame;
typedef struct { int nframes; PamFrame *f; } PamTimeline;

typedef struct {
    char name[96];          /* as in the file, e.g. "(add)mmlex_heart" */
    char key[64];           /* painter cache key: "pam:" + lowercase image name without the (add) prefix */
    int additive;           /* "(add)" prefix (the append additive flag is never set in the files) */
    float rot, x, y;        /* the part's own transform, applied to the image first (docs/pam.md Checkpoint 1) */
    int loaded;
    Image img;
} PamPart;

typedef struct {
    int fps;
    int x, y, w, h;         /* header rectangle in twips (/20 = pixels) */
    int nparts, nsprites;
    PamPart *parts;
    PamTimeline *spr;
    PamTimeline main;
    int missing_images;     /* parts whose image file could not be loaded (they are skipped when drawing) */
    int refs;               /* PamAnim instances sharing this file (clones); pam_anim_new/free keep it, the loader leaves it 0 */
    int heap;               /* set by pam_anim_load: the last anim to go frees the Pam itself */
} Pam;

/* parse a whole file held in memory (no images). 0, or -1 with a message in err. Rejects exactly what tools/pam.py rejects
 * (bad magic/version, unknown flags, bytes left over). */
int pam_parse(Pam *p, const unsigned char *d, size_t n, char *err, int errsz);
/* load part images through img_load: images/pam/images/<name without (add)>; failures are counted in missing_images */
int pam_load_images(Pam *p);
/* fs_read(rel) + pam_parse + pam_load_images. A rel ending in .txt is a mod file (the exe's PopAnimModParser): lines `SetPamFile "x.pam"` (relative
 * to the mod file's folder) and `Remap "part" "image"` (the part's image name is replaced, its (add) flag kept; every Remap must match a part). */
int pam_load(Pam *p, const char *rel, char *err, int errsz);
/* rename the image of every part called `from` (case-insensitive, without the (add) prefix) to `to`; returns the number of parts changed.
 * Call before pam_load_images. */
int pam_remap(Pam *p, const char *from, const char *to);
void pam_free(Pam *p);

/* main-timeline helpers: the frame with label `name` (case-insensitive: the scripts play "EFFECT", the files say "effect") / the first stop flag at or after `from`; -1 if none */
int pam_find_label(const Pam *p, const char *name);
int pam_find_stop(const Pam *p, int from);

/* One visible part image. m = a,b,c,d,tx,ty: x' = a*x + c*y + tx, y' = b*x + d*y + ty (y down), already including the part's own
 * rot/x/y; col = product of the colours of the objects above it (RGBA, 255 = unchanged). layer = index in the list (0 = bottom). */
typedef struct { int part; float m[6]; unsigned char col[4]; int additive; int layer; } PamDraw;
/* the draw list of main-timeline frame `frame` (clamped to the timeline). Returns the item count (<= max); *dropped (may be NULL)
 * counts items that did not fit or were lost (live table full, sprite nesting > 8). */
int pam_drawlist(const Pam *p, int frame, PamDraw *out, int max, int *dropped);
#define PAM_MAX_DRAW 512

/* Draw a list item through the painter's quad call; ox,oy = screen position of the animation origin. Items whose transform is not a
 * rotation+translation (|det-1| > 1e-3: version 1 has no scale, so this should never happen) are counted in *nonrigid (may be NULL)
 * and drawn anyway as their rotation. Returns the number drawn. */
int pam_draw(const Pam *p, int frame, Painter *pt, float ox, float oy, int *nonrigid);
/* same with an extra RGBA multiplier on every part (an instance's SetPopAnimColor) */
int pam_draw_tinted(const Pam *p, int frame, Painter *pt, float ox, float oy, const unsigned char tint[4], int *nonrigid);
/* Widescreen scenes (docs/widescreen.md): draw an 800-wide arena scene k times wider. Each part's centre x moves to origin + k * (x - origin); parts at
 * least wide_px wide on screen (sky, ground, sea) stretch by k, the others (statues, trees, props) by prop_s. prop_s == k is a plain stretch. */
typedef struct { float k, prop_s, wide_px, origin; } PamWiden;
int pam_draw_widened(const Pam *p, int frame, Painter *pt, float ox, float oy, const PamWiden *wd, int *nonrigid);

/* ---- instances (step 2). One PamAnim = one sexy.LoadPAMFile / ClonePAM object: it plays the main timeline of a shared Pam.
 * Time: the original ran the game at 100 updates per second (SexyApp's default frame time is 10 ms; the scripts' own timers multiply seconds by 100),
 * and sexy.UpdatePopAnim is one such update: a tick advances fps/100 frames. pam_anim_tick = one update, pam_anim_run = dt seconds of them.
 * Events, in this order and synchronously on the frame being entered (also the frame a Play jumps to): every command of the frame in file order,
 * then, if the frame has the stop flag, the anim holds and "STOPPED" is sent (parameter = the label being played, "" if none, TODO(verify)).
 * Reaching the end of the timeline without a stop holds the last frame and sends STOPPED too (10 files end that way, TODO(verify)).
 * A callback may call play/reset/free on the anim that sent the event; the operation in progress then stops touching it. Callbacks nested deeper than
 * PAM_MAX_CB_DEPTH (an event whose handler plays a frame that sends the same event again) are dropped with a logged error. Labels are NOT events. */
#define PAM_TICKS_PER_SECOND 100
#define PAM_MAX_CB_DEPTH 8
typedef struct PamAnim PamAnim;
typedef void (*PamEventFn)(void *user, PamAnim *a, const char *command, const char *parameter);
struct PamAnim {
    Pam *pam;
    int id;                      /* free for the host (the script id) */
    int frame;                   /* main-timeline frame being shown */
    int stopped;                 /* holding: ticks do nothing until the next play/reset */
    double acc, tacc;            /* frame fraction, tick fraction */
    unsigned char color[4];      /* multiplier on every part, white = unchanged */
    PamEventFn on_event;
    void *user;
    const char *label;           /* label of the segment being played ("" if none); points into pam */
    unsigned gen;                /* bumped by play/reset/free: how an operation notices its anim was changed from a callback */
    int busy, dead;
    /* T21: a top-level sprite keeps its own frame count while it stays on screen, also across a play() that jumps back to the label it is in (chapter 3's
     * sea: a 50-frame swell inside 10-frame stage segments that the arena replays on STOPPED restarted every 0.6 s, "the animation does not finish").
     * clock = frames run (and held); born[] = clock when each top-level id appeared; its age = clock - born. reset() starts everything over. */
    int clock; double hacc;
    int nborn, bid[64], bres[64], born[64];
};
void pam_set_log(void (*fn)(const char *msg));            /* errors and warnings; default stderr */
/* retains p (p->refs++); the anim starts on frame 0, playing, with no events sent for that frame */
PamAnim *pam_anim_new(Pam *p, PamEventFn fn, void *user);
PamAnim *pam_anim_clone(const PamAnim *a, PamEventFn fn, void *user);   /* same file, fresh state (sexy.ClonePAM) */
/* free now, or after the running operation if a callback is on the stack; the last anim of a Pam frees the Pam (pam_free + free) if it came from pam_anim_load */
void pam_anim_free(PamAnim *a);
int pam_anim_play(PamAnim *a, const char *label);         /* 1 and the label's frame entered, 0 if the label does not exist (nothing changes) */
void pam_anim_reset(PamAnim *a);                          /* rewind to frame 0, playing; no events */
void pam_anim_tick(PamAnim *a);                           /* one 1/100 s update */
void pam_anim_run(PamAnim *a, double seconds);            /* seconds of ticks (the menu's frame loop) */
void pam_anim_set_color(PamAnim *a, int r, int g, int b, int alpha);
int pam_anim_draw(const PamAnim *a, Painter *pt, float x, float y, int *nonrigid);
int pam_anim_draw_widened(const PamAnim *a, Painter *pt, float x, float y, const PamWiden *wd, int *nonrigid);
/* load a Pam from fs (pam_load) and make the first anim for it; the Pam is heap-owned and freed with its last anim. NULL + err on failure */
PamAnim *pam_anim_load(const char *rel, PamEventFn fn, void *user, char *err, int errsz);

#endif
