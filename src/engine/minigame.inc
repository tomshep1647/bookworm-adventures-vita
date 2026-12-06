/* minigame.inc - the mini-games' host (T43 step 2; included into engine.c after sdialog.inc). docs/minigames.md.
 * The C++ side of a mini-game, from the scripts' calls and the exe's strings (gMiniGame:TileSelected, DrawUnderTiles, DrawAboveTiles, Update, UpdateF, MouseDown,
 * SubmitPressed, Cleanup, AbandonMiniGame; StartMiniGame):
 *   gCApp:StartMiniGame(class, pool_x, pool_y, pool_dx, pool_dy, cols, rows, pool, hide_on_pause): the board widget (Board + TileEngine, no BattleEngine) with
 *   a cols x rows pool of tiles at (pool_x + c * (gTileWidth + dx), pool_y + r * (gTileHeight + dy)), lettered from `pool` in order; then gBoard:InitMiniGame(class).
 *   Letter Rip: its word in one row; Word Master: A..Z in 13 x 2; Link 'n Spell: 5 x 5 (its letters come from its own pool string).
 * The scripts then move the tiles themselves: gTileEngine.mCObj:SlideTile(t, x, y, speed, flag), CloneTile(t), DeleteTile(t); tile objects answer Select,
 * IsSelected, IsMoving, GetX, GetY, GetTargetX/Y. A click on a tile: gTileEngine:CanSelect(t, x, y) (it asks gMiniGame:CanSelectTile), then the tile's selection
 * flips and gMiniGame:TileSelected(t, selected, is_clone). Submit = the battle's Attack button with the image and place the script gives
 * (gBoard:ChangeAttackBtnImage, SetAttackBtnPos), enabled by gBoard:SetAttackDisabled.
 * TODO(verify): SlideTile's speed is read as the fraction of the path per update (0.05 = 20 updates = 0.2 s); the flag (always true) is not used. */
#define MG_MAX 96
typedef struct { double x, y, fx, fy, tx, ty, el, dur; int live, moving, sel, clone; } MgTile;
static MgTile g_mgt[MG_MAX];
static int g_mg_cols, g_mg_rows, g_mgn, g_mg_btn_x = 277, g_mg_btn_y = 550, g_mg_btn_down, g_mg_menu_down;
static char g_mg_btn_img[64] = "IMAGE_BUTTON_ATTACK";
static TickSched g_mg_ts;
static int g_mgc_pad;                 /* the pad's cursor (below, "the pad in a mini-game") */
static int ah_click(void);
static void mg_cursor_draw(Painter *pt);
int eng_minigame_active(void) { return g_mg_on; }

static Table *mg_keep(void) { return reg("eng_mg_tiles"); }
static Value mg_obj(int i) { return table_get(mg_keep(), vnum(i)); }
static int mg_index(Value t) {
    if (t.t != T_TABLE) return -1;
    for (int i = 0; i < g_mgn; i++) if (g_mgt[i].live) { Value o = mg_obj(i); if (o.t == T_TABLE && o.v.h == t.v.h) return i; }
    return -1;
}
static Value mg_pool_tile(int col, int row) {
    if (col < 0 || col >= g_mg_cols || row < 0 || row >= g_mg_rows) return NILV;
    int i = row * g_mg_cols + col;
    return i < g_mgn && g_mgt[i].live && !g_mgt[i].clone ? mg_obj(i) : NILV;
}
static Value mg_lua(int i) { Value tab = global_v("gLinkedObjectTable"), o = mg_obj(i); return tab.t == T_TABLE && o.t == T_TABLE ? table_get(tab.v.h, o) : NILV; }
static void mg_xy_changed(int i) { Value a[3] = {mg_obj(i), vnum(g_mgt[i].x), vnum(g_mgt[i].y)}; call_global_m("gTileEngine", "TileXYChanged", a, 3, NULL); }
static int mg_new_tile(const char *letter, double x, double y, int clone) {
    int i = 0;
    while (i < g_mgn && g_mgt[i].live) i++;
    if (i >= MG_MAX) { eng_log("mini-game: more than %d tiles", MG_MAX); return -1; }
    Value cobj = new_cobj("Tile");
    table_set(L, mg_keep(), vnum(i), cobj);                       /* rooted before any Lua runs */
    if (create_linked("Tile", cobj) < 0) return -1;
    Value args[2] = {cobj, vstr(vm_cstr(letter))};
    if (call_global_m("gTileEngine", "RegisterTile", args, 2, NULL) < 0) return -1;
    g_mgt[i] = (MgTile){x, y, x, y, x, y, 0, 0, 1, 0, 0, clone};
    if (i == g_mgn) g_mgn++;
    mg_xy_changed(i);
    return i;
}
static void mg_delete(int i) {
    if (i < 0 || !g_mgt[i].live) return;
    Value t = mg_obj(i), lt = mg_lua(i), tab = global_v("gLinkedObjectTable");
    if (global_v("gMiniGame").t == T_TABLE) call_global_m("gMiniGame", "AboutToDeleteTile", &t, 1, NULL);
    call_global_m("gTileEngine", "UnregisterTile", &t, 1, NULL);
    if (lt.t == T_TABLE) call_m(lt, "Destructor", NULL, 0, NULL);
    if (tab.t == T_TABLE) table_set(L, tab.v.h, t, NILV);
    table_set(L, mg_keep(), vnum(i), NILV);
    g_mgt[i].live = 0;
}

/* ---- natives: gCApp:StartMiniGame, the CObj's tile calls, the Board's Submit button ---- */
static int a_StartMiniGame(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *cls = str_arg(a, n, 1), *pool = str_arg(a, n, 8);
    double px = n > 2 && a[2].t == T_NUM ? a[2].v.n : 0, py = n > 3 && a[3].t == T_NUM ? a[3].v.n : 0;
    double dx = n > 4 && a[4].t == T_NUM ? a[4].v.n : 0, dy = n > 5 && a[5].t == T_NUM ? a[5].v.n : 0;
    int cols = n > 6 && a[6].t == T_NUM ? (int)a[6].v.n : 0, rows = n > 7 && a[7].t == T_NUM ? (int)a[7].v.n : 0;
    if (!cls || cols <= 0 || rows <= 0) { eng_log("FAIL: StartMiniGame: bad arguments"); return 0; }
    snprintf(g_mg_class, sizeof g_mg_class, "%s", cls);
    for (int i = 0; i < g_mgn; i++) mg_delete(i);
    g_mgn = 0; g_mg_on = 1; g_mg_btn_down = g_mg_menu_down = 0;
    ticksched_reset(&g_mg_ts);
    table_sets(L, L->registry, "eng_mg_tiles", vtab(vm_newtable()));
    if (global_v("gBoard").t == T_NIL) {          /* the board widget without a battle (no BattleEngine, no 4x4 grid) */
        g_board_c = new_cobj("Board"); table_sets(L, L->registry, "eng_board_c", g_board_c); create_linked("Board", g_board_c);
        table_sets(L, L->globals, "gBoard", g_board_c);
        g_te_c = new_cobj("TileEngine"); table_sets(L, L->registry, "eng_te_c", g_te_c); create_linked("TileEngine", g_te_c);
    }
    Value tw = global_v("gTileWidth"), th = global_v("gTileHeight");
    double w = tw.t == T_NUM ? tw.v.n : 50, h = th.t == T_NUM ? th.v.n : 50;
    size_t pl = pool ? strlen(pool) : 0;
    g_mg_cols = cols; g_mg_rows = rows;           /* the pool's tiles are 0 .. cols * rows - 1, row by row (gBoard:GridGetTile) */
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) {
        char ch[2] = {pl ? pool[(size_t)(r * cols + c) % pl] : 'A', 0};
        if (mg_new_tile(ch, px + c * (w + dx), py + r * (h + dy), 0) < 0) { eng_log("FAIL: StartMiniGame: tile %d", r * cols + c); return 0; }
    }
    eng_log("mini-game: StartMiniGame(%s): %d x %d tiles at %g,%g step %g,%g from \"%s\"", cls, cols, rows, px, py, w + dx, h + dy, pool ? pool : "");
    Value cv = vstr(vm_cstr(cls));
    call_global_m("gLuaBoard", "InitMiniGame", &cv, 1, NULL);
    Value wv = idx_get(global_v("gMiniGame"), "mWord");
    if (wv.t == T_STR) eng_log("mini-game: the word is %s (Word Master's secret / Letter Rip's start word; for the device runs)", wv.v.s->s);
    return 0;
}
static int c_SlideTile(VM *Lx, Value *a, int n) {           /* (t, x, y, speed, flag) */
    (void)Lx;
    int i = n > 1 ? mg_index(a[1]) : -1;
    if (i < 0) { eng_log("SlideTile: not a mini-game tile (ignored)"); return 0; }
    MgTile *m = &g_mgt[i];
    double sp = n > 4 && a[4].t == T_NUM && a[4].v.n > 0 ? a[4].v.n : 0.1;
    m->fx = m->x; m->fy = m->y;
    m->tx = n > 2 && a[2].t == T_NUM ? a[2].v.n : m->x; m->ty = n > 3 && a[3].t == T_NUM ? a[3].v.n : m->y;
    m->el = 0; m->dur = 1.0 / sp;                              /* in updates */
    if (!m->moving) { Value args[2] = {a[1], vbool(1)}; call_global_m("gTileEngine", "TileStartedMoving", args, 2, NULL); }
    m->moving = 1;
    return 0;
}
static int c_CloneTile(VM *Lx, Value *a, int n) {
    (void)Lx;
    int i = n > 1 ? mg_index(a[1]) : -1;
    if (i < 0) return 0;
    Value lt = mg_lua(i), let = lt.t == T_TABLE ? idx_get(lt, "mLetter") : NILV;
    int k = mg_new_tile(let.t == T_STR ? let.v.s->s : "A", g_mgt[i].x, g_mgt[i].y, 1);
    if (k < 0) return 0;
    g_mgt[k].sel = g_mgt[i].sel;
    return vm_ret(L, mg_obj(k));
}
static int c_mgDeleteTile(VM *Lx, Value *a, int n) {        /* the mini-games' tiles; the battle's grid and scratch tiles go to c_DeleteTile */
    int i = n > 1 ? mg_index(a[1]) : -1;
    if (i < 0) return c_DeleteTile(Lx, a, n);
    mg_delete(i);
    return 0;
}
static int c_tSelect(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; if (i >= 0) g_mgt[i].sel = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
static int c_tIsSelected(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; return vm_ret(L, vbool(i >= 0 && g_mgt[i].sel)); }
static int c_tIsMoving(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; return vm_ret(L, vbool(i >= 0 && g_mgt[i].moving)); }
static int c_tGetX(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; return vm_ret(L, vnum(i >= 0 ? g_mgt[i].x : 0)); }
static int c_tGetY(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; return vm_ret(L, vnum(i >= 0 ? g_mgt[i].y : 0)); }
static int c_tGetTargetX(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; return vm_ret(L, vnum(i >= 0 ? (g_mgt[i].moving ? g_mgt[i].tx : g_mgt[i].x) : 0)); }
static int c_tGetTargetY(VM *Lx, Value *a, int n) { (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1; return vm_ret(L, vnum(i >= 0 ? (g_mgt[i].moving ? g_mgt[i].ty : g_mgt[i].y) : 0)); }
static int c_tSetXY(VM *Lx, Value *a, int n) {      /* a tile put down at once (Word Master's guess rows); the flag (false at every site) is not used */
    (void)Lx; int i = n > 0 ? mg_index(a[0]) : -1;
    if (i < 0) { eng_log("SetXY: not a mini-game tile (ignored)"); return 0; }
    if (n > 1 && a[1].t == T_NUM) g_mgt[i].x = a[1].v.n;
    if (n > 2 && a[2].t == T_NUM) g_mgt[i].y = a[2].v.n;
    g_mgt[i].moving = 0; g_mgt[i].tx = g_mgt[i].x; g_mgt[i].ty = g_mgt[i].y;
    mg_xy_changed(i);
    return 0;
}
static int c_BattleChangeAttackBtnImage(VM *Lx, Value *a, int n);
static int c_ChangeAttackBtnImage(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (!g_mg_on) return c_BattleChangeAttackBtnImage(Lx, a, n);    /* T44: the battle's Attack button (the Arena's "enemy attacking" face); one CObj method for both */
    if (n > 1 && a[1].t == T_TABLE) { EImg *e = img_get(hidden_id(a[1], "__img")); if (e && e->res >= 0) snprintf(g_mg_btn_img, sizeof g_mg_btn_img, "%s", g_man.res[e->res].id); }
    eng_log("board: the Attack button's image is %s", g_mg_btn_img);
    return 0;
}
static int c_SetAttackBtnPos(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n > 1 && a[1].t == T_NUM) g_mg_btn_x = (int)a[1].v.n;
    if (n > 2 && a[2].t == T_NUM) g_mg_btn_y = (int)a[2].v.n;
    return 0;
}
static void arrowhint_register(void); static void ah_draw(Painter *pt); static int ah_click(void);
static void minigame_register(void) {
    static const Reg app_m[] = {{"StartMiniGame", a_StartMiniGame}, {"AddBonusText", c_noop}, {"UpdateBonusText", c_noop}, {"DrawBonusText", c_noop}, {"RemoveAllBonusText", c_noop}, {NULL, NULL}};
    add_methods("App", app_m);
    static const Reg cobj_m[] = {{"SlideTile", c_SlideTile}, {"CloneTile", c_CloneTile}, {"DeleteTile", c_mgDeleteTile}, {"Select", c_tSelect}, {"IsSelected", c_tIsSelected},
                                 {"IsMoving", c_tIsMoving}, {"GetX", c_tGetX}, {"GetY", c_tGetY}, {"GetTargetX", c_tGetTargetX}, {"GetTargetY", c_tGetTargetY}, {"SetXY", c_tSetXY},
                                 {"ChangeAttackBtnImage", c_ChangeAttackBtnImage}, {"SetAttackBtnPos", c_SetAttackBtnPos},
                                 {"DisableAttackPAM", c_noop}, {"DisableAndHide", c_noop}, {NULL, NULL}};   /* the Submit button has no glow pam here; TODO(verify) */
    add_methods("CObj", cobj_m);
    arrowhint_register();
}

/* ---- the frame: updates (100 Hz, as the battle), drawing, input ---- */
static void mg_move_tick(void) {
    for (int i = 0; i < g_mgn; i++) {
        MgTile *m = &g_mgt[i];
        if (!m->live || !m->moving) continue;
        m->el += 1;
        double f = m->dur > 0 ? m->el / m->dur : 1;
        if (f >= 1) { f = 1; m->moving = 0; }
        m->x = m->fx + (m->tx - m->fx) * f; m->y = m->fy + (m->ty - m->fy) * f;
        mg_xy_changed(i);
        if (!m->moving) {
            Value t = mg_obj(i), lt = mg_lua(i);
            int others = 0; for (int k = 0; k < g_mgn; k++) if (g_mgt[k].live && g_mgt[k].moving) others = 1;
            Value a2[2] = {t, vbool(!others)};
            call_global_m("gTileEngine", "TileStoppedMoving", a2, 2, NULL);
            Value a3[2] = {lt, vbool(0)};
            if (lt.t == T_TABLE && global_v("gMiniGame").t == T_TABLE) call_global_m("gMiniGame", "TileFinishedMoving", a3, 2, NULL);
        }
    }
}
int eng_minigame_update(double dt) {
    battle_curtain_tick(dt);
    eng_audio_tick(dt);
    cp_frame(dt);
    if (g_bmenu || g_quitting) return 0;
    int run = ticksched_advance(&g_mg_ts, dt, BATTLE_MAX_TICKS);
    g_cur_ticks += (unsigned long)run;                /* the cursor frame's pulse */
    for (int r = 0; r < run; r++) {
        if (global_v("gMiniGame").t == T_TABLE) call_global_m("gMiniGame", "Update", NULL, 0, NULL);
        call_global_m("gTileEngine", "Update", NULL, 0, NULL);
        for (int i = 0; i < g_mgn; i++) if (g_mgt[i].live) { Value lt = mg_lua(i); if (lt.t == T_TABLE) call_m(lt, "Update", NULL, 0, NULL); }
        mg_move_tick();
    }
    Value fr = vnum(run);
    if (global_v("gMiniGame").t == T_TABLE) call_global_m("gMiniGame", "UpdateF", &fr, 1, NULL);
    return run;
}
static int mg_btn_hit(int x, int y) {
    int cols = 1, rows = 1; const Image *im = eng_image(g_mg_btn_img, &cols, &rows);
    int w = im ? im->w / (cols < 1 ? 1 : cols) : 244, h = im ? im->h / (rows < 1 ? 1 : rows) : 60;
    return x >= g_mg_btn_x && x < g_mg_btn_x + w && y >= g_mg_btn_y && y < g_mg_btn_y + h;
}
static int mg_tile_hit(int x, int y) {                 /* the topmost live tile under the point (the later ones are drawn on top) */
    Value tw = global_v("gTileWidth"), th = global_v("gTileHeight");
    double w = tw.t == T_NUM ? tw.v.n : 50, h = th.t == T_NUM ? th.v.n : 50;
    for (int i = g_mgn - 1; i >= 0; i--) if (g_mgt[i].live && x >= g_mgt[i].x && x < g_mgt[i].x + w && y >= g_mgt[i].y && y < g_mgt[i].y + h) return i;
    return -1;
}
void eng_minigame_draw(Painter *pt) {
    if (!pt) return;
    g_pt = pt;
    if (g_screen_g.t != T_TABLE) { g_screen_g = new_graphics(-1); table_sets(L, L->registry, "eng_screen_g", g_screen_g); }
    EGfx *gx = SCREEN_GX;
    gx->depth = 0; memset(&gx->st[0], 0, sizeof gx->st[0]);
    gx->st[0].color = (Rgba){255, 255, 255, 255}; gx->st[0].font = -1;
    Value g = g_screen_g;
    int have = global_v("gMiniGame").t == T_TABLE;
    if (have) call_global_m("gMiniGame", "DrawUnderTiles", &g, 1, NULL);
    Value args[2 + 16 * 3]; int k = 2;           /* gTileEngine:Draw(g, extra, t, x, y, ...) in batches of 16 tiles: a call takes at most ~64 arguments in our VM */
    args[0] = g; args[1] = vbool(0);
    for (int i = 0; i < g_mgn; i++) {
        if (!g_mgt[i].live) continue;
        args[k++] = mg_obj(i); args[k++] = vnum(g_mgt[i].x); args[k++] = vnum(g_mgt[i].y);
        if (k == 2 + 16 * 3) { call_global_m("gTileEngine", "Draw", args, k, NULL); k = 2; }
    }
    if (k > 2) call_global_m("gTileEngine", "Draw", args, k, NULL);
    if (have) call_global_m("gMiniGame", "DrawAboveTiles", &g, 1, NULL);
    int lit = !g_attack_disabled, over = mg_btn_hit(g_mx, g_my);
    draw_cel(pt, g_mg_btn_img, !lit ? 3 : g_mg_btn_down ? 2 : over ? 1 : 0, g_mg_btn_x, g_mg_btn_y);   /* TODO(verify) the Submit strip's cels (as Attack's) */
    draw_cel(pt, "IMAGE_BUTTON_MENU", 0, 571, 564);
    mg_cursor_draw(pt);
    if (have) call_global_m("gMiniGame", "DrawOverlay", &g, 1, NULL);
    ah_draw(pt);
    cp_draw(pt, g);
    sd_draw(pt);
    bm_draw(pt);
    eng_options_draw(pt);
    curtain_draw(pt);
}
static void mg_click_tile(int i, int x, int y) {
    Value t = mg_obj(i), ok = NILV;
    Value a3[3] = {t, vnum(x), vnum(y)};
    if (!g_mgt[i].sel) {
        call_global_m("gTileEngine", "CanSelect", a3, 3, &ok);
        if (!(ok.t == T_BOOL && ok.v.b)) return;
    }
    g_mgt[i].sel = !g_mgt[i].sel;
    Value lt = mg_lua(i), let = lt.t == T_TABLE ? idx_get(lt, "mLetter") : NILV;
    eng_log("mini-game: tile %d (%s) %s", i, let.t == T_STR ? let.v.s->s : "?", g_mgt[i].sel ? "selected" : "deselected");
    Value a[3] = {t, vbool(g_mgt[i].sel), vbool(g_mgt[i].clone)};
    call_global_m("gMiniGame", "TileSelected", a, 3, NULL);
}
void eng_minigame_mouse(int x, int y, int button, int down) {
    g_mx = x; g_my = y;
    if (g_cp_active) { if (button == 1 && !down) cp_advance(); return; }
    if (sd_active()) { if (button == 1) sd_mouse(x, y, down); return; }
    if (eng_options_active()) { if (button == 1) eng_options_mouse(x, y, down); return; }
    if (g_bmenu) { if (button == 1) bm_mouse(x, y, down); return; }
    if (g_quitting || button != 1 || global_v("gMiniGame").t != T_TABLE) return;
    if (down) g_mgc_pad = 0;                  /* the mouse (a tap): the pad's frame hides until the next press */
    if (down && ah_click()) return;           /* a tutorial hint takes the click ("Click to continue") */
    if (down) {
        Value a[3] = {vnum(x), vnum(y), vnum(1)};
        call_global_m("gMiniGame", "MouseDown", a, 3, NULL);
        if (mg_btn_hit(x, y)) { g_mg_btn_down = 1; return; }
        if (x >= 571 && x < 571 + 160 && y >= 564 && y < 600) { g_mg_menu_down = 1; return; }
        int i = mg_tile_hit(x, y);
        if (i >= 0) mg_click_tile(i, x, y);
        return;
    }
    if (g_mg_btn_down && mg_btn_hit(x, y) && !g_attack_disabled) { eng_log("mini-game: Submit"); call_global_m("gMiniGame", "SubmitPressed", NULL, 0, NULL); }
    if (g_mg_menu_down && x >= 571 && x < 571 + 160 && y >= 564 && y < 600) bm_open("a click on Menu (mini-game)");
    g_mg_btn_down = g_mg_menu_down = 0;
}
void eng_minigame_mouse_move(int x, int y) {
    g_mx = x; g_my = y;
    if (global_v("gMiniGame").t == T_TABLE && !sd_active()) { Value a[2] = {vnum(x), vnum(y)}; call_global_m("gLuaBoard", "MouseMove", a, 2, NULL); }
}
/* ---- the pad in a mini-game (ours: the original was played with the mouse; the owner asked for the D-pad, 2026-11-25). A cursor over the live tiles, moved
 * by position (the games place their tiles freely: a pool, a word row, Word Master's slots), with the battle's frame (focus_frame). Down with no tile below:
 * Submit (when it is lit), else Menu; Left/Right between them; Up back to the tiles. Cross: a hint or dialog first (as their click), the end scene's
 * "click anywhere", the focused button, or a click on the tile. Circle: the word's last letter clicked away (gMiniGame.mSelectedTiles' last; Word Master:
 * the current line's last filled slot). Triangle: the original's right click (MouseDown with click_count -1: every game clears the word). Square: Submit.
 * Tiles the game greyed out (mDisabled: Letter Rip's used letters) are skipped; after a pick the cursor leaves a tile that slid away or greyed out for the
 * nearest one. A mouse click hides the frame until the next press. ---- */
static int g_mgc = -1, g_mgc_focus;                    /* the cursor's tile; the focus: 0 the tiles, 1 Submit, 2 Menu; g_mgc_pad: the pad was the last input */
static double mg_tw(void) { Value v = global_v("gTileWidth"); return v.t == T_NUM ? v.v.n : 50; }
static double mg_th(void) { Value v = global_v("gTileHeight"); return v.t == T_NUM ? v.v.n : 50; }
static void mg_centre(int i, double *x, double *y) {  /* where the tile is going (a sliding tile counts at its target) */
    *x = (g_mgt[i].moving ? g_mgt[i].tx : g_mgt[i].x) + mg_tw() / 2; *y = (g_mgt[i].moving ? g_mgt[i].ty : g_mgt[i].y) + mg_th() / 2;
}
static int mg_nav_ok(int i) {
    if (i < 0 || i >= g_mgn || !g_mgt[i].live) return 0;
    Value lt = mg_lua(i), d = lt.t == T_TABLE ? idx_get(lt, "mDisabled") : NILV;
    return !(d.t == T_BOOL && d.v.b);
}
static int mg_end_state(void) { Value e = idx_get(global_v("gMiniGame"), "mEndGameState"); return e.t == T_NUM ? (int)e.v.n : 0; }
static int mg_nearest(double x, double y, int skip, int skip_moving) {   /* skip_moving: also leave out clones (the word's letters): the pool only */
    int best = -1; double bd = 0;
    for (int i = 0; i < g_mgn; i++) {
        if (i == skip || !mg_nav_ok(i) || (skip_moving && (g_mgt[i].moving || g_mgt[i].clone))) continue;
        double cx, cy; mg_centre(i, &cx, &cy);
        double d = (cx - x) * (cx - x) + (cy - y) * (cy - y);
        if (best < 0 || d < bd) { best = i; bd = d; }
    }
    return best;
}
static int mg_dir_pick(double x, double y, int skip, int dir) {   /* the tile in that direction (GC_LEFT..): along the axis, closest to the line */
    int best = -1; double bs = 0;
    for (int i = 0; i < g_mgn; i++) {
        if (i == skip || !mg_nav_ok(i)) continue;
        double cx, cy; mg_centre(i, &cx, &cy);
        double dx = cx - x, dy = cy - y;
        double along = dir == GC_LEFT ? -dx : dir == GC_RIGHT ? dx : dir == GC_UP ? -dy : dy, side = fabs(dir == GC_LEFT || dir == GC_RIGHT ? dy : dx);
        if (along < 8 || side > along * 2 + 30) continue;              /* ahead, and inside a wide cone */
        double sc = along + 3 * side;
        if (best < 0 || sc < bs) { best = i; bs = sc; }
    }
    return best;
}
static void mg_menu_rect(int *x, int *y, int *w, int *h) { *x = 571; *y = 564; *w = 160; *h = 36; }
static void mg_btn_rect(int *x, int *y, int *w, int *h) {
    int cols = 1, rows = 1; const Image *im = eng_image(g_mg_btn_img, &cols, &rows);
    *x = g_mg_btn_x; *y = g_mg_btn_y; *w = im ? im->w / (cols < 1 ? 1 : cols) : 244; *h = im ? im->h / (rows < 1 ? 1 : rows) : 60;
}
static void mg_cursor_hover(void) {                   /* the hover follows the cursor: the board's MouseMove at its centre */
    double x = 400, y = 300;
    if (g_mgc_focus) { int bx, by, bw, bh; if (g_mgc_focus == 1) mg_btn_rect(&bx, &by, &bw, &bh); else mg_menu_rect(&bx, &by, &bw, &bh); x = bx + bw / 2; y = by + bh / 2; }
    else if (g_mgc >= 0) mg_centre(g_mgc, &x, &y);
    g_mx = (int)x; g_my = (int)y;
    Value a[2] = {vnum(x), vnum(y)}; call_global_m("gLuaBoard", "MouseMove", a, 2, NULL);
}
static void mg_cursor_fix(void) { if (g_mgc >= 0 && !mg_nav_ok(g_mgc)) g_mgc = -1; if (g_mgc_focus == 1 && g_attack_disabled) g_mgc_focus = 0; }
static void mg_pad_move(int dir) {
    mg_cursor_fix();
    g_mgc_pad = 1;
    if (g_mgc_focus) {
        if (dir == GC_UP) {
            int bx, by, bw, bh; if (g_mgc_focus == 1) mg_btn_rect(&bx, &by, &bw, &bh); else mg_menu_rect(&bx, &by, &bw, &bh);
            int i = mg_dir_pick(bx + bw / 2.0, by, -1, GC_UP);
            if (i < 0) i = mg_nearest(bx + bw / 2.0, by, -1, 0);
            if (i >= 0) { g_mgc = i; g_mgc_focus = 0; }
        } else if (dir == GC_RIGHT && g_mgc_focus == 1) g_mgc_focus = 2;
        else if (dir == GC_LEFT && g_mgc_focus == 2 && !g_attack_disabled) g_mgc_focus = 1;
    } else if (g_mgc < 0) {                            /* the first press shows the cursor: the pool's top-left tile (not Word Master's given letter) */
        g_mgc = mg_nearest(0, 0, -1, 1);
        if (g_mgc < 0) g_mgc = mg_nearest(0, 0, -1, 0);
        if (g_mgc < 0 && dir == GC_DOWN) g_mgc_focus = g_attack_disabled ? 2 : 1;
    } else {
        double x, y; mg_centre(g_mgc, &x, &y);
        int i = mg_dir_pick(x, y, g_mgc, dir);
        if (i >= 0) g_mgc = i;
        else if (dir == GC_DOWN) g_mgc_focus = g_attack_disabled ? 2 : 1;
    }
    mg_cursor_hover();
}
static int mg_last_picked(void) {                    /* the tile the word ends with (Circle clicks it away) */
    Value g = global_v("gMiniGame"), s = idx_get(g, "mSelectedTiles");
    if (s.t == T_TABLE && table_len(s.v.h) > 0) return mg_index(idx_get(table_get(s.v.h, vnum(table_len(s.v.h) - 1)), "mPtr"));
    Value tl = idx_get(g, "mTiles"), line = idx_get(g, "mLine");      /* Word Master: the current line's slots */
    if (tl.t != T_TABLE || line.t != T_NUM) return -1;
    Value row = table_get(tl.v.h, line);
    if (row.t != T_TABLE) return -1;
    Value k = NILV, ok, ov, last = NILV; double lk = -1;
    while (table_next(row.v.h, k, &ok, &ov)) { k = ok; if (ok.t == T_NUM && ov.t == T_TABLE && ok.v.n > lk) { lk = ok.v.n; last = idx_get(ov, "mTable"); } }
    if (last.t != T_TABLE) return -1;
    for (int i = 0; i < g_mgn; i++) if (g_mgt[i].live) { Value lt = mg_lua(i); if (lt.t == T_TABLE && lt.v.h == last.v.h) return i; }
    return -1;
}
static void mg_pad_cross(void) {
    if (ah_click()) return;                                       /* a tutorial hint: Cross is its "Click to continue" */
    if (mg_end_state() > 0) { eng_minigame_mouse(400, 300, 1, 1); eng_minigame_mouse(400, 300, 1, 0); g_mgc_pad = 1; return; }   /* the end scene: click anywhere */
    mg_cursor_fix();
    g_mgc_pad = 1;
    if (g_mgc_focus == 1) { if (!g_attack_disabled) { eng_log("mini-game: Submit (X)"); call_global_m("gMiniGame", "SubmitPressed", NULL, 0, NULL); } return; }
    if (g_mgc_focus == 2) { bm_open("X on Menu (mini-game)"); return; }
    if (g_mgc < 0) { mg_pad_move(GC_NONE); return; }
    int i = g_mgc; double x, y; mg_centre(i, &x, &y);
    Value a[3] = {vnum(x), vnum(y), vnum(1)};
    call_global_m("gMiniGame", "MouseDown", a, 3, NULL);
    mg_click_tile(i, (int)x, (int)y);
    if (!mg_nav_ok(i) || g_mgt[i].moving) { int j = mg_nearest(x, y, i, 1); if (j >= 0) g_mgc = j; }   /* the picked tile slid away or greyed out */
    mg_cursor_hover();
}
static void mg_cursor_draw(Painter *pt) {
    if (!eng_cursor_overlay || !g_mgc_pad || mg_end_state() > 0 || g_bmenu || sd_active() || g_cp_active) return;
    mg_cursor_fix();
    int x, y, w, h;
    if (g_mgc_focus) { if (g_mgc_focus == 1) mg_btn_rect(&x, &y, &w, &h); else mg_menu_rect(&x, &y, &w, &h); focus_frame(pt, x, y, w, h); return; }
    if (g_mgc < 0) return;
    focus_frame(pt, (int)floor(g_mgt[g_mgc].x + 0.5), (int)floor(g_mgt[g_mgc].y + 0.5), (int)mg_tw(), (int)mg_th());
}
const char *eng_minigame_focus_name(void) { return g_mgc_focus == 1 ? "submit" : g_mgc_focus == 2 ? "menu" : g_mgc >= 0 ? "tile" : "none"; }
void eng_minigame_key(int key) {
    if (g_cp_active) { if (key == GFX_KEY_CROSS || key == GFX_KEY_SPACE || key == GFX_KEY_ENTER || key == GFX_KEY_SQUARE) cp_advance(); return; }
    if (sd_active()) { sd_key(key); return; }
    if (eng_options_active()) { eng_options_key(key); return; }
    if (g_bmenu) { bm_key(key); return; }
    if (g_quitting || global_v("gMiniGame").t != T_TABLE) return;
    switch (key) {
    case GFX_KEY_SQUARE: case GFX_KEY_ENTER:                     /* Submit, as Attack in the battle */
        if (ah_click()) break;
        if (mg_end_state() > 0) { eng_minigame_mouse(400, 300, 1, 1); eng_minigame_mouse(400, 300, 1, 0); break; }
        if (!g_attack_disabled) { eng_log("mini-game: Submit (pad)"); call_global_m("gMiniGame", "SubmitPressed", NULL, 0, NULL); }
        break;
    case GFX_KEY_LEFT: mg_pad_move(GC_LEFT); break;
    case GFX_KEY_RIGHT: mg_pad_move(GC_RIGHT); break;
    case GFX_KEY_UP: mg_pad_move(GC_UP); break;
    case GFX_KEY_DOWN: mg_pad_move(GC_DOWN); break;
    case GFX_KEY_CROSS: case GFX_KEY_SPACE: mg_pad_cross(); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_BACKSPACE: {
        if (ah_click() || mg_end_state() > 0) break;
        int i = mg_last_picked();
        if (i < 0) break;
        double x, y; mg_centre(i, &x, &y);
        eng_log("mini-game: Circle takes back the last letter (tile %d)", i);
        mg_click_tile(i, (int)x, (int)y);
        break; }
    case GFX_KEY_TRIANGLE: {
        if (ah_click() || mg_end_state() > 0) break;
        double x = g_mx, y = g_my;
        Value a[3] = {vnum(x), vnum(y), vnum(-1)};
        eng_log("mini-game: Triangle clears the word (the right click)");
        call_global_m("gMiniGame", "MouseDown", a, 3, NULL);
        break; }
    default: break;
    }
}

/* ---- arrow hints in the mini-games (the tutorial's "Hint!" bubbles; T43). The C++ ArrowHint drew a box (IMAGE_HINT_ARROW_BOX nine-sliced) with the title
 * IMAGE_HINT_ARROW_TITLE ("* Hint! *"), the short text in red, then the exe's "(mouse over for details...)", and an arrow (IMAGE_HINT_ARROW_LEFT/RIGHT/UP/DOWN)
 * whose tip is at SetXY's point. Measured on the owner's reference/native/Minigames/MiniGame1LetterRip.png (Letter Rip, hint 1: SetXY(230, 360), DirLeft):
 * arrow tip ~(232, 360), box 270..492 x 317..401 (222 x 84) centred on the arrow's axis, the title inside the top band, the two lines at y ~363 and ~383.
 * BlockMouseEvents: a click anywhere closes the topmost hint and calls its callback (how, id, hint, left_click, hotspot) as the tutorial's "Click to continue"
 * says. Ours, TODO(verify): the pulse glow (SetPulseValues) is not drawn, the details (AddText) show only while the pointer is over the box, how = 0 and
 * hotspot = -1. Since 2026-12-06 the battle and the map draw them too (hint_click, hint_close_newest below). ---- */
static int g_ah_hidden;
static int ah_set(VM *Lx, Value *a, int n, const char *key) { (void)Lx; if (n > 1) table_sets(L, a[0].v.h, key, a[1]); return 0; }
static int ah_SetDir(VM *Lx, Value *a, int n) { return ah_set(Lx, a, n, "_dir"); }
static int ah_SetFont(VM *Lx, Value *a, int n) { return ah_set(Lx, a, n, "_font"); }
static int ah_SetCallback(VM *Lx, Value *a, int n) { return ah_set(Lx, a, n, "_cb"); }
static int ah_SetShortText(VM *Lx, Value *a, int n) { return ah_set(Lx, a, n, "_short"); }
static int ah_SetX(VM *Lx, Value *a, int n) { return ah_set(Lx, a, n, "_x"); }
static int ah_SetY(VM *Lx, Value *a, int n) { return ah_set(Lx, a, n, "_y"); }
static int ah_SetXY(VM *Lx, Value *a, int n) { (void)Lx; if (n > 2) { table_sets(L, a[0].v.h, "_x", a[1]); table_sets(L, a[0].v.h, "_y", a[2]); } return 0; }
static int ah_BlockMouseEvents(VM *Lx, Value *a, int n) { (void)Lx; (void)n; table_sets(L, a[0].v.h, "_block", vbool(1)); return 0; }
static int ah_ClearText(VM *Lx, Value *a, int n) { (void)Lx; (void)n; table_sets(L, a[0].v.h, "_texts", vtab(vm_newtable())); return 0; }
static int ah_AddText(VM *Lx, Value *a, int n) {
    (void)Lx;
    Value t = table_gets(a[0].v.h, "_texts");
    if (t.t != T_TABLE) { t = vtab(vm_newtable()); table_sets(L, a[0].v.h, "_texts", t); }
    if (n > 1 && a[1].t == T_STR) table_set(L, t.v.h, vnum(table_len(t.v.h)), a[1]);
    return 0;
}
static Table *ah_list(void) { Value k = table_gets(L->registry, "eng_hints"); return k.t == T_TABLE ? k.v.h : NULL; }
static void ah_close(Value h, Value id) {
    table_sets(L, h.v.h, "_closed", vbool(1));
    Table *l = ah_list(); if (l) table_set(L, l, id, NILV);
    Value cb = table_gets(h.v.h, "_cb");
    eng_log("arrow hint %g closed (a click)%s%s", id.t == T_NUM ? id.v.n : -1.0, cb.t == T_STR ? ", then " : "", cb.t == T_STR ? cb.v.s->s : "");
    if (cb.t == T_STR) { char name[96]; snprintf(name, sizeof name, "%s", cb.v.s->s); Value args[5] = {vnum(0), id, h, vbool(1), vnum(-1)}; call_named(name, args, 5); }
}
static int ahm_DeleteArrowHint(VM *Lx, Value *a, int n) {
    (void)Lx; Table *l = ah_list(); if (!l || n < 2) return 0;
    Value k = NILV, ok, ov;
    while (table_next(l, k, &ok, &ov)) { k = ok; if (ov.t == T_TABLE && a[1].t == T_TABLE && ov.v.h == a[1].v.h) { table_set(L, l, ok, NILV); break; } }
    return 0;
}
static int ahm_DeleteAllArrowHints(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; table_sets(L, L->registry, "eng_hints", vtab(vm_newtable())); return 0; }
static int ahm_DontDrawArrowHints(VM *Lx, Value *a, int n) { (void)Lx; g_ah_hidden = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
static void ah_rect(Value h, int *bx, int *by, int *bw, int *bh, int *ax, int *ay, const char **arrow) {
    Value xv = table_gets(h.v.h, "_x"), yv = table_gets(h.v.h, "_y"), dv = table_gets(h.v.h, "_dir");
    int x = xv.t == T_NUM ? (int)xv.v.n : 400, y = yv.t == T_NUM ? (int)yv.v.n : 300, dir = dv.t == T_NUM ? (int)dv.v.n : 3;   /* ArrowHint.DirLeft..DirDown = 0..3 */
    *bw = 222; *bh = 84;              /* the owner's frame: 222 wide for "(mouse over for details...)"; wider for a longer short text (ours, TODO(verify)) */
    { Value s = table_gets(h.v.h, "_short"); EFont *f = sd_font("FONT_MEDIUM");
      if (f && s.t == T_STR) { int w = font_string_width(&f->font, s.v.s->s) + 40; if (w > *bw) *bw = w; } }
    switch (dir) {
    case 0: *arrow = "IMAGE_HINT_ARROW_LEFT";  *ax = x; *ay = y - 25; *bx = x + 39; *by = y - *bh / 2; break;
    case 1: *arrow = "IMAGE_HINT_ARROW_RIGHT"; *ax = x - 41; *ay = y - 25; *bx = x - 39 - *bw; *by = y - *bh / 2; break;
    case 2: *arrow = "IMAGE_HINT_ARROW_UP";    *ax = x - 25; *ay = y; *bx = x - *bw / 2; *by = y + 39; break;
    default: *arrow = "IMAGE_HINT_ARROW_DOWN"; *ax = x - 25; *ay = y - 41; *bx = x - *bw / 2; *by = y - 39 - *bh; break;
    }
}
static int ah_top(Value *hint, Value *id) {          /* the hint drawn last (the highest id) */
    Table *l = ah_list(); if (!l) return 0;
    Value k = NILV, ok, ov; int found = 0; double best = -1e9;
    while (table_next(l, k, &ok, &ov)) {
        k = ok;
        if (ov.t != T_TABLE || table_gets(ov.v.h, "_x").t != T_NUM) continue;      /* never placed: not shown */
        double v = ok.t == T_NUM ? ok.v.n : -1;
        if (!found || v > best) { best = v; *hint = ov; *id = ok; found = 1; }
    }
    return found;
}
static void ah_draw(Painter *pt) {
    Value h, id;
    if (g_ah_hidden || sd_active() || !ah_top(&h, &id)) return;
    int bx, by, bw, bh, ax, ay; const char *arrow;
    ah_rect(h, &bx, &by, &bw, &bh, &ax, &ay, &arrow);
    draw_nine(pt, "IMAGE_HINT_ARROW_BOX", bx, by, bw, bh);
    const Image *ti = eng_image("IMAGE_HINT_ARROW_TITLE", NULL, NULL);
    if (ti) pt->blit(pt, "IMAGE_HINT_ARROW_TITLE", ti, 0, 0, ti->w, ti->h, bx + (bw - ti->w) / 2, by + 4, NULL);
    const Image *ar = eng_image(arrow, NULL, NULL);
    if (ar) pt->blit(pt, arrow, ar, 0, 0, ar->w, ar->h, ax, ay, NULL);
    Value s = table_gets(h.v.h, "_short");
    bm_text(pt, "FONT_MEDIUM", s.t == T_STR ? s.v.s->s : "", bx + bw / 2, by + 46, (Rgba){220, 0, 0, 255});
    bm_text(pt, "FONT_MEDIUM", "(mouse over for details...)", bx + bw / 2, by + 66, (Rgba){240, 240, 240, 255});
    int over = g_mx >= bx && g_mx < bx + bw && g_my >= by && g_my < by + bh;
    Value tx = table_gets(h.v.h, "_texts");
    if (over && tx.t == T_TABLE && table_len(tx.v.h) > 0) {     /* the details under the box */
        int nl = table_len(tx.v.h), dy = by + bh + 6;
        draw_nine(pt, "IMAGE_HINT_ARROW_BOX", bx - 40, dy, bw + 80, 20 * nl + 20);
        for (int i = 0; i < nl; i++) { Value l = table_get(tx.v.h, vnum(i)); if (l.t == T_STR) bm_text(pt, "FONT_MEDIUM", l.v.s->s, bx + bw / 2, dy + 20 + 20 * i, (Rgba){240, 240, 240, 255}); }
    }
}
static int ah_click(void) {                          /* a click while a blocking hint is up closes it; 1 = the click was taken */
    Value h, id;
    if (g_ah_hidden || !ah_top(&h, &id)) return 0;
    Value b = table_gets(h.v.h, "_block");
    if (!(b.t == T_BOOL && b.v.b)) return 0;
    ah_close(h, id);
    return 1;
}
/* the battle and the map (the owner asked for the hints, 2026-12-06): a blocking hint (BlockMouseEvents) takes any click and closes; a closeable one
 * (AddArrowHint(id, true)) closes on a click on its box; R on the pad closes the one shown. */
static int hint_click(int x, int y) {
    Value h, id;
    if (g_ah_hidden || !ah_top(&h, &id)) return 0;
    Value b = table_gets(h.v.h, "_block"), c = table_gets(h.v.h, "_closeable");
    if (b.t == T_BOOL && b.v.b) { ah_close(h, id); return 1; }
    int bx, by, bw, bh, ax, ay; const char *arrow;
    ah_rect(h, &bx, &by, &bw, &bh, &ax, &ay, &arrow);
    if (c.t == T_BOOL && c.v.b && x >= bx && x < bx + bw && y >= by && y < by + bh) { ah_close(h, id); return 1; }
    return 0;
}
/* tests (eng_cp_autoskip, as the dialogs): a battle or map hint is closed on the next update, its callback run, so scripted clicks reach the board */
static void hint_autoskip(void) {
    Value h, id;
    if (!eng_cp_autoskip || g_mg_on) return;
    while (ah_top(&h, &id)) { eng_log("arrow hint skipped (tests: --dialogs shows them)"); ah_close(h, id); }
}
static int hint_close_newest(void) { Value h, id; if (g_ah_hidden || !ah_top(&h, &id)) return 0; ah_close(h, id); return 1; }
static void arrowhint_register(void) {
    static const Reg ah_m[] = {{"SetDir", ah_SetDir}, {"SetFont", ah_SetFont}, {"SetCallback", ah_SetCallback}, {"SetShortText", ah_SetShortText}, {"SetXY", ah_SetXY},
                               {"SetX", ah_SetX}, {"SetY", ah_SetY}, {"BlockMouseEvents", ah_BlockMouseEvents}, {"ClearText", ah_ClearText}, {"AddText", ah_AddText}, {NULL, NULL}};
    add_methods("ArrowHint", ah_m);
    static const Reg ahm_m[] = {{"DeleteArrowHint", ahm_DeleteArrowHint}, {"DeleteAllArrowHints", ahm_DeleteAllArrowHints}, {"DontDrawArrowHints", ahm_DontDrawArrowHints}, {NULL, NULL}};
    add_methods("ArrowHintManager", ahm_m);
}
static void minigame_reset(void) { g_mgc = -1; g_mgc_focus = 0; g_mgc_pad = 0; g_ah_hidden = 0; g_mg_on = 0; g_mgn = 0; g_mg_class[0] = 0; snprintf(g_mg_btn_img, sizeof g_mg_btn_img, "IMAGE_BUTTON_ATTACK"); g_mg_btn_x = 277; g_mg_btn_y = 550; }
static void minigame_leave(void) {
    for (int i = 0; i < g_mgn; i++) mg_delete(i);
    eng_log("mini-game: %s over, back to the map", g_mg_class);
    minigame_reset();
    table_sets(L, L->registry, "eng_mg_tiles", NILV);
}
