/* sdialog.inc - the scripts' dialogs (included into engine.c after battle.inc; T43 step 1). docs/minigames.md.
 * gCApp:DoGenericDialog(title, text, callback, banner_image): one OK button; the callback ("obj:Method", "" for none) gets no arguments.
 *   Call sites: the mini-games' welcomes (banner IMAGE_DIALOG_BANNER_WELCOME), the battle's hints (IMAGE_DIALOG_BANNER_HOWTOPLAY).
 * gCApp:DoYesNoDialog(title, text, callback, flag): YES / NO; the callback gets clicked_yes (BookManager:MiniGamePromptCallback(self, clicked_yes)).
 *   The fourth argument is true on the map's "skip Moxie's mini-game?" and false on the mini-games' "display helpful tooltips?": TODO(verify) its meaning
 *   (perhaps which button is the default); not used.
 * The text carries "^RRGGBB^" colour codes and '\n' (drawn with the shared word wrap, ww_layout).
 * Drawn from the game's dialog parts as the battle menu is (IMAGE_DIALOG nine-sliced, IMAGE_DIALOG_BUTTON); the box grows with the text. The placement, fonts and
 * colours are ours, TODO(verify) against a frame of the original (NEEDS_HUMAN). The game keeps updating behind it; only the input goes to the dialog.
 * Pad (ours): Left/Right choose, Cross presses, Circle = NO (or OK). */
#define SD_W 460
#define SD_TEXT_W (SD_W - 90)
static struct { int active, yesno, sel, down, x, y, h, text_y; char title[96], cb[96], banner[64], ok_label[24]; char *text; } g_sd;

int sd_active(void) { return g_sd.active; }
static const char *sd_label(int i) { return g_sd.yesno ? (i == 0 ? "YES" : "NO") : g_sd.ok_label[0] ? g_sd.ok_label : "OK"; }
static int sd_count(void) { return g_sd.yesno ? 2 : 1; }
static EFont *sd_font(const char *id) { Value fv = global_v(id); return fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL; }
static void sd_layout(void) {
    EFont *f = sd_font("FONT_MEDIUM");
    int th = 0;
    if (f && g_sd.text) th = ww_height(&f->font, ww_count(&f->font, g_sd.text, SD_TEXT_W), font_line_spacing(&f->font));
    int title_h = g_sd.banner[0] && g_sd.title[0] ? 34 : 0;        /* a banner image on the ribbon: the title goes under it */
    g_sd.h = 80 + title_h + th + 30 + 40 + 30;
    if (g_sd.h > 560) g_sd.h = 560;
    g_sd.x = (800 - SD_W) / 2; g_sd.y = (600 - g_sd.h) / 2;
    g_sd.text_y = g_sd.y + 80 + title_h;
}
static void sd_button_rect(int i, int *x, int *y, int *w, int *h) {
    *w = 150; *h = 40; *y = g_sd.y + g_sd.h - 70;
    int n = sd_count(), gap = 30, total = n * *w + (n - 1) * gap;
    *x = 400 - total / 2 + i * (*w + gap);
}
static int sd_open(int yesno, Value *a, int n) {        /* a[0] = gCApp */
    const char *title = str_arg(a, n, 1), *text = str_arg(a, n, 2), *cb = str_arg(a, n, 3);
    free(g_sd.text);
    memset(&g_sd, 0, sizeof g_sd);
    g_sd.active = 1; g_sd.yesno = yesno; g_sd.down = -1; g_sd.sel = 0;
    snprintf(g_sd.title, sizeof g_sd.title, "%s", title ? title : "");
    snprintf(g_sd.cb, sizeof g_sd.cb, "%s", cb ? cb : "");
    g_sd.text = strdup(text ? text : "");
    if (!yesno && n > 4 && a[4].t == T_TABLE) {          /* the banner: an image object; its resource id */
        int id = hidden_id(a[4], "__img");
        EImg *e = img_get(id);
        if (e && e->res >= 0) snprintf(g_sd.banner, sizeof g_sd.banner, "%s", g_man.res[e->res].id);
    }
    sd_layout();
    eng_log("dialog: %s \"%s\" (callback %s%s%s)", yesno ? "DoYesNoDialog" : "DoGenericDialog", g_sd.title, g_sd.cb[0] ? g_sd.cb : "none",
            g_sd.banner[0] ? ", banner " : "", g_sd.banner);
    return 0;
}
static int a_DoGenericDialog(VM *Lx, Value *a, int n) { (void)Lx; return sd_open(0, a, n); }
/* T44: the Arena won. gCApp:DoArenaWinDialog(first_time, callback) (BattleEngine:UpdateTimedModeEndChapterState), then gCApp:SetArenaWinStats(time, potions,
 * words, level, average_length) right after (the stats arrive once the dialog is up). The ArenaWinDialog's text is the exe's own: "You've defeated Arena
 * Mode!", the 'Clips and Giggles' line the first time, five "^7d5732^Label: ^000000^value" lines, a Continue button; banner IMAGE_ARENA_WIN_BANNER.
 * Laid out as our other script dialogs (TODO(verify) against the original's frame). */
static char g_aw_stat[5][40]; static int g_aw_first, g_aw_on, g_aw_have;   /* the first win: no stats (UpdateTimedModeEndChapterState sends them only later wins) */
static void aw_text(void) {
    static const char *const lab[5] = {"Time To Clear", "Potions Left", "Words Spelled", "Final Level", "Average Word Length"};
    char t[900]; int o = 0;
    if (g_aw_first) o += snprintf(t + o, sizeof t - o, "^7d5732^By defeating Arena Mode you have unlocked the ^f15022^'Clips and Giggles'^7d5732^ feature. "
                                  "Click on the ^f15022^film reel ^7d5732^icon from the ^f15022^main menu!%s", g_aw_have ? "\n\n" : "");
    for (int i = 0; g_aw_have && i < 5 && o < (int)sizeof t - 80; i++) o += snprintf(t + o, sizeof t - o, "^7d5732^%s: ^000000^%s\n", lab[i], g_aw_stat[i]);
    free(g_sd.text); g_sd.text = strdup(t);
    sd_layout();
}
static int a_DoArenaWinDialog(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *cb = str_arg(a, n, 2);
    free(g_sd.text);
    memset(&g_sd, 0, sizeof g_sd);
    g_sd.active = 1; g_sd.down = -1;
    snprintf(g_sd.title, sizeof g_sd.title, "You've defeated Arena Mode!");
    snprintf(g_sd.cb, sizeof g_sd.cb, "%s", cb ? cb : "");
    snprintf(g_sd.banner, sizeof g_sd.banner, "IMAGE_ARENA_WIN_BANNER");
    snprintf(g_sd.ok_label, sizeof g_sd.ok_label, "Continue");
    g_aw_first = n > 1 && a[1].t == T_BOOL && a[1].v.b; g_aw_on = 1; g_aw_have = 0;
    if (table_gets(store(), "MediaPlayer").t == T_NIL) {      /* the first win opens Clips and Giggles: the exe's "_DefaultMP" / "Media player unlocked" (cheat.lua's
                                                              * _DefaultMP fills profile MediaPlayer with the films and songs; the menu shows the film reel) */
        Value f = global_v("_DefaultMP");
        if (f.t == T_LFUNC) { call_fn("_DefaultMP", f, NULL, 0, NULL); eng_log("arena: Clips and Giggles unlocked (_DefaultMP: profile MediaPlayer)"); }
    }
    aw_text();
    eng_log("arena: won (DoArenaWinDialog, first time %s, callback %s)", g_aw_first ? "yes" : "no", g_sd.cb);
    return 0;
}
static int a_SetArenaWinStats(VM *Lx, Value *a, int n) {
    (void)Lx;
    g_aw_have = 1;
    for (int i = 0; i < 5; i++) { const char *v = str_arg(a, n, i + 1); snprintf(g_aw_stat[i], sizeof g_aw_stat[i], "%s", v ? v : "?"); }
    eng_log("arena: the win's stats: time %s, potions %s, words %s, level %s, average length %s", g_aw_stat[0], g_aw_stat[1], g_aw_stat[2], g_aw_stat[3], g_aw_stat[4]);
    if (g_sd.active && g_aw_on) aw_text();
    return 0;
}
static int a_DoYesNoDialog(VM *Lx, Value *a, int n) { (void)Lx; return sd_open(1, a, n); }
static void sd_press(int i) {
    if (!g_sd.active || i < 0 || i >= sd_count()) return;
    char cb[96]; snprintf(cb, sizeof cb, "%s", g_sd.cb);
    int yes = g_sd.yesno && i == 0;
    eng_log("dialog: %s pressed", sd_label(i));
    g_sd.active = 0; free(g_sd.text); g_sd.text = NULL; g_aw_on = 0;
    if (cb[0]) { Value v = vbool(yes); call_named(cb, g_sd.yesno ? &v : NULL, g_sd.yesno ? 1 : 0); }   /* after closing: the callback may open another */
}
static int sd_hit(int x, int y) {
    for (int i = 0; i < sd_count(); i++) { int bx, by, bw, bh; sd_button_rect(i, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return i; }
    return -1;
}
void sd_mouse(int x, int y, int down) {
    int h = sd_hit(x, y);
    if (down) { g_sd.down = h; if (h >= 0) g_sd.sel = h; return; }
    if (h >= 0 && h == g_sd.down) sd_press(h);
    g_sd.down = -1;
}
void sd_key(int key) {
    if (key == GFX_KEY_LEFT || key == GFX_KEY_RIGHT) { if (g_sd.yesno) g_sd.sel = 1 - g_sd.sel; }
    else if (key == GFX_KEY_CROSS || key == GFX_KEY_ENTER || key == GFX_KEY_SPACE) sd_press(g_sd.sel);
    else if (key == GFX_KEY_CIRCLE) sd_press(sd_count() - 1);
}
void sd_draw(Painter *pt) {
    if (!g_sd.active) return;
    draw_nine(pt, "IMAGE_DIALOG", g_sd.x, g_sd.y, SD_W, g_sd.h);
    const Image *bi = g_sd.banner[0] ? eng_image(g_sd.banner, NULL, NULL) : NULL;
    Rgba ink = {70, 45, 10, 255};
    if (bi) {
        pt->blit(pt, g_sd.banner, bi, 0, 0, bi->w, bi->h, 400 - bi->w / 2, g_sd.y + 38 - bi->h / 2, NULL);
        if (g_sd.title[0]) bm_text(pt, "FONT_LARGE", g_sd.title, 400, g_sd.y + 92, ink);
    } else if (g_sd.title[0]) bm_text(pt, "FONT_LARGE", g_sd.title, 400, g_sd.y + 38, (Rgba){255, 240, 200, 255});
    EFont *f = sd_font("FONT_MEDIUM");
    if (f && g_sd.text) {
        EGfx *gx = SCREEN_GX_PTR();
        WWCtx c; memset(&c, 0, sizeof c);
        c.gx = gx; c.st = &gx->st[gx->depth]; c.f = &f->font; c.fid = g_man.res[f->res].id; c.col = (Rgba){0, 0, 0, 255};
        Painter *keep = g_pt; g_pt = pt;
        ww_layout(&c, g_sd.text, 400 - SD_TEXT_W / 2, g_sd.text_y, SD_TEXT_W, font_line_spacing(&f->font), 0, 1);
        g_pt = keep;
    }
    for (int i = 0; i < sd_count(); i++) {
        int bx, by, bw, bh; sd_button_rect(i, &bx, &by, &bw, &bh);
        int over = i == g_sd.sel || (g_mx >= bx && g_mx < bx + bw && g_my >= by && g_my < by + bh);
        draw_button3(pt, "IMAGE_DIALOG_BUTTON", g_sd.down == i ? 2 : over ? 1 : 0, bx, by, bw);
        bm_text(pt, "FONT_LARGE", sd_label(i), bx + bw / 2, by + bh / 2, (Rgba){0, 0, 0, 255});
    }
}
