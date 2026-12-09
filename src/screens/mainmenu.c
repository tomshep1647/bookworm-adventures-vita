/* mainmenu.c - see mainmenu.h. Every position cites docs/mainmenu.md (step 2 table). */
#include "mainmenu.h"
#include "engine.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "gfx.h"

typedef struct {
    const char *name;
    const char *over;           /* hover image (also the hit area), NULL = none */
    int ox, oy;                 /* its position: estimated against the background, TODO(verify) */
    int padlock;                /* 0 none, 1 LOCKED_LEFT, 2 LOCKED_RIGHT, drawn when locked */
    int lx, ly;                 /* padlock position (measured) */
} Button;

static const Button B[MM_COUNT] = {
    [MM_ADVENTURE] = {"adventure", "IMAGE_MM_ADVENTURE_OVER", 133, 228, 0, 0, 0},
    [MM_MINIGAMES] = {"minigames", "IMAGE_MM_MINI_OVER", 45, 313, 1, 90, 379},
    [MM_ARENA] = {"arena", "IMAGE_MM_ARENA_OVER", 484, 228, 2, 503, 277},
    [MM_HALLOFFAME] = {"halloffame", "IMAGE_MM_HS_OVER", 581, 356, 0, 0, 0},
    [MM_OPTIONS] = {"options", "IMAGE_MM_OPTIONS_OVER", 26, 477, 0, 0, 0},
    [MM_QUIT] = {"quit", "IMAGE_MM_QUIT_OVER", 628, 478, 0, 0, 0},
    [MM_TOME] = {"tome", "IMAGE_MM_TOME_OVER", 320, 444, 1, 380, 520},
    [MM_CHANGE_USER] = {"changeuser", NULL, 0, 0, 0, 0, 0},
    /* the film reel (Clips and Giggles, once the Arena is beaten: profile MediaPlayer): not in the background, drawn when unlocked (IMAGE_FILM_REEL, 150x125)
     * and absent before (no padlock). Ours, TODO(verify) its place: on the grass between the tome and the boot. */
    [MM_CLIPS] = {"clips", "IMAGE_MM_FILM_REEL_OVER", 488, 462, 0, 0, 0},
};

/* bubble text (measured): name in FONT_SMALL, link in FONT_MEDIUM, both centred on the bubble */
#define NAME_CX 397             /* "Lex" (22 px) at pen 386; TODO(verify) the centring rule with a longer name */
#define NAME_BASE 192
#define LINK_CX 401             /* 313 + 176 / 2; the bubble spans x 286..516 */
#define LINK_BASE 212
#define LINK_TEXT eng_text("change_user", "(Change user)")

const char *mm_name(int b) { return b >= 0 && b < MM_COUNT ? B[b].name : "none"; }

void mm_init(MainMenu *m, const char *profile_name) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", profile_name ? profile_name : "");
    m->hover = m->focus = m->pressed = -1;
    m->voiced = -1;
    m->unlocked[MM_ADVENTURE] = m->unlocked[MM_HALLOFFAME] = m->unlocked[MM_OPTIONS] = m->unlocked[MM_QUIT] = 1;
    m->unlocked[MM_CHANGE_USER] = 1;
}

static int profile_flag(const char *key) {
    VM *L = eng_vm();
    if (!L) return 0;
    Value store = table_gets(L->registry, "profile_store");
    if (store.t != T_TABLE) return 0;
    Value v = table_gets(store.v.h, key);
    return v.t == T_BOOL ? v.v.b : v.t == T_NUM ? v.v.n != 0 : v.t != T_NIL;
}
void mm_read_profile(MainMenu *m) {
    m->unlocked[MM_MINIGAMES] = profile_flag("UnlockedMiniGames");
    m->unlocked[MM_ARENA] = profile_flag("UnlockedArena");
    m->unlocked[MM_TOME] = profile_flag("UnlockedBestiary");
    m->unlocked[MM_CLIPS] = profile_flag("MediaPlayer");       /* the exe: "_DefaultMP" / "Media player unlocked": the list of clips, set when the Arena is first beaten */   /* "Bestiary unlocked" = Tome of Knowledge, TODO(verify) */
}

/* The scripts' PAMAnimator.PAMListener restarts "idle" when it gets STOPPED (docs/pam.md Checkpoint 5), so the idle loop is this handler, not a rule of the player. */
static void lex_event(void *user, PamAnim *a, const char *command, const char *parameter) {
    (void)user; (void)parameter;
    if (strcmp(command, "STOPPED") == 0) pam_anim_play(a, "idle");
}
int mm_load_anim(MainMenu *m) {
    if (m->lex_pam) return 0;
    Pam *p = (Pam *)calloc(1, sizeof *p);
    char err[160];
    if (!p) return -1;
    if (pam_load(p, "images/pam/mmlex.pam", err, sizeof err) != 0) { fprintf(stderr, "menu: Lex not loaded: %s\n", err); free(p); return -1; }
    m->lex = pam_anim_new(p, lex_event, NULL);
    if (!m->lex) { pam_free(p); free(p); return -1; }
    p->heap = 1;
    m->lex_pam = p;
    pam_anim_play(m->lex, "idle");
    return 0;
}
/* T30: each item says its name when it becomes highlighted (the owner, 2026-11-22); the sounds' ids from resources.xml (MM_TOK = Tome of Knowledge,
 * MM_HS = Hall of Fame). Locked items say nothing. TODO(verify) whether the change-user link spoke. */
static const char *const MM_VOICE[MM_COUNT] = {[MM_ADVENTURE] = "SOUND_MM_ADVENTURE", [MM_MINIGAMES] = "SOUND_MM_MINIGAMES", [MM_ARENA] = "SOUND_MM_ARENA",
    [MM_HALLOFFAME] = "SOUND_MM_HS", [MM_OPTIONS] = "SOUND_MM_OPTIONS", [MM_QUIT] = "SOUND_MM_QUIT", [MM_TOME] = "SOUND_MM_TOK", [MM_CLIPS] = "SOUND_MM_CNG"};
void mm_update(MainMenu *m, double dt) {
    if (m->lex) pam_anim_run(m->lex, dt);
    int h = m->focus >= 0 ? m->focus : m->hover;
    if (h != m->voiced) {
        if (h >= 0 && h < MM_COUNT && m->unlocked[h] && MM_VOICE[h]) eng_play_sound(MM_VOICE[h]);
        m->voiced = h;
    }
}
void mm_free(MainMenu *m) {
    if (m->lex) pam_anim_free(m->lex);      /* frees the Pam with its last anim */
    m->lex = NULL; m->lex_pam = NULL;
}

static void draw_id(Painter *p, const char *id, int x, int y) {
    const Image *img = eng_image(id, NULL, NULL);
    if (img) p->blit(p, id, img, 0, 0, img->w, img->h, x, y, NULL);
}
typedef struct { Painter *p; Rgba col; const char *font; const Font *f; } TextCtx;
static void text_blit(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    TextCtx *t = (TextCtx *)ctx;
    char key[64] = "font";
    for (int i = 0; i < t->f->nlayers; i++)
        if (&t->f->layer[i].img == img) { snprintf(key, sizeof key, "font:%s:%d", t->font, i); break; }
    t->p->blit(t->p, key, img, sx, sy, sw, sh, dx, dy, &t->col);
}
static int text_centred(Painter *p, const char *font, const char *s, int cx, int base, Rgba col) {
    const Font *f = eng_font(font);
    if (!f) return 0;
    int w = font_string_width(f, s);
    TextCtx t = {p, col, font, f};
    font_draw(f, s, cx - w / 2, base, text_blit, &t);
    return w;
}

void mm_paint(const MainMenu *m, Painter *c) {
    draw_id(c, "IMAGE_MM_BG", 0, 0);
    /* hovered building: its highlighted copy over the painted one */
    int h = m->hover >= 0 ? m->hover : m->focus;
    if (m->unlocked[MM_CLIPS] && h != MM_CLIPS) draw_id(c, "IMAGE_FILM_REEL", B[MM_CLIPS].ox, B[MM_CLIPS].oy);
    if (h >= 0 && B[h].over && m->unlocked[h] && h != MM_TOME) draw_id(c, B[h].over, B[h].ox, B[h].oy);
    if (m->lex) pam_anim_draw(m->lex, c, (float)MM_LEX_X, (float)MM_LEX_Y, NULL);    /* above the buildings, below the tome */
    draw_id(c, h == MM_TOME && m->unlocked[MM_TOME] ? "IMAGE_MM_TOME_OVER" : "IMAGE_MM_TOME", 320, 444);
    for (int b = 0; b < MM_COUNT; b++)
        if (B[b].padlock && !m->unlocked[b])
            draw_id(c, B[b].padlock == 1 ? "IMAGE_MM_LOCKED_LEFT" : "IMAGE_MM_LOCKED_RIGHT", B[b].lx, B[b].ly);
    draw_id(c, "IMAGE_MM_LOGO", 88, -1);
    /* bubble text */
    text_centred(c, "FONT_SMALL", m->name, NAME_CX, NAME_BASE, (Rgba){107, 39, 2, 255});
    Rgba red = {200, 2, 2, 255};
    int w = text_centred(c, "FONT_MEDIUM", LINK_TEXT, LINK_CX, LINK_BASE, red);
    c->fill(c, LINK_CX - w / 2, LINK_BASE + 3, w, 1, red);   /* underline at y 215 */
    /* TODO(verify): the link's hover look (colour change?) and the tooltip scroll need hover screenshots */
}

int mm_hit(const MainMenu *m, int x, int y) {
    /* the link: its text box */
    const Font *f = eng_font("FONT_MEDIUM");
    if (f) {
        int w = font_string_width(f, LINK_TEXT);
        if (x >= LINK_CX - w / 2 && x < LINK_CX + w / 2 && y >= LINK_BASE - font_ascent(f) && y <= LINK_BASE + 4)
            return MM_CHANGE_USER;
    }
    /* buildings: the hover image's alpha at that point, front-most first (tome, quit, options, hall of fame, ...) */
    static const int order[] = {MM_TOME, MM_CLIPS, MM_QUIT, MM_OPTIONS, MM_HALLOFFAME, MM_MINIGAMES, MM_ARENA, MM_ADVENTURE};
    for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
        int b = order[i];
        if (!m->unlocked[b] || !B[b].over) continue;
        const Image *img = eng_image(B[b].over, NULL, NULL);
        if (!img) continue;
        int u = x - B[b].ox, v = y - B[b].oy;
        if (u >= 0 && v >= 0 && u < img->w && v < img->h && img->rgba[((size_t)v * img->w + u) * 4 + 3] >= 128) return b;
    }
    return -1;
}

int mm_mouse_move(MainMenu *m, int x, int y) {
    m->hover = mm_hit(m, x, y);
    m->focus = -1;                       /* the mouse takes over from the keyboard selection */
    return -1;
}
int mm_mouse_down(MainMenu *m, int x, int y) {
    m->hover = mm_hit(m, x, y);
    m->pressed = m->hover;
    return -1;
}
int mm_mouse_up(MainMenu *m, int x, int y) {
    int b = mm_hit(m, x, y), was = m->pressed;
    m->pressed = -1;
    m->hover = b;
    return b >= 0 && b == was ? b : -1;
}

/* ---- tight boxes, touch targets ---- */
static int g_rect[MM_COUNT][4], g_rect_ok[MM_COUNT], g_rect_done;
static void compute_rects(void) {
    for (int b = 0; b < MM_COUNT; b++) {
        g_rect_ok[b] = 0;
        if (b == MM_CHANGE_USER) {
            const Font *f = eng_font("FONT_MEDIUM");
            if (!f) continue;
            int w = font_string_width(f, LINK_TEXT);
            int top = LINK_BASE - font_ascent(f);
            g_rect[b][0] = LINK_CX - w / 2; g_rect[b][1] = top; g_rect[b][2] = w; g_rect[b][3] = LINK_BASE + 4 - top + 1;
            g_rect_ok[b] = 1;
            continue;
        }
        if (!B[b].over) continue;
        const Image *img = eng_image(B[b].over, NULL, NULL);
        if (!img) continue;
        int x0 = img->w, y0 = img->h, x1 = -1, y1 = -1;
        for (int y = 0; y < img->h; y++)
            for (int x = 0; x < img->w; x++)
                if (img->rgba[((size_t)y * img->w + x) * 4 + 3] >= 128) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
        if (x1 < 0) continue;
        g_rect[b][0] = B[b].ox + x0; g_rect[b][1] = B[b].oy + y0; g_rect[b][2] = x1 - x0 + 1; g_rect[b][3] = y1 - y0 + 1;
        g_rect_ok[b] = 1;
    }
    g_rect_done = 1;
}
int mm_item_rect(int b, int *x, int *y, int *w, int *h) {
    if (b < 0 || b >= MM_COUNT) return 0;
    if (!g_rect_done) compute_rects();
    if (!g_rect_ok[b]) { g_rect_done = 0; return 0; }   /* images not loaded yet: try again next time */
    *x = g_rect[b][0]; *y = g_rect[b][1]; *w = g_rect[b][2]; *h = g_rect[b][3];
    return 1;
}
static double rect_dist(int b, int px, int py) {
    int x = 0, y = 0, w = 1, h = 1;
    mm_item_rect(b, &x, &y, &w, &h);
    int dx = px < x ? x - px : px > x + w - 1 ? px - (x + w - 1) : 0;
    int dy = py < y ? y - py : py > y + h - 1 ? py - (y + h - 1) : 0;
    return sqrt((double)(dx * dx + dy * dy));
}
int mm_touch_target(const MainMenu *m, int px, int py, int *nearest, int *dist) {
    int best = -1;
    double bd = 1e9, td = 1e9;
    if (px == GFX_TOUCH_NONE) { if (nearest) *nearest = -1; if (dist) *dist = -1; return -1; }
    int exact = mm_hit(m, px, py);                 /* an alpha-exact hit always wins */
    for (int b = 0; b < MM_COUNT; b++) {
        int x, y, w, h;
        if (!m->unlocked[b] || !mm_item_rect(b, &x, &y, &w, &h)) continue;
        double d = rect_dist(b, px, py);
        double c = fabs(px - (x + w / 2.0)) + fabs(py - (y + h / 2.0));    /* tie-break: nearer centre */
        if (d < bd || (d == bd && c < td)) { bd = d; td = c; best = b; }
    }
    if (nearest) *nearest = best;
    if (dist) *dist = best < 0 ? -1 : (int)(bd + 0.5);
    if (exact >= 0) { if (dist) *dist = 0; return exact; }
    if (best >= 0 && bd <= MM_TOUCH_SNAP) return best;      /* within PAD it is a hit, up to SNAP it is a snap: same winner (the nearest) */
    return -1;
}
int mm_touch_move(MainMenu *m, int x, int y) {   /* a finger on an empty part of the screen (a hand resting on the Vita's corner) leaves the pad's focus alone */
    m->hover = mm_touch_target(m, x, y, NULL, NULL);
    if (m->hover >= 0) m->focus = -1;
    return -1;
}
int mm_touch_down(MainMenu *m, int x, int y) {
    m->hover = mm_touch_target(m, x, y, NULL, NULL);
    m->focus = -1;
    m->pressed = m->hover;
    return -1;
}
int mm_touch_up(MainMenu *m, int x, int y) {
    int b = mm_touch_target(m, x, y, NULL, NULL), was = m->pressed;
    m->pressed = -1;
    m->hover = -1;
    return b >= 0 && b == was ? b : -1;
}

/* ---- D-pad navigation ---- */
int mm_default_focus(const MainMenu *m) {
    if (m->unlocked[MM_ADVENTURE]) return MM_ADVENTURE;
    for (int b = 0; b < MM_COUNT; b++) if (m->unlocked[b]) return b;
    return -1;
}
#define NAV_PERP_WEIGHT 3         /* a sideways pixel costs 3 forward pixels: prefer the item in line over a nearer one off to the side */
#define NAV_MIN_STEP 20           /* an item less than this far ahead (e.g. Quit 6 px below Options) is level with us, not ahead */
#define NAV_WRAP_BAND 60          /* wrapping lands on an item within this many pixels of the far edge */
static int along(int dir, int x, int y) { return dir == MMK_RIGHT ? x : dir == MMK_LEFT ? -x : dir == MMK_DOWN ? y : -y; }
static int across(int dir, int x, int y) { return dir == MMK_LEFT || dir == MMK_RIGHT ? y : x; }
int mm_nav_pick(const int *cx, const int *cy, const int *ok, int n, int from, int dir) {
    if (from < 0 || from >= n || !ok[from]) {          /* no current item: start sensibly */
        for (int i = 0; i < n; i++) if (ok[i]) return i;
        return -1;
    }
    int a0 = along(dir, cx[from], cy[from]), p0 = across(dir, cx[from], cy[from]);
    int best = -1;
    long bs = 0x7fffffff;
    for (int i = 0; i < n; i++) {                       /* the nearest item ahead, perpendicular offset weighted */
        if (i == from || !ok[i]) continue;
        int prim = along(dir, cx[i], cy[i]) - a0, perp = abs(across(dir, cx[i], cy[i]) - p0);
        if (prim < NAV_MIN_STEP) continue;
        long sc = prim + (long)NAV_PERP_WEIGHT * perp;
        if (sc < bs) { bs = sc; best = i; }
    }
    if (best >= 0) return best;
    /* nothing ahead: wrap to the opposite edge, to the item there that is most in line with where we are */
    int edge = 0x7fffffff;
    for (int i = 0; i < n; i++) if (ok[i] && along(dir, cx[i], cy[i]) < edge) edge = along(dir, cx[i], cy[i]);
    for (int pass = 0; pass < 2 && best < 0; pass++) {
        bs = 0x7fffffff;
        for (int i = 0; i < n; i++) {
            if (i == from || !ok[i]) continue;
            int off = along(dir, cx[i], cy[i]) - edge;
            if (pass == 0 && off > NAV_WRAP_BAND) continue;
            long sc = (long)NAV_PERP_WEIGHT * abs(across(dir, cx[i], cy[i]) - p0) + (pass ? off : 0);
            if (sc < bs) { bs = sc; best = i; }
        }
    }
    return best >= 0 ? best : from;
}
int mm_nav(const MainMenu *m, int from, int dir) {
    int cx[MM_COUNT], cy[MM_COUNT], ok[MM_COUNT];
    for (int b = 0; b < MM_COUNT; b++) {
        int x, y, w, h;
        ok[b] = m->unlocked[b] && mm_item_rect(b, &x, &y, &w, &h);
        cx[b] = ok[b] ? x + w / 2 : 0; cy[b] = ok[b] ? y + h / 2 : 0;
    }
    return mm_nav_pick(cx, cy, ok, MM_COUNT, from, dir);
}

/* screen order for Tab, left to right by the hover images' x (docs/mainmenu.md), the link after the library */
static const int ORDER[] = {MM_OPTIONS, MM_MINIGAMES, MM_ADVENTURE, MM_CHANGE_USER, MM_TOME, MM_CLIPS, MM_ARENA, MM_HALLOFFAME, MM_QUIT};
#define NORDER ((int)(sizeof ORDER / sizeof ORDER[0]))
int mm_key(MainMenu *m, int key) {
    if (key == MMK_ACTIVATE) {      /* with nothing selected (a touch clears the selection) the first press selects the default item, like the D-pad */
        if (m->focus < 0) { m->focus = mm_default_focus(m); m->hover = -1; return -1; }
        return m->unlocked[m->focus] ? m->focus : -1;
    }
    int cur = m->focus >= 0 ? m->focus : m->hover;
    if (key == MMK_NEXT) {
        int at = -1;
        for (int i = 0; i < NORDER; i++) if (ORDER[i] == cur) at = i;
        for (int n = 0; n < NORDER; n++) {
            at = (at + 1 + NORDER) % NORDER;
            if (m->unlocked[ORDER[at]]) break;
        }
        m->focus = ORDER[at];
    } else if (key == MMK_LEFT || key == MMK_RIGHT || key == MMK_UP || key == MMK_DOWN) {
        /* the first press with nothing selected only selects the default item; after that it moves */
        m->focus = cur < 0 ? mm_default_focus(m) : mm_nav(m, cur, key);
    }
    m->hover = -1;
    return -1;
}

static void outline(Painter *p, int x, int y, int w, int h, Rgba c) {
    p->fill(p, x, y, w, 1, c); p->fill(p, x, y + h - 1, w, 1, c);
    p->fill(p, x, y, 1, h, c); p->fill(p, x + w - 1, y, 1, h, c);
}
void mm_debug_paint(const MainMenu *m, Painter *p, int have, int tx, int ty) {
    for (int b = 0; b < MM_COUNT; b++) {
        int x, y, w, h;
        if (!m->unlocked[b] || !mm_item_rect(b, &x, &y, &w, &h)) continue;
        outline(p, x, y, w, h, (Rgba){0, 255, 0, 255});
        outline(p, x - MM_TOUCH_PAD, y - MM_TOUCH_PAD, w + 2 * MM_TOUCH_PAD, h + 2 * MM_TOUCH_PAD, (Rgba){255, 255, 0, 255});
        if (b == m->focus) outline(p, x - 2, y - 2, w + 4, h + 4, (Rgba){255, 255, 255, 255});
    }
    if (have) {
        Rgba r = {255, 0, 0, 255};
        p->fill(p, tx - 12, ty, 25, 1, r);
        p->fill(p, tx, ty - 12, 1, 25, r);
    }
}

void mm_draw(const MainMenu *m, Canvas *c) {
    CanvasPainter p;
    canvas_painter_init(&p, c);
    mm_paint(m, &p.base);
}
