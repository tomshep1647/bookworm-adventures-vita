/* tooltip.inc - tooltips and arrow hints (included into engine.c after options.inc; the owner asked for both, 2026-12-06).
 *
 * Tooltips: gCApp:MakeTooltip() objects (C++ in the exe). The scripts give them lines (AddText; SetupTooltipText strips the '#' marks), an anchor (SetXY/SetX/
 * SetY), a hover region (SetActivationRegion, GetActivationRegion, SlideActivationRegion(dx)), a delay in 1/100 s (SetDisplayDelay) and Enable/Disable/Hide.
 * Users: the potions (Lex.lua), the XP bar, both health bars, status-effect icons, gem tiles (Tile.lua), the chapter's mini-map, mini-game prizes.
 * Shown when the pointer rests on the region for the delay: the mouse on the PC; on the Vita (no hover with touch) the D-pad cursor's tile or the focused
 * potion. Options "Disable tooltips" hides them. The box is ours (no tooltip art in the pak, the C++ drew it): IMAGE_HINT_ARROW_BOX nine-sliced, white text,
 * '#'-marked parts in yellow, above-right of the anchor, kept on screen. TODO(verify) against the original's look.
 *
 * Arrow hints (drawn by minigame.inc's ah_* since T43, now in the battle and on the map too): gArrowHintManager:AddArrowHint(id, closeable) objects (the tutorial's and the game's one-time hints: Lex's low health and potions, the XP bar,
 * the first gem tile, the idle Attack hint, the map, the mini-games). A short text (SetShortText) in the box under the "Hint!" title, "(mouse over for
 * details...)" (an exe string) when it has more lines (AddText; shown as a tooltip while the pointer is over the box or its AddOverSpot region), the arrow
 * (IMAGE_HINT_ARROW_<DIR>, its tip at SetXY) with a pulsing glow (SetPulseValues(speed, min, max, ...): the glow's alpha). A click on a closeable hint (or
 * R on the pad: the newest) closes it: its SetCallback("obj:Method") runs and the hint goes. DeleteArrowHint / DeleteAllArrowHints / DontDrawArrowHints /
 * DisableArrowHints from the scripts. Layout ours, TODO(verify). */

/* ---- shared: the text of a tooltip or hint, kept on the object (hidden fields) ---- */
static Value tt_get(Value o, const char *k) { return o.t == T_TABLE ? table_gets(o.v.h, k) : NILV; }
static double tt_num(Value o, const char *k, double d) { Value v = tt_get(o, k); return v.t == T_NUM ? v.v.n : d; }
static void tt_set(Value o, const char *k, Value v) { if (o.t == T_TABLE) table_sets(L, o.v.h, k, v); }
static Value tt_lines(Value o) {
    Value t = tt_get(o, "__tt_lines");
    if (t.t != T_TABLE) { t = vtab(vm_newtable()); tt_set(o, "__tt_lines", t); }
    return t;
}
static Value tip_list(void) {
    Value t = table_gets(L->registry, "eng_tips");
    if (t.t != T_TABLE) { t = vtab(vm_newtable()); table_sets(L, L->registry, "eng_tips", t); }
    return t;
}
static void tip_track(Value o) { if (o.t == T_TABLE) table_set(L, tip_list().v.h, o, vbool(1)); }
static int t_ClearText(VM *Lx, Value *a, int n) { (void)Lx; if (n > 0) tt_set(a[0], "__tt_lines", vtab(vm_newtable())); return 0; }
static int t_AddText(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 2 || a[1].t != T_STR) return 0;
    Value t = tt_lines(a[0]);
    table_set(L, t.v.h, vnum(table_len(t.v.h)), a[1]);
    return 0;
}
static int t_SetShortText(VM *Lx, Value *a, int n) { (void)Lx; if (n > 1) tt_set(a[0], "__tt_short", a[1]); return 0; }
static int t_SetXY(VM *Lx, Value *a, int n) { (void)Lx; if (n > 2) { tt_set(a[0], "__tt_x", a[1]); tt_set(a[0], "__tt_y", a[2]); } return 0; }
static int t_SetX(VM *Lx, Value *a, int n) { (void)Lx; if (n > 1) tt_set(a[0], "__tt_x", a[1]); return 0; }
static int t_SetY(VM *Lx, Value *a, int n) { (void)Lx; if (n > 1) tt_set(a[0], "__tt_y", a[1]); return 0; }
static int t_SetActivationRegion(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 5) return 0;
    tt_set(a[0], "__tt_rx", a[1]); tt_set(a[0], "__tt_ry", a[2]); tt_set(a[0], "__tt_rw", a[3]); tt_set(a[0], "__tt_rh", a[4]);
    tip_track(a[0]);
    return 0;
}
static int t_GetActivationRegion(VM *Lx, Value *a, int n) {
    (void)Lx; (void)n;
    L->rbuf[0] = vnum(tt_num(a[0], "__tt_rx", 0)); L->rbuf[1] = vnum(tt_num(a[0], "__tt_ry", 0));
    L->rbuf[2] = vnum(tt_num(a[0], "__tt_rw", 0)); L->rbuf[3] = vnum(tt_num(a[0], "__tt_rh", 0));
    return 4;
}
static int t_SlideActivationRegion(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 2 || a[1].t != T_NUM) return 0;
    tt_set(a[0], "__tt_rx", vnum(tt_num(a[0], "__tt_rx", 0) + a[1].v.n));
    tt_set(a[0], "__tt_x", vnum(tt_num(a[0], "__tt_x", 0) + a[1].v.n));
    return 0;
}
static int t_SetDisplayDelay(VM *Lx, Value *a, int n) { (void)Lx; if (n > 1) tt_set(a[0], "__tt_delay", a[1]); return 0; }
static int t_Enable(VM *Lx, Value *a, int n) { (void)Lx; if (n > 0) { tt_set(a[0], "__tt_off", vbool(0)); tip_track(a[0]); } return 0; }
static int t_Disable(VM *Lx, Value *a, int n) { (void)Lx; if (n > 0) tt_set(a[0], "__tt_off", vbool(1)); return 0; }
static Value g_tip_shown;            /* the tooltip under the pointer (rooted: eng_tip_shown) */
static double g_tip_hover;           /* seconds the pointer has rested on it */
static int t_Hide(VM *Lx, Value *a, int n) { (void)Lx; if (n > 0 && g_tip_shown.t == T_TABLE && a[0].t == T_TABLE && g_tip_shown.v.h == a[0].v.h) g_tip_hover = 0; return 0; }
static int a_RemoveTooltip(VM *Lx, Value *a, int n) { (void)Lx; if (n > 1 && a[1].t == T_TABLE) table_set(L, tip_list().v.h, a[1], NILV); return 0; }

/* ---- the pointer: the mouse (PC), or on the Vita the pad's tile / potion ---- */
int eng_tip_pointer = 1;             /* the host: 1 while the pointer is a mouse (hover exists), 0 after a touch (the Vita) */
static int tip_point(int *x, int *y) {
    int ix, iy;
    if (g_item_focus >= 0 && item_slot(g_item_focus, &ix, &iy)) { *x = ix + 32; *y = iy + 32; return 1; }
    if (g_focus == 0 && g_cursor >= 0 && !g_cur_hidden) { double cx, cy; cell_xy(g_cursor, &cx, &cy); *x = (int)cx + 25; *y = (int)cy + 25; return 1; }
    if (eng_tip_pointer && g_mx >= 0) { *x = g_mx; *y = g_my; return 1; }
    return 0;
}
static int tip_contains(Value o, int x, int y) {
    double rx = tt_num(o, "__tt_rx", 0), ry = tt_num(o, "__tt_ry", 0), rw = tt_num(o, "__tt_rw", 0), rh = tt_num(o, "__tt_rh", 0);
    return rw > 0 && rh > 0 && x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static EFont *tip_font(Value fv) { if (fv.t != T_TABLE) fv = global_v("FONT_SMALL"); return fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL; }
/* one line with its '#' marks: the parts between a pair drawn yellow */
static int tip_line_w(EFont *f, const char *s) { char b[256]; int o = 0; for (; *s && o < 255; s++) if (*s != '#') b[o++] = *s; b[o] = 0; return font_string_width(&f->font, b); }
static void tip_line(Painter *pt, EFont *f, const char *s, int x, int base, Rgba ink, Rgba hi, int alpha) {
    char seg[256]; int o = 0, on = 0;
    for (const char *p = s;; p++) {
        if (*p == '#' || !*p || o >= 255) {
            seg[o] = 0;
            if (o) { Rgba c = on ? hi : ink; c.a = (unsigned char)alpha; PTextCtx t = {pt, c, g_man.res[f->res].id, &f->font}; font_draw(&f->font, seg, x, base, ptext_blit, &t); x += font_string_width(&f->font, seg); }
            o = 0;
            if (!*p) break;
            if (*p == '#') on = !on;
            continue;
        }
        seg[o++] = *p;
    }
}
/* word-wrapped lines of a long text into out (at most max lines of 255) */
static int tip_wrap(EFont *f, const char *s, int w, char out[][256], int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ') s++;
        int len = (int)strlen(s), cut = len;
        if (tip_line_w(f, s) > w) {
            cut = 0;
            for (int i = 1; i <= len && i < 255; i++) { if (s[i] == ' ' || !s[i]) { char b[256]; snprintf(b, sizeof b, "%.*s", i, s); if (tip_line_w(f, b) <= w) cut = i; else break; } }
            if (cut == 0) cut = len < 255 ? len : 255;
        }
        snprintf(out[n++], 256, "%.*s", cut, s);
        s += cut;
    }
    return n;
}
static void tip_box(Painter *pt, Value lines, Value fontv, int ax, int ay) {      /* a tooltip box with its lines, bottom-left at the anchor */
    EFont *f = tip_font(fontv);
    if (!f || lines.t != T_TABLE) return;
    char wr[24][256]; int nw = 0, w = 0;
    for (int i = 0; i < table_len(lines.v.h) && nw < 24; i++) {
        Value s = table_get(lines.v.h, vnum(i));
        if (s.t == T_STR) nw += tip_wrap(f, s.v.s->s, 300, wr + nw, 24 - nw);
    }
    if (!nw) return;
    for (int i = 0; i < nw; i++) { int lw = tip_line_w(f, wr[i]); if (lw > w) w = lw; }
    int sp = font_line_spacing(&f->font), bw = w + 24, bh = nw * sp + 18;
    int x = ax, y = ay - bh;
    if (x + bw > 795) x = 795 - bw;
    if (x < 5) x = 5;
    if (y < 5) y = 5;
    if (y + bh > 595) y = 595 - bh;
    draw_nine(pt, "IMAGE_HINT_ARROW_BOX", x, y, bw, bh);
    for (int i = 0; i < nw; i++) tip_line(pt, f, wr[i], x + 12, y + 9 + i * sp + font_ascent(&f->font), (Rgba){255, 255, 255, 255}, (Rgba){255, 214, 80, 255}, 255);
}
/* ---- each frame: which tooltip the pointer rests on; then drawn over the battle ---- */
static void tip_frame(double dt) {
    int x, y;
    Value best = NILV; double barea = 1e9;
    if (eng_options_tooltips() && tip_point(&x, &y)) {
        Value t = tip_list(), k = NILV, ok, ov;
        while (table_next(t.v.h, k, &ok, &ov)) {
            k = ok;
            if (ok.t != T_TABLE) continue;
            Value o = ok, off = tt_get(o, "__tt_off");
            if ((off.t == T_BOOL && off.v.b) || !tip_contains(o, x, y) || table_len(tt_lines(o).v.h) == 0) continue;
            double area = tt_num(o, "__tt_rw", 0) * tt_num(o, "__tt_rh", 0);
            if (area < barea) { barea = area; best = o; }
        }
    }
    if (best.t == T_TABLE && g_tip_shown.t == T_TABLE && best.v.h == g_tip_shown.v.h) g_tip_hover += dt;
    else { g_tip_shown = best; g_tip_hover = 0; table_sets(L, L->registry, "eng_tip_shown", best); }
}
static void tip_draw(Painter *pt) {
    if (!pt || g_tip_shown.t != T_TABLE) return;
    if (g_tip_hover * 100 < tt_num(g_tip_shown, "__tt_delay", 50)) return;
    int ax, ay, px = 0, py = 0;
    tip_point(&px, &py);
    Value vx = tt_get(g_tip_shown, "__tt_x"), vy = tt_get(g_tip_shown, "__tt_y");
    if (vx.t == T_NUM && vy.t == T_NUM && (vx.v.n != 0 || vy.v.n != 0)) { ax = (int)vx.v.n; ay = (int)vy.v.n; }
    else { ax = px + 16; ay = py - 8; }
    tip_box(pt, tt_lines(g_tip_shown), NILV, ax, ay);
}
static void tip_reset(void) { g_tip_shown = NILV; g_tip_hover = 0; }

static void tip_register(void) {
    static const Reg tm[] = {{"ClearText", t_ClearText}, {"AddText", t_AddText}, {"SetShortText", t_SetShortText}, {"SetXY", t_SetXY}, {"SetX", t_SetX}, {"SetY", t_SetY},
                             {"SetActivationRegion", t_SetActivationRegion}, {"GetActivationRegion", t_GetActivationRegion}, {"SlideActivationRegion", t_SlideActivationRegion},
                             {"SetDisplayDelay", t_SetDisplayDelay}, {"Enable", t_Enable}, {"Disable", t_Disable}, {"Hide", t_Hide}, {NULL, NULL}};
    add_methods("Tooltip", tm);
    static const Reg am[] = {{"RemoveTooltip", a_RemoveTooltip}, {NULL, NULL}};
    add_methods("App", am);
}
