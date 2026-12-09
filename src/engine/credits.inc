/* credits.inc - the credits (T36; included into engine.c after hof.inc). gCApp:DoEndGame (BookManager after Book 3's summary) runs them, then the main menu.
 * C++ in the original (class Sexy::Credits). Evidence: the game's data/credits.xml (its comments describe every attribute: a page per <Credit>, <Settings>
 * title / bgpam + frame / bgimage, y, idlecount, fadein, nextalpha; <Entry> name, pam, x, y, attack, targetx, priority; <Column> lists of names) and the
 * exe (the program inside BookwormAdventures.exe, see hof.inc): the screen is black; IMAGE_BANNER_CREDITS centred at y 112; the background is clipped to
 * 0,195 800x215, a band that opens from a line (its top -1 and height +2 an update until 195 / 215); a page's background is drawn shifted down by its
 * y (default 185); "(Click anywhere to skip.)" centred in 0,429 800x200; the column names are drawn 37 px under their place. The music: the Credits Theme
 * (the scripts' MediaPlayer, position 78).
 * Ours, TODO(verify) (no frames of the original): the fonts and colours; the title over the band's top; the names under the band, one under the other,
 * fading in (fadein per update, the next starts at nextalpha); idlecount updates after the last, each creature with an attack plays it, then its name
 * flies to the creature (towards targetx) and the creature plays its death; a creature's place is x, 195 - 100 + y; '#' in a name (the file's accented
 * letter) drawn as 'e'; a page fades out before the next; columns spread across the band. */
#define CR_MAXP 16
#define CR_CREATURE_Y 20     /* ours, TODO(verify): a creature at x, CR_CREATURE_Y + y (unclipped; its feet near the band's floor) */
#define CR_MAXE 8
#define CR_MAXC 8
#define CR_ROWS 6
typedef struct { char name[48], pam[40], attack[16]; float x, y, targetx; int prio, fadein, nextalpha; PamAnim *anim; float alpha, nx, ny; int phase, t; } CrEntry;
typedef struct { char title[48], bgpam[24], frame[16], bgimage[64]; int y, idle, fadein, nextalpha, ne, nc, rows[CR_MAXC]; CrEntry e[CR_MAXE]; char col[CR_MAXC][CR_ROWS][28]; } CrPage;
static struct { int n, page, phase, t, view_y, view_h, done; float title_a, page_a; CrPage *p; PamAnim *bg; char bg_key[64]; } g_cr;
/* g_cr_on is declared in battle.inc */

static const Image *eng_image_file(const char *path) {   /* an image by its file path (as GetImage paths are kept: the key is the path) */
    int i = img_slot(path, -1); EImg *e = i >= 0 ? img_get(i) : NULL;
    return e && e->state == 1 ? &e->img : NULL;
}
static int cr_attr(const char *tag, const char *name, char *out, int n) {       /* name="value" inside one tag */
    char pat[40]; snprintf(pat, sizeof pat, " %s=\"", name);
    const char *s = strstr(tag, pat), *end = strchr(tag, '>');
    out[0] = 0;
    if (!s || (end && s > end)) return 0;
    s += strlen(pat);
    int k = 0; while (*s && *s != '"' && k < n - 1) { out[k++] = *s == '#' ? 'e' : *s; s++; }
    out[k] = 0;
    return 1;
}
static int cr_num(const char *tag, const char *name, int def) { char b[24]; return cr_attr(tag, name, b, sizeof b) ? atoi(b) : def; }
static int credits_load(void) {
    size_t len = 0; char *d = (char *)vm_readfile("data/credits.xml", &len);
    if (!d) { eng_log("credits: data/credits.xml not found"); return -1; }
    char *x = (char *)malloc(len + 1); if (!x) { free(d); return -1; }
    memcpy(x, d, len); x[len] = 0; free(d);
    for (char *c = x; (c = strstr(c, "<!--")) != NULL; ) { char *e = strstr(c, "-->"); if (!e) { *c = 0; break; } memset(c, ' ', (size_t)(e + 3 - c)); }   /* drop the comments */
    free(g_cr.p); g_cr.p = (CrPage *)calloc(CR_MAXP, sizeof(CrPage)); g_cr.n = 0;
    if (!g_cr.p) { free(x); return -1; }
    for (char *c = x; (c = strstr(c, "<Credit>")) != NULL && g_cr.n < CR_MAXP; ) {
        char *end = strstr(c, "</Credit>"); if (!end) break; *end = 0;
        CrPage *p = &g_cr.p[g_cr.n++];
        char *st = strstr(c, "<Settings");
        if (st) {
            cr_attr(st, "title", p->title, sizeof p->title); cr_attr(st, "bgpam", p->bgpam, sizeof p->bgpam); cr_attr(st, "frame", p->frame, sizeof p->frame);
            cr_attr(st, "bgimage", p->bgimage, sizeof p->bgimage);
            p->y = cr_num(st, "y", 185); p->idle = cr_num(st, "idlecount", 100); p->fadein = cr_num(st, "fadein", 2); p->nextalpha = cr_num(st, "nextalpha", 200);
        }
        for (char *col = c; (col = strstr(col, "<Column>")) != NULL && p->nc < CR_MAXC; ) {
            char *ce = strstr(col, "</Column>"); if (!ce) break;
            int r = 0;
            for (char *en = col; (en = strstr(en, "<Entry")) != NULL && en < ce && r < CR_ROWS; en++) cr_attr(en, "value", p->col[p->nc][r++], sizeof p->col[0][0]);
            p->rows[p->nc++] = r; col = ce;
        }
        if (!p->nc) for (char *en = c; (en = strstr(en, "<Entry")) != NULL && p->ne < CR_MAXE; en++) {
            CrEntry *e = &p->e[p->ne++];
            cr_attr(en, "name", e->name, sizeof e->name); cr_attr(en, "pam", e->pam, sizeof e->pam); cr_attr(en, "attack", e->attack, sizeof e->attack);
            e->x = (float)cr_num(en, "x", 400); e->y = (float)cr_num(en, "y", 100); e->targetx = (float)cr_num(en, "targetx", 400);
            e->prio = cr_num(en, "priority", 0); e->fadein = cr_num(en, "fadein", 2); e->nextalpha = cr_num(en, "nextalpha", 128);
        }
        c = end + 1;
    }
    free(x);
    eng_log("credits: %d pages from data/credits.xml", g_cr.n);
    return g_cr.n > 0 ? 0 : -1;
}
static void cr_free_page(void) {
    if (g_cr.bg) { pam_anim_free(g_cr.bg); g_cr.bg = NULL; }
    if (g_cr.page < g_cr.n) for (int i = 0; i < g_cr.p[g_cr.page].ne; i++) { CrEntry *e = &g_cr.p[g_cr.page].e[i]; if (e->anim) { pam_anim_free(e->anim); e->anim = NULL; } }
}
enum { CR_TEXT, CR_IDLE, CR_FIGHT, CR_OUT };
static void cr_enter(int page) {
    g_cr.page = page; g_cr.phase = CR_TEXT; g_cr.t = 0; g_cr.title_a = 0; g_cr.page_a = 255;
    if (page >= g_cr.n) return;
    CrPage *p = &g_cr.p[page]; char err[200], path[96];
    if (p->bgpam[0]) {
        snprintf(path, sizeof path, "images/pam/%s.pam", p->bgpam);
        if ((g_cr.bg = pam_anim_load(path, NULL, NULL, err, sizeof err)) != NULL) { if (p->frame[0]) pam_anim_play(g_cr.bg, p->frame); }
        else eng_log("credits: Unable to load credits pam: %s (%s)", path, err);
    }
    for (int i = 0; i < p->ne; i++) {
        CrEntry *e = &p->e[i];
        e->alpha = 0; e->phase = 0; e->t = 0; e->nx = 400; e->ny = (float)(430 + 26 * i);
        if (!e->pam[0]) continue;
        snprintf(path, sizeof path, "images/pam/%s.pam", e->pam);
        if ((e->anim = pam_anim_load(path, NULL, NULL, err, sizeof err)) != NULL) pam_anim_play(e->anim, "idle");
        else eng_log("credits: Unable to load creature pam: %s (%s)", path, err);
    }
    eng_log("credits: page %d \"%s\" (%d names%s)", page + 1, p->title, p->ne ? p->ne : 0, p->nc ? ", columns" : "");
}
static int credits_start(void) {
    if (!g_cr.p && credits_load() != 0) return -1;
    g_cr.view_y = 195 + 107; g_cr.view_h = 1; g_cr.done = 0; g_cr_closing = 0;
    cr_enter(0);
    g_cr_on = 1;
    char p[64];
    if (music_path(78, p, sizeof p) && eng_audio_on) audio_music_play(p, 1.0, 1);
    eng_log("credits: start (music %s)", music_path(78, p, sizeof p) ? p : "?");
    return 0;
}
static int g_cr_menu;          /* the credits from the main menu's Options (not the game's end): they end back on the menu, no curtain, no engine restart */
static void credits_end(const char *how) {
    cr_free_page();
    if (g_cr_menu) { g_cr_menu = 0; g_cr_on = 0; g_cr.done = 1; eng_log("credits: %s; back to the main menu (from Options)", how); eng_music_menu(); return; }
    g_cr_on = 0; g_cr.done = 1; g_cr_closing = 1;
    eng_log("credits: %s; back to the main menu", how);
    quit_to_main_menu("the credits");
}
static int cr_label_over(PamAnim *a, const char *label) { return !a || a->stopped || !a->label || strcmp(a->label, label) != 0; }
static void cr_tick(void) {                           /* one 1/100 s update */
    if (g_cr.view_y > 195) { g_cr.view_y--; g_cr.view_h += 2; if (g_cr.view_y <= 195) { g_cr.view_y = 195; g_cr.view_h = 215; } }
    if (g_cr.page >= g_cr.n) { credits_end("the credits are over"); return; }
    CrPage *p = &g_cr.p[g_cr.page];
    if (g_cr.bg) pam_anim_tick(g_cr.bg);
    for (int i = 0; i < p->ne; i++) if (p->e[i].anim) pam_anim_tick(p->e[i].anim);
    g_cr.t++;
    switch (g_cr.phase) {
    case CR_TEXT: {                                   /* the title, then each name (or column name) fades in; the next at the previous one's nextalpha */
        if (g_cr.title_a < 255) g_cr.title_a += p->fadein > 0 ? p->fadein : 2;
        if (g_cr.title_a > 255) g_cr.title_a = 255;
        float prev = g_cr.title_a; int prev_next = p->nextalpha, all = g_cr.title_a >= 255;
        int nnames = p->nc ? 0 : p->ne;
        for (int c = 0; p->nc && c < p->nc; c++) nnames += p->rows[c];
        for (int i = 0; i < nnames; i++) {
            float *a = p->nc ? &p->e[0].alpha : &p->e[i].alpha;     /* columns: one shared fade (below) */
            if (p->nc) break;
            if (prev >= prev_next && *a < 255) { *a += p->e[i].fadein > 0 ? p->e[i].fadein : 2; if (*a > 255) *a = 255; }
            if (*a < 255) all = 0;
            prev = *a; prev_next = p->e[i].nextalpha;
        }
        if (p->nc) { if (g_cr.title_a >= p->nextalpha && p->e[0].alpha < 255) p->e[0].alpha += 2; if (p->e[0].alpha > 255) p->e[0].alpha = 255; all = all && p->e[0].alpha >= 255; }
        if (all) { g_cr.phase = CR_IDLE; g_cr.t = 0; }
        break; }
    case CR_IDLE:
        if (g_cr.t >= p->idle) {
            g_cr.phase = p->ne && !p->nc ? CR_FIGHT : CR_OUT; g_cr.t = 0;
            for (int i = 0; i < p->ne && !p->nc; i++) { CrEntry *e = &p->e[i]; e->phase = 1; e->t = 0; if (e->anim && e->attack[0] && !pam_anim_play(e->anim, e->attack)) e->attack[0] = 0; }
        }
        break;
    case CR_FIGHT: {                                  /* each creature attacks (if it has an attack), its name flies at it, it dies */
        int busy = 0;
        for (int i = 0; i < p->ne; i++) {
            CrEntry *e = &p->e[i]; e->t++;
            if (e->phase == 1) {                      /* the attack */
                if (!e->attack[0] || cr_label_over(e->anim, e->attack) || e->t > 400) { e->phase = 2; e->t = 0; }
            } else if (e->phase == 2) {               /* the name flies to the creature */
                float tx = e->targetx, ty = (float)(CR_CREATURE_Y + e->y + 220), dx = tx - e->nx, dy = ty - e->ny, dist = sqrtf(dx * dx + dy * dy);
                if (dist < 12) { e->phase = 3; e->t = 0; if (e->anim) pam_anim_play(e->anim, "death"); }
                else { e->nx += dx / dist * 10; e->ny += dy / dist * 10; }
            } else if (e->phase == 3) {               /* the name fades, the creature dies */
                e->alpha -= 8; if (e->alpha < 0) e->alpha = 0;
                if ((cr_label_over(e->anim, "death") && e->alpha <= 0) || e->t > 400) e->phase = 4;
            }
            if (e->phase < 4) busy = 1;
        }
        if (!busy) { g_cr.phase = CR_OUT; g_cr.t = 0; }
        break; }
    case CR_OUT:                                      /* the page fades out, then the next */
        g_cr.page_a -= 5;
        if (g_cr.page_a <= 0) { cr_free_page(); cr_enter(g_cr.page + 1); }
        break;
    }
}
static int credits_update(double dt) {
    static double acc;
    battle_curtain_tick(dt);
    eng_audio_tick(dt);
    acc += dt;
    int n = 0;
    while (acc >= 0.01 && n < 6 && g_cr_on) { acc -= 0.01; cr_tick(); n++; }
    if (acc > 0.05) acc = 0;
    return n;
}
static void cr_text(Painter *pt, const char *font, const char *s, int cx, int base, Rgba col, float alpha) {
    if (alpha <= 0) return;
    col.a = (unsigned char)(alpha > 255 ? 255 : alpha);
    hof_text(pt, font, s, cx, base, 0, col);
}
static void credits_draw(Painter *pt) {
    if (!pt) return;
    pt->fill(pt, 0, 0, 800, 600, (Rgba){0, 0, 0, 255});
    const Image *bn = eng_image("IMAGE_BANNER_CREDITS", NULL, NULL);
    if (bn) pt->blit(pt, "IMAGE_BANNER_CREDITS", bn, 0, 0, bn->w, bn->h, (800 - bn->w) / 2, 112, NULL);
    if (g_cr.page < g_cr.n) {
        CrPage *p = &g_cr.p[g_cr.page];
        float pa = g_cr.page_a < 0 ? 0 : g_cr.page_a;
        if (pt->clip) pt->clip(pt, 0, g_cr.view_y, 800, g_cr.view_h);
        if (g_cr.bg) { pam_anim_set_color(g_cr.bg, 255, 255, 255, (int)pa); pam_anim_draw(g_cr.bg, pt, 0, (float)p->y, NULL); }
        else if (p->bgimage[0]) {
            char id[80]; snprintf(id, sizeof id, "%s", p->bgimage);
            const Image *im = eng_image_file(id);
            if (im) { GfxQuad q; memset(&q, 0, sizeof q); q.sw = im->w; q.sh = im->h; q.dx = 0; q.dy = (float)p->y; q.dw = (float)im->w; q.dh = (float)im->h;
                      q.r = q.g = q.b = 255; q.a = (unsigned char)pa; q.blend = GFX_BLEND_ALPHA; if (pt->draw_quad) pt->draw_quad(pt, id, im, &q); }
        }
        if (p->nc) {                                  /* the columns, across the band */
            float a = p->e[0].alpha * pa / 255;
            for (int c = 0; c < p->nc; c++) for (int r = 0; r < p->rows[c]; r++)
                cr_text(pt, "FONT_MEDIUM_BOLD", p->col[c][r], 800 * (2 * c + 1) / (2 * p->nc), 195 + 37 + 30 * r, (Rgba){255, 255, 255, 255}, a);
        }
        if (pt->clip) pt->clip(pt, 0, 0, 0, 0);
        /* the creatures, by priority (higher on top) */
        for (int pr = -1; pr <= 9; pr++) for (int i = 0; i < p->ne; i++) {
            CrEntry *e = &p->e[i];
            if (!e->anim || (pr < 9 ? e->prio != pr && !(pr == -1 && e->prio < 0) : e->prio <= 8)) continue;
            if (pr == -1 && e->prio >= 0) continue;
            float a = e->alpha > 255 ? 255 : e->alpha;
            if (e->phase >= 1) a = 255;
            pam_anim_set_color(e->anim, 255, 255, 255, (int)(a * pa / 255));
            pam_anim_draw(e->anim, pt, e->x, (float)CR_CREATURE_Y + e->y, NULL);
        }
        cr_text(pt, "FONT_LARGE_OUTLINE", p->title, 400, 190, (Rgba){255, 220, 60, 255}, g_cr.title_a * pa / 255);
        for (int i = 0; !p->nc && i < p->ne; i++) {
            CrEntry *e = &p->e[i];
            cr_text(pt, "FONT_LARGE", e->name, (int)e->nx, (int)e->ny, (Rgba){255, 255, 255, 255}, e->alpha * pa / 255);
        }
    }
    hof_text(pt, "FONT_MEDIUM", eng_text("click_skip", "(Tap to skip)"), 400, 534, 0, (Rgba){160, 160, 160, 255});
    curtain_draw(pt);
}
static void credits_input(void) { if (g_cr_on && !g_quitting) credits_end("skipped (a click)"); }

/* the Options' Credits button (on the main menu): the same credits, hosted by the menu loop */
int eng_menu_credits_start(void) { if (credits_start() != 0) return -1; g_cr_menu = 1; return 0; }
int eng_menu_credits_active(void) { return g_cr_on && g_cr_menu; }
void eng_menu_credits_tick(double dt) {
    static double acc;
    acc += dt;
    int n = 0;
    while (acc >= 0.01 && n < 6 && g_cr_on) { acc -= 0.01; cr_tick(); n++; }
    if (acc > 0.05) acc = 0;
}
void eng_menu_credits_draw(struct Painter *pt) { if (g_cr_on && g_cr_menu) credits_draw(pt); }
void eng_menu_credits_input(void) { if (g_cr_on && g_cr_menu) credits_input(); }
