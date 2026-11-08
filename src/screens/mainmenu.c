/* mainmenu.c - see mainmenu.h. Every position cites docs/mainmenu.md (step 2 table). */
#include "mainmenu.h"
#include "engine.h"
#include <stdio.h>
#include <string.h>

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
};

/* bubble text (measured): name in FONT_SMALL, link in FONT_MEDIUM, both centred on the bubble */
#define NAME_CX 397             /* "Lex" (22 px) at pen 386; TODO(verify) the centring rule with a longer name */
#define NAME_BASE 192
#define LINK_CX 401             /* 313 + 176 / 2; the bubble spans x 286..516 */
#define LINK_BASE 212
#define LINK_TEXT "(Click here to change users)"

const char *mm_name(int b) { return b >= 0 && b < MM_COUNT ? B[b].name : "none"; }

void mm_init(MainMenu *m, const char *profile_name) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", profile_name ? profile_name : "");
    m->hover = m->focus = m->pressed = -1;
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
    m->unlocked[MM_TOME] = profile_flag("UnlockedBestiary");   /* "Bestiary unlocked" = Tome of Knowledge, TODO(verify) */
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
    if (h >= 0 && B[h].over && m->unlocked[h] && h != MM_TOME) draw_id(c, B[h].over, B[h].ox, B[h].oy);
    /* Lex (mmlex.pam) would be drawn here: not yet, needs the PAM reader */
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
    static const int order[] = {MM_TOME, MM_QUIT, MM_OPTIONS, MM_HALLOFFAME, MM_MINIGAMES, MM_ARENA, MM_ADVENTURE};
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

/* screen order, left to right by the hover images' x (docs/mainmenu.md), the link after the library */
static const int ORDER[] = {MM_OPTIONS, MM_MINIGAMES, MM_ADVENTURE, MM_CHANGE_USER, MM_TOME, MM_ARENA, MM_HALLOFFAME, MM_QUIT};
#define NORDER ((int)(sizeof ORDER / sizeof ORDER[0]))
int mm_key(MainMenu *m, int key) {
    if (key == MMK_ACTIVATE) return m->focus >= 0 && m->unlocked[m->focus] ? m->focus : -1;
    int step = key == MMK_LEFT || key == MMK_UP ? -1 : 1;
    int at = -1;
    int cur = m->focus >= 0 ? m->focus : m->hover;
    for (int i = 0; i < NORDER; i++) if (ORDER[i] == cur) at = i;
    if (at < 0) at = step > 0 ? -1 : 0;
    for (int n = 0; n < NORDER; n++) {
        at = (at + step + NORDER) % NORDER;
        if (m->unlocked[ORDER[at]]) break;
    }
    m->focus = ORDER[at];
    m->hover = -1;
    return -1;
}

void mm_draw(const MainMenu *m, Canvas *c) {
    CanvasPainter p;
    canvas_painter_init(&p, c);
    mm_paint(m, &p.base);
}
