/* pam.h - PopCap .pam animation player, step 1 (portable C99, no dependencies beyond src/res and src/gfx).
 * Format and evidence: docs/pam.md. Reads version-1 files: parts (image + mask), sprites, main timeline.
 * Step 1 plays the main timeline's frames and draws them; events (commands), labels as jump targets, sub-sprite stop frames
 * and the script natives (sexy:LoadPAMFile) are NOT done. Labels and stop flags are parsed and kept, nothing acts on them.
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
} Pam;

/* parse a whole file held in memory (no images). 0, or -1 with a message in err. Rejects exactly what tools/pam.py rejects
 * (bad magic/version, unknown flags, bytes left over). */
int pam_parse(Pam *p, const unsigned char *d, size_t n, char *err, int errsz);
/* load part images through img_load: images/pam/images/<name without (add)>; failures are counted in missing_images */
int pam_load_images(Pam *p);
/* fs_read(rel) + pam_parse + pam_load_images */
int pam_load(Pam *p, const char *rel, char *err, int errsz);
void pam_free(Pam *p);

/* main-timeline helpers: first frame >= from that has a label equal to name / a stop flag; -1 if none */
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

/* a player: advances at the file's frame rate through frames first..last (inclusive) and wraps */
typedef struct { const Pam *pam; int frame, first, last; double acc; } PamPlayer;
void pam_player_init(PamPlayer *pl, const Pam *p, int first, int last);
void pam_player_update(PamPlayer *pl, double dt_seconds);

#endif
