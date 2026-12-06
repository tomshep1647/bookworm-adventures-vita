/* options.inc - the Options dialog (T36), included by engine.c after battle.inc (it uses draw_nine, draw_button3, piece, bm_text).
 *
 * The C++ OptionsDialog (exe strings, in order: "Music Volume", "Sound Effects", "Fullscreen", "Custom Cursors", "Extra Effects", "Show Letter Values",
 * "Disable tooltips"; the buttons "Credits" and "Close"). Layout measured on the owner's frame reference/native/options.png (800x600): the box (IMAGE_DIALOG,
 * nine-sliced) over x 177..622, its ribbon with IMAGE_DIALOG_BANNER_OPTIONS centred at (400,127); labels at x 202, sliders (IMAGE_SLIDER_TRACK stretched
 * x 342..597, IMAGE_SLIDER_THUMB) centred at y 210 and 242; IMAGE_DIALOG_DIVIDER_TOP at y 266 and _BOT at y 417; checkboxes (IMAGE_DIALOG_CHECKBOX: left
 * half off, right half on) centred at x 213 / 405 on rows y 305, 346, 389, labels 21 px right of the box's centre; IMAGE_DIALOG_BUTTON "Credits" x 195..392 and
 * "Close" x 410..610 at y 440..472. TODO(verify) the fonts (FONT_LARGE for labels and buttons, as the battle menu) and the divider art's extent.
 *
 * What each option does here:
 *  - Music Volume / Sound Effects: the mixer's volumes (audio_set_volumes). Defaults 0.7 / 1.0 (the mixer's own). TODO(verify) the original's defaults.
 *  - Show Letter Values: the tile pips. The scripts read gCApp:CanShowTilePips() when TileEngine is made and the exe calls gTileEngine:SetShowTilePips(v)
 *    (both exe strings; TileEngine.lua sets mShowTilePips from them, Tile.lua draws the pips only when it is set).
 *  - Disable tooltips: saved; tooltips are not drawn yet (gCApp:MakeTooltip returns a placeholder), so it has no effect so far.
 *  - Fullscreen: ours, relabelled "Widescreen" (the owner, 2026-12-01): the 800x600 picture 15% wider than 4:3 (GFX_WIDESCREEN_PCT), thinner bars
 *    (gfx_set_stretch; the host reads eng_options_widescreen each frame). Saved as "wide".
 *  - 3-D Acceleration: ours, relabelled "Extra Effects" (the owner, 2026-12-06; on by default): a scramble animation, gem glints, a shake when Lex takes a
 *    heart or more (battle.inc "extra effects"). Saved as "fx".
 *  - Custom Cursors: PC-only. Kept where the frame has them, greyed and not selectable (ours).
 *  - Credits: the credits (credits.inc) over the main menu, back to it at their end or on a click; greyed in the battle menu's Options (ours).
 * Saved to eng_options_file ("music 0.70" lines) on Close; read at eng_boot. Pad: up/down moves, left/right changes a slider (or moves between the buttons),
 * Cross toggles / presses, Circle closes. Touch / mouse: drag a slider, tap a box or a button. */
const char *eng_options_file;
static struct { double music, sfx; int pips, notips, wide, fx; } g_opt = {0.7, 1.0, 1, 0, 0, 1};
static int g_opt_open, g_opt_sel, g_opt_drag = -1, g_opt_down = -1, g_opt_loaded;
static char g_opt_from[32];
enum { OPT_MUSIC, OPT_SFX, OPT_FULLSCREEN, OPT_CURSORS, OPT_3D, OPT_PIPS, OPT_NOTIPS, OPT_CREDITS, OPT_CLOSE, OPT_N };
static const char *const opt_label[OPT_N] = {"Music Volume", "Sound Effects", "Widescreen", "Custom Cursors", "3-D Acceleration", "Show Letter Values",
                                             "Disable tooltips", "Credits", "Close"};
static int opt_enabled(int i) { return !(i == OPT_CURSORS || (i == OPT_CREDITS && strcmp(g_opt_from, "the main menu") != 0)); }   /* Credits: from the main menu only (ours) */
static const int OPT_CB_X[OPT_N] = {0, 0, 213, 405, 213, 405, 213}, OPT_CB_Y[OPT_N] = {0, 0, 305, 305, 346, 346, 389};
#define OPT_TRACK_X 342
#define OPT_TRACK_W 255
static int opt_slider_y(int i) { return i == OPT_MUSIC ? 210 : 242; }

static void opt_apply(void) {
    if (eng_audio_on) audio_set_volumes(g_opt.sfx, g_opt.music);
}
static void opt_load(void) {
    g_opt_loaded = 1;
    if (eng_options_file) {
        FILE *f = fopen(eng_options_file, "r");
        if (f) {
            char k[32]; double v; int n = 0;
            while (fscanf(f, "%31s %lf", k, &v) == 2) {
                if (!strcmp(k, "music")) g_opt.music = v < 0 ? 0 : v > 1 ? 1 : v;
                else if (!strcmp(k, "sfx")) g_opt.sfx = v < 0 ? 0 : v > 1 ? 1 : v;
                else if (!strcmp(k, "pips")) g_opt.pips = v != 0;
                else if (!strcmp(k, "notips")) g_opt.notips = v != 0;
                else if (!strcmp(k, "wide")) g_opt.wide = v != 0;
                else if (!strcmp(k, "fx")) g_opt.fx = v != 0;
                n++;
            }
            fclose(f);
            eng_log("options: read %s (%d values): music %.2f, sound %.2f, letter values %s, tooltips %s, widescreen %s", eng_options_file, n, g_opt.music, g_opt.sfx,
                    g_opt.pips ? "shown" : "hidden", g_opt.notips ? "off" : "on", g_opt.wide ? "on" : "off");
        } else eng_log("options: %s not found, the defaults", eng_options_file);
    }
    opt_apply();
}
static void opt_save(void) {
    if (!eng_options_file) return;
    FILE *f = fopen(eng_options_file, "w");
    if (!f) { eng_log("options: cannot write %s", eng_options_file); return; }
    fprintf(f, "music %.3f\nsfx %.3f\npips %d\nnotips %d\nwide %d\nfx %d\n", g_opt.music, g_opt.sfx, g_opt.pips, g_opt.notips, g_opt.wide, g_opt.fx);
    fclose(f);
    eng_log("options: saved (music %.2f, sound %.2f, letter values %s, tooltips %s, widescreen %s, extra effects %s)", g_opt.music, g_opt.sfx, g_opt.pips ? "shown" : "hidden",
            g_opt.notips ? "off" : "on", g_opt.wide ? "on" : "off", g_opt.fx ? "on" : "off");
}
static int c_CanShowTilePips(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; if (!g_opt_loaded) opt_load(); return vm_ret(L, vbool(g_opt.pips)); }
int eng_options_show_pips(void) { if (!g_opt_loaded) opt_load(); return g_opt.pips; }
int eng_options_fx(void) { if (!g_opt_loaded) opt_load(); return g_opt.fx; }
int eng_options_widescreen(void) { if (!g_opt_loaded) opt_load(); return g_opt.wide; }
int eng_options_tooltips(void) { if (!g_opt_loaded) opt_load(); return !g_opt.notips; }

int eng_options_active(void) { return g_opt_open; }
void eng_options_open(const char *from) {
    if (!g_opt_loaded) opt_load();
    g_opt_open = 1; g_opt_sel = OPT_CLOSE; g_opt_drag = g_opt_down = -1;
    snprintf(g_opt_from, sizeof g_opt_from, "%s", from ? from : "?");
    eng_log("options: open (from %s)", g_opt_from);
}
static void opt_close(void) { g_opt_open = 0; opt_save(); eng_log("options: closed (back to %s)", g_opt_from); }
static void opt_toggle(int i) {
    if (i == OPT_PIPS) {
        g_opt.pips = !g_opt.pips;
        Value te = global_v("gTileEngine");
        if (te.t == T_TABLE && idx_get(te, "SetShowTilePips").t == T_LFUNC) { Value v = vbool(g_opt.pips); call_global_m("gTileEngine", "SetShowTilePips", &v, 1, NULL); }
        eng_log("options: letter values %s", g_opt.pips ? "shown" : "hidden");
    } else if (i == OPT_FULLSCREEN) { g_opt.wide = !g_opt.wide; eng_log("options: widescreen (stretched) %s", g_opt.wide ? "on" : "off");
    } else if (i == OPT_3D) { g_opt.fx = !g_opt.fx; eng_log("options: extra effects %s", g_opt.fx ? "on" : "off");
    } else if (i == OPT_NOTIPS) { g_opt.notips = !g_opt.notips; eng_log("options: tooltips %s (not drawn yet in this build)", g_opt.notips ? "off" : "on"); }
}
static void opt_set_slider(int i, double v) {
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    if (i == OPT_MUSIC) g_opt.music = v; else g_opt.sfx = v;
    opt_apply();
}
static void opt_activate(int i) {
    if (i < 0 || i >= OPT_N || !opt_enabled(i)) { if (i == OPT_CREDITS) eng_log("options: Credits only from the main menu"); return; }
    if (i == OPT_CLOSE) opt_close();
    else if (i == OPT_CREDITS) { opt_close(); if (eng_menu_credits_start() != 0) eng_log("options: the credits could not start"); }
    else if (i == OPT_PIPS || i == OPT_NOTIPS || i == OPT_FULLSCREEN || i == OPT_3D) opt_toggle(i);
}
static void opt_button_rect(int i, int *x, int *y, int *w, int *h) { *y = 434; *h = 40; *w = 200; *x = i == OPT_CREDITS ? 194 : 410; }
static int opt_hit(int x, int y) {
    for (int i = OPT_MUSIC; i <= OPT_SFX; i++) if (x >= OPT_TRACK_X - 6 && x < OPT_TRACK_X + OPT_TRACK_W + 6 && y >= opt_slider_y(i) - 16 && y < opt_slider_y(i) + 16) return i;
    for (int i = OPT_FULLSCREEN; i <= OPT_NOTIPS; i++)    /* the box and its label (about 170 px) */
        if (x >= OPT_CB_X[i] - 17 && x < OPT_CB_X[i] + 175 && y >= OPT_CB_Y[i] - 17 && y < OPT_CB_Y[i] + 17) return i;
    for (int i = OPT_CREDITS; i <= OPT_CLOSE; i++) { int bx, by, bw, bh; opt_button_rect(i, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return i; }
    return -1;
}
static double opt_value_at(int x) { return (double)(x - OPT_TRACK_X - 15) / (OPT_TRACK_W - 30); }
void eng_options_mouse(int x, int y, int down) {           /* down: 1 press, 0 release, -1 move */
    if (!g_opt_open) return;
    if (x != GFX_TOUCH_NONE) { g_mx = x; g_my = y; }
    if (down == -1) { if (g_opt_drag >= 0 && x != GFX_TOUCH_NONE) opt_set_slider(g_opt_drag, opt_value_at(x)); return; }
    if (down == 1) {
        int i = opt_hit(x, y);
        g_opt_down = i;
        if (i >= 0 && opt_enabled(i)) g_opt_sel = i;
        if (i == OPT_MUSIC || i == OPT_SFX) { g_opt_drag = i; opt_set_slider(i, opt_value_at(x)); }
        return;
    }
    int i = x == GFX_TOUCH_NONE ? g_opt_down : opt_hit(x, y);
    if (g_opt_drag >= 0) {
        eng_log("options: %s %.2f", opt_label[g_opt_drag], g_opt_drag == OPT_MUSIC ? g_opt.music : g_opt.sfx);
        if (g_opt_drag == OPT_SFX) eng_play_sound("SOUND_TILE_SELECT");   /* hear the new level (ours; TODO(verify) the original's sound) */
        g_opt_drag = -1;
    } else if (i >= 0 && i == g_opt_down) opt_activate(i);
    g_opt_down = -1;
}
void eng_options_key(int key) {
    if (!g_opt_open) return;
    static const int order[] = {OPT_MUSIC, OPT_SFX, OPT_PIPS, OPT_NOTIPS, OPT_CLOSE};   /* the pad visits what can change */
    int n = (int)(sizeof order / sizeof order[0]), k = 0;
    while (k < n && order[k] != g_opt_sel) k++;
    if (k == n) k = n - 1;
    switch (key) {
    case GFX_KEY_UP: g_opt_sel = order[(k + n - 1) % n]; break;
    case GFX_KEY_DOWN: g_opt_sel = order[(k + 1) % n]; break;
    case GFX_KEY_LEFT: case GFX_KEY_RIGHT:
        if (g_opt_sel == OPT_MUSIC || g_opt_sel == OPT_SFX) {
            double v = (g_opt_sel == OPT_MUSIC ? g_opt.music : g_opt.sfx) + (key == GFX_KEY_RIGHT ? 0.1 : -0.1);
            opt_set_slider(g_opt_sel, (double)(int)(v * 10 + 0.5) / 10);
            if (g_opt_sel == OPT_SFX) eng_play_sound("SOUND_TILE_SELECT");
            eng_log("options: %s %.1f", opt_label[g_opt_sel], g_opt_sel == OPT_MUSIC ? g_opt.music : g_opt.sfx);
        }
        break;
    case GFX_KEY_CROSS: case GFX_KEY_SPACE: case GFX_KEY_ENTER: opt_activate(g_opt_sel); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: case GFX_KEY_BACKSPACE: opt_close(); break;
    default: break;
    }
}
static void opt_text_left(Painter *pt, const char *font, const char *s, int x, int cy, Rgba col) {
    Value fv = global_v(font); EFont *f = fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL;
    if (!f) return;
    PTextCtx t = {pt, col, g_man.res[f->res].id, &f->font};
    font_draw(&f->font, s, x, cy + font_ascent(&f->font) / 2 - 1, ptext_blit, &t);
}
static void opt_blit_centred(Painter *pt, const char *id, int cx, int cy) {
    const Image *im = eng_image(id, NULL, NULL);
    if (im) pt->blit(pt, id, im, 0, 0, im->w, im->h, cx - im->w / 2, cy - im->h / 2, NULL);
}
void eng_options_draw(struct Painter *pt) {
    if (!g_opt_open) return;
    draw_nine(pt, "IMAGE_DIALOG", 172, 100, 456, 382);
    opt_blit_centred(pt, "IMAGE_DIALOG_BANNER_OPTIONS", 400, 127);
    opt_blit_centred(pt, "IMAGE_DIALOG_DIVIDER_TOP", 400, 266);
    opt_blit_centred(pt, "IMAGE_DIALOG_DIVIDER_BOT", 400, 417);
    const Rgba ink = {26, 18, 8, 255}, grey = {120, 105, 80, 255}, sel = {150, 20, 10, 255};
    for (int i = OPT_MUSIC; i <= OPT_SFX; i++) {
        int y = opt_slider_y(i);
        opt_text_left(pt, "FONT_LARGE", opt_label[i], 202, y, i == g_opt_sel ? sel : ink);
        draw_button3(pt, "IMAGE_SLIDER_TRACK", 0, OPT_TRACK_X, y - 16, OPT_TRACK_W);
        double v = i == OPT_MUSIC ? g_opt.music : g_opt.sfx;
        const Image *th = eng_image("IMAGE_SLIDER_THUMB", NULL, NULL);
        if (th) pt->blit(pt, "IMAGE_SLIDER_THUMB", th, 0, 0, th->w, th->h, OPT_TRACK_X + (int)(v * (OPT_TRACK_W - th->w) + 0.5), y - th->h / 2, NULL);
    }
    const Image *cb = eng_image("IMAGE_DIALOG_CHECKBOX", NULL, NULL);
    for (int i = OPT_FULLSCREEN; i <= OPT_NOTIPS; i++) {
        int on = (i == OPT_PIPS && g_opt.pips) || (i == OPT_NOTIPS && g_opt.notips) || (i == OPT_FULLSCREEN && g_opt.wide) || (i == OPT_3D && g_opt.fx), cw = cb ? cb->w / 2 : 0;
        if (cb) pt->blit(pt, "IMAGE_DIALOG_CHECKBOX", cb, on ? cw : 0, 0, cw, cb->h, OPT_CB_X[i] - cw / 2, OPT_CB_Y[i] - cb->h / 2, NULL);
        opt_text_left(pt, "FONT_LARGE", opt_label[i], OPT_CB_X[i] + 21, OPT_CB_Y[i], !opt_enabled(i) ? grey : i == g_opt_sel ? sel : ink);
    }
    for (int i = OPT_CREDITS; i <= OPT_CLOSE; i++) {
        int bx, by, bw, bh; opt_button_rect(i, &bx, &by, &bw, &bh);
        int en = opt_enabled(i), over = i == g_opt_sel || (g_mx >= bx && g_mx < bx + bw && g_my >= by && g_my < by + bh);
        draw_button3(pt, "IMAGE_DIALOG_BUTTON", !en ? 3 : g_opt_down == i ? 2 : over ? 1 : 0, bx, by, bw);
        bm_text(pt, "FONT_LARGE_OUTLINE", opt_label[i], bx + bw / 2, by + bh / 2, en ? (Rgba){255, 255, 255, 255} : (Rgba){150, 150, 130, 255});   /* Cooper with its own outline, as the frame */
    }
}
