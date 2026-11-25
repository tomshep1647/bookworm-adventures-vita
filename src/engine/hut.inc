/* hut.inc - the mini-games menu ("the hut", the main menu's tent once Book 2 is done: profile UnlockedMiniGames). T43; included into engine.c after minigame.inc.
 * C++ in the original (no script draws it). Laid out by the game's data/layout_minihut.xml: IMAGE_MINIMENU_PLAIN_BG; Lex at (-165, -20) and Moxie at (570, 100)
 * (the same places MiniGame:DrawAboveTiles uses); a box (IMAGE_DIALOG nine-sliced) at 204,130 380x202 with IMAGE_MINIMENU_TITLE at (-25, -60) from it,
 * "Welcome back, <name>!" (FONT_LARGE, red) at the box's y + 70 and "Choose a mini-game to continue!" (FONT_MEDIUM, black) under it, both centred.
 * The buttons are not in the layout: one per main.MINIGAME_REG_TABLE entry (book1_init: Word Master, Letter Rip, Link 'n Spell; mImageStr, 3 cels) and
 * IMAGE_MINIMENU_BTN_MAINMENU (4 cels). Placed from the owner's frame (reference/native/Minigames/TentMenu.jpg, the whole 800x600 screen at 0.8 in a 640x480
 * video thumbnail: the background and the box's sides line up there), measured on the buttons' orange and the title's edges: the box and its contents sit 16 px
 * higher than the layout file says (box top 114, title 54), the box grows to y ~465; the games are stacked at x 248, tops 257 / 323 / 389 (step 66, from the buttons' bottom edges); Main
 * Menu is centred across the box's bottom edge (top 470). TODO(verify) to a pixel against a full-size frame.
 * A game: main.StartMinigameFromMainMenu(class) in a fresh engine behind the curtain (the host's Adventure path: eng_hut_picked, then eng_battle_start runs it);
 * its end: gCApp:UnlockedMiniGameComplete -> the curtain closes -> gMiniGame:Cleanup -> gCApp:DoHighScoreScreenFromMG (the high-score screen is not built:
 * logged) -> back to the hut (eng_minigame_back_to_hut). */
#define HUT_MAXG 4
static struct { int open, n, sel, down, picked; char cls[HUT_MAXG][32], img[HUT_MAXG][48]; PamAnim *lex, *moxie; } g_hut;
static int g_back_to_hut;
static char g_hof_after_cls[32];         /* T46: the game whose Hall of Fame page follows (hof.inc) */
int eng_hut_active(void) { return g_hut.open; }
#define HUT_BOX_Y 114          /* the owner's frame (the layout file: 130) */
#define HUT_BOX_H 382          /* the layout's 202, grown to hold the buttons: its bottom edge under Main Menu (the owner's frame, side by side) */
static void hut_btn_rect(int i, int *x, int *y, int *w, int *h) {
    if (i == g_hut.n) { *w = 244; *h = 52; *x = 400 - 122; *y = 474; return; }   /* Main Menu */
    *w = 290; *h = 64; *x = 248; *y = 257 + 66 * i;
}
static void hut_anims(void) {
    char err[200];
    if (!g_hut.lex && (g_hut.lex = pam_anim_load("images/pam/Lex.pam", NULL, NULL, err, sizeof err)) != NULL) pam_anim_play(g_hut.lex, "idle");
    if (!g_hut.moxie && (g_hut.moxie = pam_anim_load("images/pam/moxie.pam", NULL, NULL, err, sizeof err)) != NULL) pam_anim_play(g_hut.moxie, "idle");
}
int eng_hut_open(void) {
    Value t = global_v("MINIGAME_REG_TABLE");
    g_hut.n = 0;
    for (int i = 0; t.t == T_TABLE && i < table_len(t.v.h) && g_hut.n < HUT_MAXG - 1; i++) {
        Value e = table_get(t.v.h, vnum(i)), c = idx_get(e, "mClass"), im = idx_get(e, "mImageStr");
        if (c.t != T_STR || im.t != T_STR) continue;
        snprintf(g_hut.cls[g_hut.n], sizeof g_hut.cls[0], "%s", c.v.s->s); snprintf(g_hut.img[g_hut.n], sizeof g_hut.img[0], "%s", im.v.s->s); g_hut.n++;
    }
    if (g_hut.n == 0) { eng_log("hut: MINIGAME_REG_TABLE is empty"); return -1; }
    g_hut.open = 1; g_hut.sel = 0; g_hut.down = -1; g_hut.picked = 0; g_back_to_hut = 0;
    hut_anims();
    eng_log("hut: open (%d mini-games)", g_hut.n);
    return 0;
}
static void hut_close(void) {
    g_hut.open = 0;
    if (g_hut.lex) { pam_anim_free(g_hut.lex); g_hut.lex = NULL; }
    if (g_hut.moxie) { pam_anim_free(g_hut.moxie); g_hut.moxie = NULL; }
}
void eng_hut_update(double dt) { if (g_hut.open) { if (g_hut.lex) pam_anim_run(g_hut.lex, dt); if (g_hut.moxie) pam_anim_run(g_hut.moxie, dt); } }
void eng_hut_draw(Painter *pt) {
    if (!g_hut.open || !pt) return;
    const Image *bg = eng_image("IMAGE_MINIMENU_PLAIN_BG", NULL, NULL);
    if (bg) pt->blit(pt, "IMAGE_MINIMENU_PLAIN_BG", bg, 0, 0, bg->w, bg->h, 0, 0, NULL);
    if (g_hut.lex) pam_anim_draw(g_hut.lex, pt, -165, -20, NULL);
    if (g_hut.moxie) pam_anim_draw(g_hut.moxie, pt, 570, 100, NULL);
    draw_nine(pt, "IMAGE_DIALOG", 204, HUT_BOX_Y, 380, HUT_BOX_H);
    const Image *ti = eng_image("IMAGE_MINIMENU_TITLE", NULL, NULL);
    if (ti) pt->blit(pt, "IMAGE_MINIMENU_TITLE", ti, 0, 0, ti->w, ti->h, 204 - 25, HUT_BOX_Y - 60, NULL);
    char w[64]; snprintf(w, sizeof w, "Welcome back, %s!", g_um_cur >= 0 ? g_um[g_um_cur].name : "Lex");
    bm_text(pt, "FONT_MEDIUM", w, 400, 204, (Rgba){255, 0, 0, 255});        /* smaller and lower than the layout file says: the owner's frame */
    bm_text(pt, "FONT_SMALL", "Choose a mini-game to continue!", 400, 223, (Rgba){0, 0, 0, 255});
    for (int i = 0; i <= g_hut.n; i++) {
        int x, y, bw, bh; hut_btn_rect(i, &x, &y, &bw, &bh);
        int over = i == g_hut.sel || (g_mx >= x && g_mx < x + bw && g_my >= y && g_my < y + bh);
        if (i < g_hut.n) draw_cel(pt, g_hut.img[i], g_hut.down == i ? 2 : over ? 1 : 0, x, y);
        else draw_cel(pt, "IMAGE_MINIMENU_BTN_MAINMENU", g_hut.down == i ? 2 : over ? 1 : 0, x, y);
    }
}
static int hut_hit(int x, int y) {
    for (int i = 0; i <= g_hut.n; i++) { int bx, by, bw, bh; hut_btn_rect(i, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return i; }
    return -1;
}
static void hut_activate(int i) {
    if (i < 0 || i > g_hut.n) return;
    if (i == g_hut.n) { eng_log("hut: Main Menu"); hut_close(); return; }
    snprintf(g_unlocked_class, sizeof g_unlocked_class, "%s", g_hut.cls[i]);
    g_hut.picked = 1;
    eng_log("hut: %s picked (the curtain closes, a fresh engine runs it in unlocked mode)", g_unlocked_class);
    hut_close();
}
void eng_hut_mouse(int x, int y, int down) {
    g_mx = x; g_my = y;
    if (down < 0) return;                                     /* a move */
    int i = hut_hit(x, y);
    if (down) { g_hut.down = i; if (i >= 0) g_hut.sel = i; return; }
    if (i >= 0 && i == g_hut.down) hut_activate(i);
    g_hut.down = -1;
}
void eng_hut_key(int key) {
    int n = g_hut.n + 1;
    switch (key) {
    case GFX_KEY_LEFT: case GFX_KEY_UP: g_hut.sel = (g_hut.sel + n - 1) % n; break;
    case GFX_KEY_RIGHT: case GFX_KEY_DOWN: g_hut.sel = (g_hut.sel + 1) % n; break;
    case GFX_KEY_CROSS: case GFX_KEY_ENTER: case GFX_KEY_SPACE: hut_activate(g_hut.sel); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: eng_log("hut: back (Circle)"); hut_close(); break;
    default: break;
    }
}
int eng_hut_picked(void) { int p = g_hut.picked; g_hut.picked = 0; return p; }    /* once: the host closes the curtain and starts the game */
int eng_minigame_back_to_hut(void) { int b = g_back_to_hut; g_back_to_hut = 0; return b; }

/* unlocked mode: the start (from eng_battle_start) and the end */
static int hut_start_unlocked(void) {
    char cls[32]; snprintf(cls, sizeof cls, "%s", g_unlocked_class); g_unlocked_class[0] = 0;
    eng_log("battle: unlocked mini-game %s (main.StartMinigameFromMainMenu)", cls);
    Value f = idx_get(global_v("main"), "StartMinigameFromMainMenu"), a = vstr(vm_cstr(cls));
    if (f.t != T_LFUNC && f.t != T_CFUNC) { eng_log("FAIL: main.StartMinigameFromMainMenu missing"); return -1; }
    if (call_fn("main.StartMinigameFromMainMenu", f, &a, 1, NULL) < 0) return -1;
    return g_mg_on ? 0 : -1;
}
static int a_UnlockedMiniGameComplete(VM *Lx, Value *a, int n) {   /* the end scene's click in unlocked mode: as the adventure's, the curtain then gMiniGame:Cleanup */
    (void)Lx; (void)a; (void)n;
    snprintf(g_curtain_cb, sizeof g_curtain_cb, "gMiniGame:Cleanup");
    curtain_close();
    eng_log("mini-game: UnlockedMiniGameComplete: the curtain closes, then gMiniGame:Cleanup");
    return 0;
}
static int a_DoHighScoreScreenFromMG(VM *Lx, Value *a, int n) {   /* Cleanup in unlocked mode: the high-score screen (not built), then back to the hut */
    (void)Lx;
    const char *cls = str_arg(a, n, 1);
    eng_log("mini-game: DoHighScoreScreenFromMG(%s): the Hall of Fame's Mini-Games page next (T46)", cls ? cls : "?");
    snprintf(g_hof_after_cls, sizeof g_hof_after_cls, "%s", cls ? cls : "");
    for (int i = 0; i < g_mgn; i++) mg_delete(i);
    minigame_reset();
    g_back_to_hut = 1;
    g_quitting = 1;                                   /* the host's quit path: the main menu (then the hut) once the curtain is closed */
    return 0;
}
static void hut_register(void) {
    static const Reg app_m[] = {{"UnlockedMiniGameComplete", a_UnlockedMiniGameComplete}, {"DoHighScoreScreenFromMG", a_DoHighScoreScreenFromMG}, {NULL, NULL}};
    add_methods("App", app_m);
}
