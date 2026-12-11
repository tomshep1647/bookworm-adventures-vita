/* statsbook.inc - the Tome of Knowledge (T45): the C++ StatsBook widget around the scripts' StatsBook (scripts/StatsBook.lua), from the main menu's
 * tome. Included by engine.c after users.inc (uses battle.inc's new_cobj, create_linked, call_m, g_screen_g, new_graphics, draw helpers).
 *
 * Evidence: StatsBook.lua is a linked class (AddedToManager(from_game, bestiary, media_player) fills the list through its CObj: ClearList, AddLine(name,
 * false), AddSecondaryLine(name, area), SelectIndex, ResetSlider, GetNumLines, ListClicked(0, idx, clicks), SetLayoutFile, SetRedString, SetIconIndex,
 * PlaySWF, PlayMusic; the C++ calls back its ListClicked(idx), MouseDown/Up/Move/Drag, Update, Draw(g, select_idx)). The script draws the right-hand
 * page itself (DrawBestiary: the creature's pam, IMAGE_TOK_TITLE, the four counts at x 325, the skills and the lore). What the C++ drew comes from
 * data/layout_bestiary.xml (MAIN at x 51, 698x587, IMAGE_SB_BGX; the list 280x289 at +25,+97 with the IMAGE_SB_CHARACTER / IMAGE_SB_AREA headers at
 * +25,+72 and +250,+72; the left stats box (IMAGE_UI_BOOK_END_STATS_BOX, 320x150 at +25,+385) with IMAGE_SB_CHARS_SEEN / _TREASURES / _GEMS / _SECRETS at
 * +5,+15/45/75/105 inside it; the portrait backdrop IMAGE_SB_STAGEBG at +365,+75; the right stats box 290x176 at +375 under the portrait (nudge -6); the
 * Continue button 244x52 centred under MAIN (nudge -40)). Ours, TODO(verify) against a frame (an open question): the list's font, colours and row height,
 * the highlight (IMAGE_SB_HILIGHT_BAR) and the scroll arrows' places, the Continue button's art (IMAGE_SB_BUTTON_MENU, 4 cels) and label, the pad. */
#define SB_MAXLINES 256
#define SB_X 51
static struct { char name[48], area[16]; } g_sb_line[SB_MAXLINES];
static int g_sb_open, g_sb_n, g_sb_sel, g_sb_top, g_sb_down = -1, g_sb_btn_over;
static Value g_sb_c;                                     /* the CObj (kept in the registry: eng_sb_c) */
static int g_sb_timed, g_sb_from_game, g_sb_mp;          /* g_sb_mp: Clips and Giggles (media_player true: data/layout_mp.xml) */                   /* T44: the Arena's scoreboard (bestiary false: data/layout_timed.xml), opened from the battle */
static const int SB_LIST_X = SB_X + 25, SB_LIST_Y = 97, SB_LIST_W = 280, SB_LIST_H = 289, SB_ROW = 18;
static int sb_rows(void) { return SB_LIST_H / SB_ROW; }
static Value sb_obj(void) { Value t = global_v("gLinkedObjectTable"); return t.t == T_TABLE && g_sb_c.t == T_TABLE ? table_get(t.v.h, g_sb_c) : NILV; }
static int sb_line_of(const char *name) { for (int i = 0; i < g_sb_n; i++) if (!strcmp(g_sb_line[i].name, name)) return i; return -1; }
static void sb_scroll_to(int i) {
    if (i < g_sb_top) g_sb_top = i;
    if (i >= g_sb_top + sb_rows()) g_sb_top = i - sb_rows() + 1;
    if (g_sb_top < 0) g_sb_top = 0;
}
static int sb_select(int i, int clicks) {                 /* the list's click: the row, then the script's ListClicked(idx) */
    if (i < 0 || i >= g_sb_n) return 0;
    g_sb_sel = i; sb_scroll_to(i);
    Value o = sb_obj(), idx = vnum(i);
    (void)clicks;
    if (o.t == T_TABLE) call_m(o, "ListClicked", &idx, 1, NULL);
    return 1;
}
/* the CObj side */
static int c_SB_ClearList(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; g_sb_n = 0; g_sb_sel = 0; g_sb_top = 0; return 0; }
static int c_SB_AddLine(VM *Lx, Value *a, int n) {
    (void)Lx; const char *s = str_arg(a, n, 1);
    if (s && g_sb_n < SB_MAXLINES) { snprintf(g_sb_line[g_sb_n].name, sizeof g_sb_line[0].name, "%s", s); g_sb_line[g_sb_n].area[0] = 0; g_sb_n++; }
    return 0;
}
static int c_SB_AddSecondaryLine(VM *Lx, Value *a, int n) {
    (void)Lx; const char *s = str_arg(a, n, 1), *t = str_arg(a, n, 2);
    int i = s ? sb_line_of(s) : -1;
    if (i >= 0 && t) snprintf(g_sb_line[i].area, sizeof g_sb_line[0].area, "%s", t);
    return 0;
}
/* highlight only, no ListClicked: TODO(verify) (A6); the timed-mode list calls ListClicked itself after filling, a hint that SelectIndex alone did not */
static int c_SB_SelectIndex(VM *Lx, Value *a, int n) { (void)Lx; int i = (int)num_arg(a, n, 1, 0); if (i >= 0 && i < SB_MAXLINES) { g_sb_sel = i; sb_scroll_to(i); } return 0; }
static int c_SB_ResetSlider(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; g_sb_top = 0; return 0; }
static int c_SB_GetNumLines(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vnum(g_sb_n)); }
static int c_SB_ListClicked(VM *Lx, Value *a, int n) { (void)Lx; sb_select((int)num_arg(a, n, 2, 0), (int)num_arg(a, n, 3, 1)); return 0; }
static int c_SB_SetLayoutFile(VM *Lx, Value *a, int n) { (void)Lx; const char *s = str_arg(a, n, 1); eng_log("tome: layout %s", s ? s : "?"); return 0; }
static int c_SB_PlaySWF(VM *Lx, Value *a, int n); static int c_SB_PlayMusic(VM *Lx, Value *a, int n); static int a_PlayCutScene(VM *Lx, Value *a, int n);
static void sb_register(void) {
    static const Reg m[] = {{"ClearList", c_SB_ClearList}, {"AddLine", c_SB_AddLine}, {"AddSecondaryLine", c_SB_AddSecondaryLine}, {"SelectIndex", c_SB_SelectIndex},
                            {"ResetSlider", c_SB_ResetSlider}, {"GetNumLines", c_SB_GetNumLines}, {"ListClicked", c_SB_ListClicked}, {"SetLayoutFile", c_SB_SetLayoutFile},
                            {"Bounce", c_noop}, {"SetRedString", c_noop}, {"SetIconIndex", c_noop}, {"PlaySWF", c_SB_PlaySWF}, {"PlayMusic", c_SB_PlayMusic}, {NULL, NULL}};
    add_methods("CObj", m);
}

int eng_tome_active(void) { return g_sb_open; }
static int sb_open3(int from_game, int bestiary, int mp);
static int sb_open(int from_game, int bestiary) { return sb_open3(from_game, bestiary, 0); }
static int sb_open3(int from_game, int bestiary, int mp) {
    if (g_sb_open) return 0;
    sb_register();
    ensure_class("StatsBook", "scripts/StatsBook.lua");
    g_sb_c = new_cobj("StatsBook");
    table_sets(L, L->registry, "eng_sb_c", g_sb_c);
    if (create_linked("StatsBook", g_sb_c) < 0) { eng_log("tome: CreateLinkedObject(StatsBook) failed"); return -1; }
    Value o = sb_obj();
    if (o.t != T_TABLE) { eng_log("tome: no StatsBook object"); return -1; }
    g_sb_timed = !bestiary && !mp; g_sb_from_game = from_game; g_sb_mp = mp;
    Value args[3] = {vbool(from_game), vbool(bestiary), vbool(mp)};      /* the Tome: from_game false, bestiary true, media_player false */
    if (call_m(o, "AddedToManager", args, 3, NULL) < 0) { eng_log("tome: AddedToManager failed"); return -1; }
    g_sb_open = 1; g_sb_down = -1;
    /* the Tome opened with row 0 highlighted and an empty page (the script only calls SelectIndex(0); the timed list calls ListClicked itself): its page now
     * (ours, the owner remembered the empty page as a bug). Not for the media player: a click there plays the item. */
    if (bestiary && !mp && g_sb_n > 0) sb_select(g_sb_sel, 1);
    eng_log("%s: open (%d lines, row %d selected)", g_sb_mp ? "clips and giggles" : g_sb_timed ? "arena scoreboard" : "tome", g_sb_n, g_sb_sel);
    return 0;
}
int eng_tome_open(void) { return sb_open(0, 1); }
/* Clips and Giggles (the main menu's film reel): the StatsBook as the media player (StatsBook:RehupMediaPlayer lists profile MediaPlayer's films, then its
 * songs, the Credits Theme last; a click: MPListClicked -> CObj:PlaySWF(path) or CObj:PlayMusic(song position)). The exe played the film inside the frame
 * (IMAGE_MP_FRAME); ours plays it full screen through the host's cutscene player, then the list again. TODO(verify) against the original. */
int eng_mp_open(void) { return sb_open3(0, 0, 1); }
static int g_sb_music_changed;
static int c_SB_PlaySWF(VM *Lx, Value *a, int n) {
    const char *s = str_arg(a, n, 1);
    if (!s) return 0;
    eng_log("clips and giggles: the film %s", s);
    Value args[2] = {NILV, vstr(vm_cstr(s))};
    return a_PlayCutScene(Lx, args, 2);          /* cutscene.inc: the host plays it (no callback) */
}
static int c_SB_PlayMusic(VM *Lx, Value *a, int n) {
    if (n < 2 || a[1].t != T_NUM) return 0;
    Value args[4] = {NILV, a[1], vnum(0.01), vbool(1)};
    g_sb_music_changed = 1;
    eng_log("clips and giggles: the song at position %g", a[1].v.n);
    return a_PlaySong(Lx, args, 4);
}
/* T44: gCApp:AddStatsBook(from_game, bestiary, media_player): BattleEngine opens the Arena's scoreboard with (true, false, false) when the Arena ends
 * (Lex died, or ArenaCompleteDialogCallback after the last boss); Continue goes back to the main menu (TODO(verify): the original's way out). */
static int a_AddStatsBook(VM *Lx, Value *a, int n) {
    (void)Lx;
    int from_game = n > 1 && a[1].t == T_BOOL && a[1].v.b, bestiary = n > 2 && a[2].t == T_BOOL && a[2].v.b;
    sb_open(from_game, bestiary);
    return 0;
}
static void sb_close(void) {
    Value o = sb_obj();
    if (o.t == T_TABLE && idx_get(o, "Destructor").t == T_LFUNC) call_m(o, "Destructor", NULL, 0, NULL);
    Value t = global_v("gLinkedObjectTable");
    if (t.t == T_TABLE && g_sb_c.t == T_TABLE) table_set(L, t.v.h, g_sb_c, NILV);
    table_sets(L, L->registry, "eng_sb_c", NILV);
    g_sb_c = NILV; g_sb_open = 0;
    eng_log("%s: closed", g_sb_mp ? "clips and giggles" : g_sb_timed ? "arena scoreboard" : "tome");
    if (g_sb_mp && g_sb_music_changed) { g_sb_music_changed = 0; eng_music_menu(); }   /* the menu's own song again */
    if (g_sb_from_game) { g_sb_from_game = 0; quit_to_main_menu("the Arena's scoreboard"); }
}
void eng_tome_update(void) { if (g_sb_open) { Value o = sb_obj(); if (o.t == T_TABLE) call_m(o, "Update", NULL, 0, NULL); } }
static void sb_button_rect(int *x, int *y, int *w, int *h) { *w = 244; *h = 52; *x = SB_X + (698 - 244) / 2; *y = 587 - 40; }
static int sb_hit_row(int x, int y) {
    if (x < SB_LIST_X || x >= SB_LIST_X + SB_LIST_W || y < SB_LIST_Y || y >= SB_LIST_Y + sb_rows() * SB_ROW) return -1;
    int i = g_sb_top + (y - SB_LIST_Y) / SB_ROW;
    return i < g_sb_n ? i : -1;
}
void eng_tome_mouse(int x, int y, int down) {        /* down: 1 press, 0 release, -1 move */
    if (!g_sb_open) return;
    if (x != GFX_TOUCH_NONE) { g_mx = x; g_my = y; }
    int bx, by, bw, bh; sb_button_rect(&bx, &by, &bw, &bh);
    int on_btn = x >= bx && x < bx + bw && y >= by && y < by + bh;
    Value o = sb_obj(), args[3] = {vnum(x), vnum(y), vnum(1)};
    if (down == -1) { g_sb_btn_over = on_btn; if (o.t == T_TABLE && x != GFX_TOUCH_NONE) call_m(o, "MouseMove", args, 2, NULL); return; }
    if (down == 1 && x >= SB_LIST_X + SB_LIST_W && x < SB_LIST_X + SB_LIST_W + 36 && y >= SB_LIST_Y && y < SB_LIST_Y + SB_LIST_H) {   /* the arrows: a page */
        int upper = y < SB_LIST_Y + SB_LIST_H / 2;
        g_sb_top += upper ? -sb_rows() : sb_rows();
        if (g_sb_top > g_sb_n - sb_rows()) g_sb_top = g_sb_n - sb_rows();
        if (g_sb_top < 0) g_sb_top = 0;
        return;
    }
    if (down == 1) {
        g_sb_down = on_btn ? 1000 : sb_hit_row(x, y);
        if (g_sb_down >= 0 && g_sb_down < 1000) sb_select(g_sb_down, 1);
        else if (g_sb_down < 0 && o.t == T_TABLE && x != GFX_TOUCH_NONE) call_m(o, "MouseDown", args, 3, NULL);   /* the sort headers, the portrait */
        return;
    }
    if (g_sb_down == 1000 && on_btn) sb_close();
    else if (o.t == T_TABLE && x != GFX_TOUCH_NONE) call_m(o, "MouseUp", args, 3, NULL);
    g_sb_down = -1;
}
void eng_tome_key(int key) {
    if (!g_sb_open) return;
    if (g_sb_mp) {          /* Clips and Giggles on the pad (ours): Up/Down move the highlight only (a click plays the item: a film would start on every step), Cross plays it, Circle leaves */
        switch (key) {
        case GFX_KEY_UP: if (g_sb_sel > 0) { g_sb_sel--; sb_scroll_to(g_sb_sel); } break;
        case GFX_KEY_DOWN: if (g_sb_sel < g_sb_n - 1) { g_sb_sel++; sb_scroll_to(g_sb_sel); } break;
        case GFX_KEY_CROSS: case GFX_KEY_ENTER: case GFX_KEY_SPACE: sb_select(g_sb_sel, 1); break;
        case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: case GFX_KEY_BACKSPACE: sb_close(); break;
        default: break;
        }
        return;
    }
    switch (key) {
    case GFX_KEY_UP: sb_select(g_sb_sel > 0 ? g_sb_sel - 1 : 0, 1); break;
    case GFX_KEY_DOWN: sb_select(g_sb_sel < g_sb_n - 1 ? g_sb_sel + 1 : g_sb_sel, 1); break;
    case GFX_KEY_LEFT: sb_select(g_sb_sel - sb_rows() > 0 ? g_sb_sel - sb_rows() : 0, 1); break;               /* a page (ours) */
    case GFX_KEY_RIGHT: sb_select(g_sb_sel + sb_rows() < g_sb_n ? g_sb_sel + sb_rows() : g_sb_n - 1, 1); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: case GFX_KEY_BACKSPACE: case GFX_KEY_CROSS: case GFX_KEY_ENTER: sb_close(); break;   /* Continue */
    default: break;
    }
}
static void sb_img(Painter *pt, const char *id, int x, int y) { const Image *im = eng_image(id, NULL, NULL); if (im) pt->blit(pt, id, im, 0, 0, im->w, im->h, x, y, NULL); }
static void sb_box(Value g, int x, int y, int w, int h) {   /* the stats box through the Graphics object (DrawImageBox: corners kept, the rest tiled) */
    Value args[5] = {vnum(x), vnum(y), vnum(w), vnum(h), global_v("IMAGE_UI_BOOK_END_STATS_BOX")};
    call_m(g, "DrawImageBox", args, 5, NULL);
}
void eng_tome_draw(struct Painter *pt) {
    if (!g_sb_open) return;
    Painter *real = g_pt; g_pt = pt;
    if (g_screen_g.t != T_TABLE) { g_screen_g = new_graphics(-1); table_sets(L, L->registry, "eng_screen_g", g_screen_g); }
    Value g = g_screen_g;
    pt->fill(pt, 0, 0, 800, 600, (Rgba){0, 0, 0, 255});
    sb_img(pt, "IMAGE_SB_BGX", SB_X, 0);
    if (g_sb_mp) sb_img(pt, "IMAGE_MP_CLIPS", SB_X + 25, 74);     /* data/layout_mp.xml: the CLIPS header; the script draws IMAGE_MP_TITLE and the frame */
    else if (g_sb_timed) {                                   /* data/layout_timed.xml: the GAME OVER title in 151,7 405x46 (centred), ENEMY and TIME headers */
        const Image *go = eng_image("IMAGE_SB_GAMEOVER", NULL, NULL);
        if (go) sb_img(pt, "IMAGE_SB_GAMEOVER", SB_X + 151 + (405 - go->w) / 2, 7 + (46 - go->h) / 2);
        sb_img(pt, "IMAGE_SB_ENEMY", SB_X + 25, 72);
        sb_img(pt, "IMAGE_SB_TIME", SB_X + 250, 72);
    } else {
        sb_img(pt, "IMAGE_SB_CHARACTER", SB_X + 25, 72);
        sb_img(pt, "IMAGE_SB_AREA", SB_X + 250, 72);
    }
    /* the list */
    const Image *hl = eng_image("IMAGE_SB_HILIGHT_BAR", NULL, NULL);
    for (int r = 0; r < sb_rows() && g_sb_top + r < g_sb_n; r++) {
        int i = g_sb_top + r, y = SB_LIST_Y + r * SB_ROW;
        if (i == g_sb_sel && hl) {
            GfxQuad q; memset(&q, 0, sizeof q);
            q.sw = hl->w; q.sh = hl->h; q.dx = (float)SB_LIST_X; q.dy = (float)y; q.dw = (float)SB_LIST_W; q.dh = (float)SB_ROW;
            q.r = q.g = q.b = q.a = 255; q.blend = GFX_BLEND_ALPHA;
            pt->draw_quad(pt, "IMAGE_SB_HILIGHT_BAR", hl, &q);
        }
        Rgba col = i == g_sb_sel ? (Rgba){20, 10, 0, 255} : (Rgba){60, 40, 15, 255};
        opt_text_left(pt, "FONT_MEDIUM", g_sb_line[i].name, SB_LIST_X + 4, y + SB_ROW / 2, col);
        if (g_sb_line[i].area[0]) opt_text_left(pt, "FONT_MEDIUM", g_sb_line[i].area, SB_X + 250 + 4, y + SB_ROW / 2, col);
    }
    {   /* the scroll arrows (4 cels: normal, over, down, disabled), just right of the list (ours: over the list they covered the AREA header) */
        int cols = 4, rows = 1; const Image *up = eng_image("IMAGE_SB_SCROLL_UP", &cols, &rows), *dn = eng_image("IMAGE_SB_SCROLL_DOWN", NULL, NULL);
        if (up && dn && cols > 0) {
            int cw = up->w / cols, more_up = g_sb_top > 0, more_dn = g_sb_top + sb_rows() < g_sb_n;
            pt->blit(pt, "IMAGE_SB_SCROLL_UP", up, (more_up ? 0 : 3) * cw, 0, cw, up->h, SB_LIST_X + SB_LIST_W + 2, SB_LIST_Y, NULL);
            pt->blit(pt, "IMAGE_SB_SCROLL_DOWN", dn, (more_dn ? 0 : 3) * cw, 0, cw, dn->h, SB_LIST_X + SB_LIST_W + 2, SB_LIST_Y + sb_rows() * SB_ROW - dn->h, NULL);
        }
    }
    /* the stats boxes and the portrait's backdrop */
    sb_box(g, SB_X + 25, 385, 320, 150);
    if (g_sb_mp) sb_box(g, SB_X + 375, 75 + 295 - 6, 290, 176);    /* layout_mp.xml: the portrait hidden, the right box under its place */
    else if (g_sb_timed) {                                   /* layout_timed.xml: TOTAL TIME and BEST WORDS inside the box at +10,+10 / +10,+40; the portrait at 365,75;
                                                         * the right box under it with "Time to Defeat:", "Best Time:", "Bonuses:" (FONT_LARGE, black, at +50, 10/30/70) */
        sb_img(pt, "IMAGE_SB_TOTAL_TIME", SB_X + 35, 395); sb_img(pt, "IMAGE_SB_BESTWORDS", SB_X + 35, 425);
        sb_img(pt, "IMAGE_SB_STAGEBG", SB_X + 365, 75);
        int ry = 75 + 295 - 6;
        sb_box(g, SB_X + 375, ry, 290, 176);
        static const char *const lab[3] = {"Time to Defeat:", "Best Time:", "Bonuses:"}; static const int ly[3] = {10, 30, 70};
        for (int i = 0; i < 3; i++) opt_text_left(pt, "FONT_LARGE", lab[i], SB_X + 375 + 50, ry + ly[i] + 10, (Rgba){0, 0, 0, 255});
    } else {
        sb_img(pt, "IMAGE_SB_CHARS_SEEN", SB_X + 30, 400); sb_img(pt, "IMAGE_SB_TREASURES", SB_X + 30, 430);
        sb_img(pt, "IMAGE_SB_GEMS", SB_X + 30, 460); sb_img(pt, "IMAGE_SB_SECRETS", SB_X + 30, 490);
        sb_img(pt, "IMAGE_SB_STAGEBG", SB_X + 365, 75);
        sb_box(g, SB_X + 375, 75 + 295 - 6, 290, 176);
    }
    /* the script's page */
    Value o = sb_obj(), args[2] = {g, vnum(g_sb_sel)};
    if (o.t == T_TABLE) call_m(o, "Draw", args, 2, NULL);
    /* Continue */
    int bx, by, bw, bh; sb_button_rect(&bx, &by, &bw, &bh);
    int cols = 4, rows = 1; const Image *b = eng_image("IMAGE_SB_BUTTON_MENU", &cols, &rows);
    if (b && cols > 0) {
        int cw = b->w / cols, cel = g_sb_down == 1000 ? 2 : g_sb_btn_over ? 1 : 0;
        pt->blit(pt, "IMAGE_SB_BUTTON_MENU", b, cel * cw, 0, cw, b->h, bx + (bw - cw) / 2, by + (bh - b->h) / 2, NULL);
    }
    g_pt = real;
}
