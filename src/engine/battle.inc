/* battle.inc - included at the end of engine.c (same translation unit: it uses the VM helpers there).
 * What the C++ side of the battle was, rebuilt from the scripts' call sites (docs/battle_plan.md, docs/battle_questions.md):
 *   - "CObj": the C++ widget behind BookManager / Board / TileEngine / BattleEngine (RegisterObject, SetState/GetState, ...);
 *   - the app calls the scripts need (gCApp:StartLoadChapterResources creates the battle objects, transitions finish at once);
 *   - the frame loop: 100 updates per second, Draw in the order the exe's entry-point list suggests.
 * Everything here is inferred, TODO(verify); nothing is faked silently: unknown methods log "MISSING native CObj:Name". */

/* a Lua value's field through the metatable chain (objects are tables whose metatable's __index is the class table) */
static Value idx_get(Value o, const char *k) {
    for (int depth = 0; depth < 8 && o.t == T_TABLE; depth++) {
        Value v = table_gets(o.v.h, k);
        if (v.t != T_NIL) return v;
        if (!o.v.h->meta) return NILV;
        Value ix = table_gets(o.v.h->meta, "__index");
        if (ix.t != T_TABLE) return NILV;
        o = ix;
    }
    return NILV;
}
/* fn(args...) from C, safe inside a native (works above L->top; call_with is for the top level only). Returns the number of results
 * (first in *out) or -1 on error (logged). */
static int call_fn(const char *what, Value fn, const Value *args, int nargs, Value *out) {
    if (fn.t != T_LFUNC && fn.t != T_CFUNC) { eng_log("FAIL %s: not a function (%s)", what, vm_typename(fn.t)); return -1; }
    Value *base = L->top;
    if (base + nargs + 8 > L->hw) L->hw = base + nargs + 8;
    base[0] = fn;
    for (int i = 0; i < nargs; i++) base[1 + i] = args[i];
    L->top = base + 1 + nargs;
    L->errtrace[0] = 0;
    int r = vm_pcall(L, base, nargs);
    if (r < 0) { eng_log("FAIL %s: %s%s%s%s", what, L->errmsg, L->errtrace[0] ? " (called from " : "", L->errtrace, L->errtrace[0] ? ")" : ""); L->top = base; return -1; }
    if (out) *out = r > 0 ? base[0] : NILV;
    L->top = base;
    return r;
}
/* obj:method(args...) */
static int call_m(Value obj, const char *method, const Value *args, int nargs, Value *out) {
    Value a[64];
    if (nargs > 62) { eng_log("FAIL %s: too many arguments (%d)", method, nargs); return -1; }
    a[0] = obj;
    for (int i = 0; i < nargs; i++) a[1 + i] = args[i];
    return call_fn(method, idx_get(obj, method), a, nargs + 1, out);
}
static Value global_v(const char *name) { return table_gets(L->globals, name); }
static int call_global_m(const char *objname, const char *method, const Value *args, int nargs, Value *out) {
    Value o = global_v(objname);
    if (o.t != T_TABLE) { eng_log("FAIL %s:%s: %s is %s", objname, method, objname, vm_typename(o.t)); return -1; }
    return call_m(o, method, args, nargs, out);
}

/* ---- CObj ---- */
static int c_SetState(VM *Lx, Value *a, int n) { (void)Lx; if (n > 1) table_sets(L, a[0].v.h, "_state", a[1]); return 0; }
static int c_GetState(VM *Lx, Value *a, int n) { (void)Lx; Value v = n > 0 && a[0].t == T_TABLE ? table_gets(a[0].v.h, "_state") : NILV; return vm_ret(L, v.t == T_NIL ? vnum(0) : v); }
static int c_GetWidget(VM *Lx, Value *a, int n) { (void)Lx; return n > 0 ? vm_ret(L, a[0]) : 0; }   /* the C widget handle: the object itself (only used as a table key) */
static int c_noop(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return 0; }
static int g_cobj_n;
static Value new_cobj(const char *kind) {
    Value v = new_object(reg("CObj"), "__cobj", ++g_cobj_n);
    table_sets(L, v.v.h, "_kind", vstr(vm_cstr(kind)));
    return v;
}

/* ---- the battle ---- */
static Value g_bm_c, g_board_c, g_te_c, g_be_c;
static int g_map, g_chapter, g_minigame;   /* g_minigame: g_chapter is a mini-game's number (T43; Book:AddMiniGame numbers them from 100) */           /* the map between chapters (T10, see "the map between chapters") */
static void mb_init(void);
static void map_mouse(int x, int y, int button, int down);
static void map_key(int key);
static int map_open_chapters(int *nums, int max);
static int map_open_choices(int *nums, int max);
static Value book_chapter(int num, int minigame);
static int g_be_state;                 /* the BattleEngine state (defined with the state names below) */
static int g_battle_over;              /* ReturnToChapterSelect was called (see below) */
static int g_bmenu, g_quitting;        /* T9: the battle menu (see "the battle menu") */
static int g_cp_active;                /* T26: the conversation panel is up (see "the conversation panel") */
int eng_cp_autoskip;                   /* tests: dialogs skip themselves (build/battle without --dialogs) */
static void cp_advance(void);
static void bm_open(const char *how);
int sd_active(void); void sd_mouse(int x, int y, int down); void sd_key(int key); void sd_draw(Painter *pt);   /* sdialog.inc (T43) */
static void tile_round(const char *why);   /* the tiles' rounds (below) */
static int g_item_focus; static int item_hit(int mx, int my); static void item_use(int i, const char *how);   /* potions (below) */
static int g_cr_on, g_cr_closing; static int credits_update(double dt); static void credits_draw(Painter *pt); static void credits_input(void);   /* T36: the credits (credits.inc) */
static int g_mg_on; static char g_mg_class[48]; static Value mg_pool_tile(int col, int row);
static char g_unlocked_class[32]; static int hut_start_unlocked(void);   /* hut.inc */   /* minigame.inc (T43 step 2): a mini-game runs instead of the battle */
int eng_minigame_update(double dt); void eng_minigame_draw(Painter *pt); void eng_minigame_mouse(int x, int y, int button, int down);
void eng_minigame_mouse_move(int x, int y); void eng_minigame_key(int key); static void minigame_reset(void);
static int a_DoGenericDialog(VM *Lx, Value *a, int n); static int a_DoYesNoDialog(VM *Lx, Value *a, int n);
static int a_DoArenaWinDialog(VM *Lx, Value *a, int n); static int a_SetArenaWinStats(VM *Lx, Value *a, int n);   /* T44: sdialog.inc */
static void quit_to_main_menu(const char *from);
static int a_AddStatsBook(VM *Lx, Value *a, int n);      /* T44: statsbook.inc */
static void tip_register(void); static void tip_frame(double dt); static void tip_draw(Painter *pt); static void tip_reset(void);   /* tooltip.inc */
static void ah_draw(Painter *pt); static int hint_click(int x, int y); static int hint_close_newest(void); static void hint_autoskip(void);   /* minigame.inc: the arrow hints */
static int a_DoTimedModeTSTransition(VM *Lx, Value *a, int n); static int a_EnableBoardForTMCheckpointContinuation(VM *Lx, Value *a, int n);
extern int eng_resume_pending; static void profile_fresh_battle(void);     /* T42: engine.c */
static int c_CanShowTilePips(VM *Lx, Value *a, int n);   /* T36: options.inc */
void eng_options_draw(struct Painter *pt); void eng_options_mouse(int x, int y, int down); void eng_options_key(int key); int eng_options_active(void); void eng_options_open(const char *from);
static void bm_mouse(int x, int y, int down);
static int menu_button_hit(int x, int y);
static void draw_cel(Painter *pt, const char *id, int cel, int x, int y);
static int player_stunned(void);
static void stun_dismiss(const char *how);
static int in_grid_rect(int x, int y);
extern int eng_debug_chapter, eng_debug_stage, eng_debug_book, eng_debug_prior_done;
static int g_arena;          /* T44: this engine's battle is the Arena (timed mode) */
int eng_arena;
static int g_book = 1;                 /* the book being played (1 unless a debug start chose another) */
static int g_board_made;               /* the board was made with the battle screen in this start */
static int board_make(void);
static TickSched g_ts;                 /* the 100 Hz schedule (eng_battle_update) */
static Value g_screen_g = {0};
static void set_global_from_linked(const char *glob, Value cobj) {
    Value tab = global_v("gLinkedObjectTable");
    if (tab.t == T_TABLE) table_sets(L, L->globals, glob, table_get(tab.v.h, cobj));
}
/* the classes the C++ instantiates must be loaded first: the exe dofile()s scripts/BattleEngine.lua itself (docs/engine_api.md); the others are loaded the same way here */
static void ensure_class(const char *cls, const char *file) {
    Value tab = global_v("gLinkedClasses"), ctor = global_v("gLinkedClassConstructors");
    if ((tab.t == T_TABLE && table_gets(tab.v.h, cls).t != T_NIL) || (ctor.t == T_TABLE && table_gets(ctor.v.h, cls).t != T_NIL)) return;
    Value f = vstr(vm_cstr(file));
    eng_log("load class %s: dofile(%s)", cls, file);
    call_fn("dofile", lookup("dofile"), &f, 1, NULL);
}
static int create_linked(const char *cls, Value cobj) {
    ensure_class(cls, !strcmp(cls, "BattleEngine") ? "scripts/BattleEngine.lua" : !strcmp(cls, "TileEngine") ? "scripts/TileEngine.lua" :
                      !strcmp(cls, "Board") ? "scripts/Board.lua" : !strcmp(cls, "BookManager") ? "scripts/BookManager.lua" :
                      !strcmp(cls, "ArrowHintManager") ? "scripts/ArrowHintManager.lua" : !strcmp(cls, "ArrowHint") ? "scripts/ArrowHint.lua" :
                      !strcmp(cls, "TreasureScreen") ? "scripts/TreasureScreen.lua" : "");
    Value args[2] = {vstr(vm_cstr(cls)), cobj};
    return call_fn("CreateLinkedObject", lookup("CreateLinkedObject"), args, 2, NULL);
}
/* gCApp:StartLoadChapterResources(continuing, list): the C++ loaded the list (images load on first use here, the pams were loaded by
 * PAMAnimator:new already) and created the battle widgets. Evidence: Book:StartGame treats an existing gBoard as "continuing",
 * and the code after this call uses gBoard/gBattleEngine. TODO(verify) order of creation. Returns true. */
/* ---- arrow hints (the tutorial's pointing bubbles: Lex's low-health hint fires after the first attack). C++ widgets in the original: an ArrowHintManager
 * (the exe registers AddArrowHint, DeleteArrowHint, GetArrowHint, GetArrowHintById, DeleteAllArrowHints, DontDrawArrowHints, DisableArrowHints, SetDrawPriority)
 * whose Lua side sets gArrowHintManager = theCObj, and ArrowHint objects (AddText, SetFont, SetCallback, SetPulseValues, SetDir, SetHotSpot, ...), each linked to a
 * Lua ArrowHint (scripts read gLinkedObjectTable[hint].DirLeft). Not drawn yet: AddArrowHint returns a real hint object so the scripts go on, every hint method is a
 * stub logged once when reached ("stub (silent) native ArrowHint:..."); callbacks never fire. TODO: draw them (needs a native screenshot of a hint). ---- */
static int g_nhint;
static int c_AddArrowHint(VM *Lx, Value *a, int n) {
    (void)Lx;
    Value h = new_object(reg("ArrowHint"), "__hint", ++g_nhint);
    if (n > 1) table_sets(L, h.v.h, "_id", a[1]);
    Value keep = table_gets(L->registry, "eng_hints");
    if (keep.t != T_TABLE) { keep = vtab(vm_newtable()); table_sets(L, L->registry, "eng_hints", keep); }
    table_set(L, keep.v.h, n > 1 ? a[1] : vnum(-g_nhint), h);           /* by id (GetArrowHintById); also keeps it alive */
    create_linked("ArrowHint", h);
    table_sets(L, h.v.h, "_closeable", vbool(n > 2 && a[2].t == T_BOOL && a[2].v.b));   /* AddArrowHint(id, closeable): a click on it (or R) closes it (minigame.inc) */
    eng_log("arrow hint %g added", n > 1 && a[1].t == T_NUM ? a[1].v.n : -1.0);
    return vm_ret(L, h);
}
static int c_GetArrowHintById(VM *Lx, Value *a, int n) {
    (void)Lx;
    Value keep = table_gets(L->registry, "eng_hints");
    return vm_ret(L, keep.t == T_TABLE && n > 1 ? table_get(keep.v.h, a[1]) : NILV);
}
static int s_LoadPAMFile(VM *Lx, Value *a, int n);
static int a_StartLoadChapterResources(VM *Lx, Value *a, int n) {
    (void)Lx;
    /* the list: mType 1 = a resources.xml group by name (lazy here), 2 = a pam (mString file, mStrParameter callback, mIntParameter id): loaded now,
     * as sexy.LoadPAMFile would. Entries are 0-based. TODO(verify) other types (0 appears in cheat.lua only). */
    if (n > 2 && a[2].t == T_TABLE) {
        int cnt = table_len(a[2].v.h), pams = 0, groups = 0;
        for (int i = 0; i < cnt; i++) {
            Value e = table_get(a[2].v.h, vnum(i));
            if (e.t != T_TABLE) continue;
            Value ty = idx_get(e, "mType"), f = idx_get(e, "mString"), cb = idx_get(e, "mStrParameter"), id = idx_get(e, "mIntParameter");
            if (ty.t == T_NUM && (int)ty.v.n == 2 && f.t == T_STR) {
                Value args[3] = {f, cb.t == T_STR ? cb : vstr(vm_cstr("")), id};
                s_LoadPAMFile(Lx, args, 3);
                pams++;
            } else if (ty.t == T_NUM && (int)ty.v.n == 1) groups++;
        }
        eng_log("load: %d entries: %d pam(s) loaded, %d resource group(s) (images load on first use)", cnt, pams, groups);
    }
    if (global_v("gBoard").t == T_NIL && !g_mg_on) {
        g_board_c = new_cobj("Board");
        table_sets(L, L->registry, "eng_board_c", g_board_c);
        create_linked("Board", g_board_c);
        table_sets(L, L->globals, "gBoard", g_board_c);              /* Board.Init does this itself; kept for clarity */
        g_te_c = new_cobj("TileEngine");
        table_sets(L, L->registry, "eng_te_c", g_te_c);
        create_linked("TileEngine", g_te_c);
        g_be_c = new_cobj("BattleEngine");
        table_sets(L, L->registry, "eng_be_c", g_be_c);
        create_linked("BattleEngine", g_be_c);
        set_global_from_linked("gBattleEngine", g_be_c);
        /* the BattleEngine states: C++ constants (the exe registers the names BE_UNDEFINED .. BE_MISC, in this order, next to SetState/GetState; no script
         * defines them). Without them every SetState(self.BE_IDLE) stored nil and UpdateState never saw an idle state, so no attack could start (M5).
         * Values = the exe's string order, TODO(verify): only their distinctness matters to the scripts (no script compares a BattleEngine state with a number).
         * Set on the BattleEngine class (self.BE_X and gbe.BE_X both reach it) and as globals. */
        static const char *const be_states[] = {"BE_UNDEFINED", "BE_INITIALIZED", "BE_IDLE", "BE_PRE_ATTACK", "BE_ATTACK", "BE_DEFEND", "BE_SWAP",
                                                "BE_RESTART_BATTLE", "BE_DYING", "BE_END_CHAPTER", "BE_MISC", NULL};
        Value be = global_v("gBattleEngine");
        Value cls = be.t == T_TABLE && be.v.h->meta ? table_gets(be.v.h->meta, "__index") : NILV;
        for (int i = 0; be_states[i]; i++) {
            if (cls.t == T_TABLE) table_sets(L, cls.v.h, be_states[i], vnum(i));
            table_sets(L, L->globals, be_states[i], vnum(i));
        }
        eng_log("battle: BE_UNDEFINED..BE_MISC = 0..10 on the BattleEngine class (C++ constants, values TODO(verify))");
        /* the board's tiles as soon as the board and tile engine exist, before the first enemy is made: the C++ battle screen had them (the Sphinx's
         * HasBeenCreated reads all 16 when it is created, Book 2 ch. 4) */
        board_make();
    }
    if (global_v("gArrowHintManager").t == T_NIL) {
        Value ahm = new_object(reg("ArrowHintManager"), "__ahm", ++g_cobj_n);
        table_sets(L, L->registry, "eng_ahm", ahm);
        create_linked("ArrowHintManager", ahm);                          /* ArrowHintManager:Init sets gArrowHintManager = theCObj */
        Value ah = global_v("ArrowHint");                                  /* the hint directions: C++ fields read through the linked Lua object (DirLeft/DirRight/DirDown
                                                                            * in the exe; DirUp in Lex.lua). Values are a guess, TODO(verify) */
        static const char *const dirs[] = {"DirLeft", "DirRight", "DirUp", "DirDown", NULL};
        if (ah.t != T_TABLE) { Value f = vstr(vm_cstr("scripts/ArrowHint.lua")); call_fn("dofile", lookup("dofile"), &f, 1, NULL); ah = global_v("ArrowHint"); }
        for (int i = 0; dirs[i] && ah.t == T_TABLE; i++) table_sets(L, ah.v.h, dirs[i], vnum(i));
    }
    return vm_ret(L, vbool(1));
}
/* ---- tooltips: gCApp:MakeTooltip(...) returns a C++ tooltip object; the battle only needs it to exist (tooltips are not drawn yet) ---- */
static Value new_tooltip(void) { return new_object(reg("Tooltip"), "__tip", ++g_cobj_n); }
static int a_MakeTooltip(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, new_tooltip()); }
static int a_RegistryRead(VM *Lx, Value *a, int n) { (void)Lx; return n > 1 ? vm_ret(L, a[1]) : 0; }   /* TODO(verify): second arg = default; nothing is stored yet */
/* Board methods whose answer matters for the flow and whose "off" value is known: not zooming, not paused, no overlays, the cursor is not over the grid. Logged once. */
static int c_false(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(0)); }
/* ---- the board (C++ in the original): the grid, its tiles, the three buttons. Only what M2 draws; every other gBoard method is a logged stub. ---- */
#define GRID_X 301      /* DEFAULT_GRID_X / DEFAULT_GRID_Y in main.lua */
#define GRID_Y 309
#define GRID_N 4        /* gTilesWide / gTilesHigh in common.lua */
static Value g_grid[GRID_N * GRID_N];
static int g_attack_disabled = 0, g_scramble_visible = 1, g_scramble_disabled = 0;
static int c_GridGetTile(VM *Lx, Value *a, int n) {      /* (col, row) -> the tile object, nil outside */
    (void)Lx;
    int col = (int)num_arg(a, n, 1, -1), row = (int)num_arg(a, n, 2, -1);
    if (g_mg_on) return vm_ret(L, mg_pool_tile(col, row));        /* T43: a mini-game's pool (Word Master looks its letters up by place) */
    if (col < 0 || col >= GRID_N || row < 0 || row >= GRID_N || g_grid[row * GRID_N + col].t != T_TABLE) return vm_ret(L, NILV);
    return vm_ret(L, g_grid[row * GRID_N + col]);
}
static int c_SetScrambleVisible(VM *Lx, Value *a, int n) { (void)Lx; g_scramble_visible = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
/* the chapter 4 tutorial (Tutorial.lua:160/242, BattleEngine.lua:4907): while true, a disabled Scramble button keeps its normal look (it is still disabled).
 * TODO(verify) against the original; inferred from the name and the call sites. */
static int g_scramble_normal_look;
static int c_ScrambleUseNormalForDisabled(VM *Lx, Value *a, int n) { (void)Lx; g_scramble_normal_look = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
/* tile:MaxAlpha() (Tutorial.lua:819, the free gem in chapter 6, after the Lua tile's SetAlpha(255)): the C++ tile's alpha to full. Our tiles are always drawn
 * opaque, so nothing to do. TODO(verify) */
static int c_MaxAlpha(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return 0; }
/* gBoard:DoLevelUp(on) (BattleEngine:DoLevelUp / OnLevelUpComplete): the C++ Board's level-up mode. The scripts draw the level-up (LevelupEffect) and
 * dismiss it on a click (gBattleEngine:MouseDown, which our clicks reach through gLuaBoard); the board takes no tile input meanwhile. TODO(verify) what else
 * the C++ did in this mode. gBoard:AllowTooltips(on): the board's tooltips (we draw none yet): remembered only. */
static int g_levelup_mode, g_allow_tooltips = 1;
static int c_DoLevelUp(VM *Lx, Value *a, int n) {
    (void)Lx; g_levelup_mode = n > 1 && a[1].t == T_BOOL && a[1].v.b;
    eng_log("board: level-up mode %s", g_levelup_mode ? "on (the scripts' level-up screen; a click or Cross dismisses it)" : "off");
    return 0;
}
static int c_AllowTooltips(VM *Lx, Value *a, int n) { (void)Lx; g_allow_tooltips = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
/* The overkill zoom (Lex:HandleOverkill: gBoard:SetZoomCoords(800, 0); gBoard:DoZoom(true)). The C++ Board zoomed the view toward the anchor and back; exe
 * strings: DoZoom, SetZoomCoords, GetZoomValue, DoingZoomEffect, and the callbacks gBattleEngine:ZoomInComplete (the overkill banner starts to float up) and
 * ZoomEffectComplete. The scripts widen their arena clip by GetZoomValue (0..1) toward the full screen height, so the whole frame is scaled here around the
 * anchor. TODO(verify) all numbers (no clip of the original's zoom yet): ZOOM_MAX, the in/hold/out times. */
/* The owner (2026-11-22): "the camera slowly zooms in and stops zooming as Lex attacks and slows down the attack, once the attack is completed it zooms out
 * quickly". So: in over ZOOM_IN_S, held while the attack (and the enemy's death) plays, the game at ZOOM_SLOW speed from the start of the zoom until the
 * attack is over, then out over ZOOM_OUT_S at normal speed. TODO(verify) the numbers against a clip. */
#define ZOOM_MAX 1.35
#define ZOOM_IN_S 1.20
#define ZOOM_HOLD_MAX_S 6.0
#define ZOOM_OUT_S 0.25
#define ZOOM_SLOW 0.5
static double g_zoom_ax = 800, g_zoom_ay = 0, g_zoom_t; static int g_zoom_phase;    /* 0 off, 1 in, 2 hold, 3 out */
static double zoom_value(void) {
    if (g_zoom_phase == 1) { double u = g_zoom_t / ZOOM_IN_S; return u > 1 ? 1 : u; }
    if (g_zoom_phase == 2) return 1;
    if (g_zoom_phase == 3) { double u = 1 - g_zoom_t / ZOOM_OUT_S; return u < 0 ? 0 : u; }
    return 0;
}
static int zoom_attack_over(void) { return g_be_state != 4 && g_be_state != 8; }   /* not ATTACK, not DYING */
double eng_zoom_time_scale(void) { return g_zoom_phase == 1 || g_zoom_phase == 2 ? ZOOM_SLOW : 1.0; }
static void zoom_tick(double dt) {
    if (!g_zoom_phase) return;
    g_zoom_t += dt;
    if (g_zoom_phase == 1 && g_zoom_t >= ZOOM_IN_S) { g_zoom_phase = 2; g_zoom_t = 0; call_global_m("gBattleEngine", "ZoomInComplete", NULL, 0, NULL); }
    else if (g_zoom_phase == 2 && (zoom_attack_over() || g_zoom_t >= ZOOM_HOLD_MAX_S)) { g_zoom_phase = 3; g_zoom_t = 0; }
    else if (g_zoom_phase == 3 && g_zoom_t >= ZOOM_OUT_S) { g_zoom_phase = 0; g_zoom_t = 0; eng_log("board: zoom done"); call_global_m("gBattleEngine", "ZoomEffectComplete", NULL, 0, NULL); }
}
static int c_SetZoomCoords(VM *Lx, Value *a, int n) { (void)Lx; g_zoom_ax = num_arg(a, n, 1, 800); g_zoom_ay = num_arg(a, n, 2, 0); return 0; }
static int c_DoZoom(VM *Lx, Value *a, int n) {
    (void)Lx; int on = n > 1 && a[1].t == T_BOOL && a[1].v.b;
    if (on) { g_zoom_phase = 1; g_zoom_t = 0; eng_log("board: zoom toward %.0f,%.0f (an overkill)", g_zoom_ax, g_zoom_ay); }
    else if (g_zoom_phase && g_zoom_phase != 3) { double z = zoom_value(); g_zoom_phase = 3; g_zoom_t = (1 - z) * ZOOM_OUT_S; }
    return 0;
}
static int c_DoingZoomEffect(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(g_zoom_phase != 0)); }
static int c_GetZoomValue(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vnum(zoom_value())); }
/* a painter that scales everything around the anchor by s (the zoom), passing it on to the real one */
typedef struct { Painter base; Painter *in; double s, ax, ay, ox, oy; } ZoomPainter;     /* ox, oy: the hit shake (extra effects) */
static float zx(ZoomPainter *z, double x) { return (float)(z->ax + (x - z->ax) * z->s + z->ox); }
static float zy(ZoomPainter *z, double y) { return (float)(z->ay + (y - z->ay) * z->s + z->oy); }
static void zp_blit(Painter *p, const char *key, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint) {
    ZoomPainter *z = (ZoomPainter *)p;
    GfxQuad q; memset(&q, 0, sizeof q);
    q.sx = sx; q.sy = sy; q.sw = sw; q.sh = sh; q.dx = zx(z, dx); q.dy = zy(z, dy); q.dw = (float)(sw * z->s); q.dh = (float)(sh * z->s);
    q.r = tint ? tint->r : 255; q.g = tint ? tint->g : 255; q.b = tint ? tint->b : 255; q.a = tint ? tint->a : 255; q.blend = GFX_BLEND_ALPHA;
    z->in->draw_quad(z->in, key, img, &q);
}
static void zp_fill(Painter *p, int x, int y, int w, int h, Rgba c) {
    ZoomPainter *z = (ZoomPainter *)p;
    int x0 = (int)zx(z, x), y0 = (int)zy(z, y), x1 = (int)(zx(z, x + w) + 0.999f), y1 = (int)(zy(z, y + h) + 0.999f);
    z->in->fill(z->in, x0, y0, x1 - x0, y1 - y0, c);
}
static void zp_quad(Painter *p, const char *key, const Image *img, const GfxQuad *q0) {
    ZoomPainter *z = (ZoomPainter *)p; GfxQuad q = *q0;
    q.dx = zx(z, q0->dx); q.dy = zy(z, q0->dy); q.dw = (float)(q0->dw * z->s); q.dh = (float)(q0->dh * z->s); q.cx = (float)(q0->cx * z->s); q.cy = (float)(q0->cy * z->s);
    z->in->draw_quad(z->in, key, img, &q);
}
static void zp_clip(Painter *p, int x, int y, int w, int h) {
    ZoomPainter *z = (ZoomPainter *)p;
    if (!z->in->clip) return;
    if (w <= 0) { z->in->clip(z->in, x, y, w, h); return; }
    int x0 = (int)zx(z, x), y0 = (int)zy(z, y), x1 = (int)(zx(z, x + w) + 0.999f), y1 = (int)(zy(z, y + h) + 0.999f);
    z->in->clip(z->in, x0, y0, x1 - x0, y1 - y0);
}
static double g_shake_t, g_shake_len, g_shake_amp;     /* the hit shake (extra effects): time left, length, amplitude in game px */
static Painter *zoom_wrap(ZoomPainter *z, Painter *in) {
    double v = zoom_value();
    double ox = 0, oy = 0;
    if (g_shake_t > 0 && g_shake_len > 0) {            /* a decaying wobble: about 6 swings, fading out */
        double u = 1 - g_shake_t / g_shake_len, a = g_shake_amp * (1 - u) * (1 - u);
        ox = a * sin(u * 37.0); oy = a * 0.6 * sin(u * 29.0 + 1.3);
    }
    if (v <= 0 && ox == 0 && oy == 0) return in;
    v = v > 0 ? v * v * (3 - 2 * v) : 0;           /* smoothstep */
    z->base.blit = zp_blit; z->base.fill = zp_fill; z->base.draw_quad = zp_quad; z->base.clip = in->clip ? zp_clip : NULL;
    z->in = in; z->s = 1 + (ZOOM_MAX - 1) * v; z->ax = g_zoom_ax; z->ay = g_zoom_ay; z->ox = ox; z->oy = oy;
    return &z->base;
}
static int c_SetScrambleDisabled(VM *Lx, Value *a, int n) { (void)Lx; g_scramble_disabled = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
static int c_SetAttackDisabled(VM *Lx, Value *a, int n) { (void)Lx; g_attack_disabled = n > 1 && a[1].t == T_BOOL && a[1].v.b; return 0; }
/* ---- the dictionary (data/compressed.txt, format verified in CLAUDE.md): optional decimal prefix length + suffix per line, the prefix carries over when
 * omitted; word = previous[:prefix] + suffix. Decoded once into one pool, in file order (alphabetical: binary search; checked at load). ---- */
static char *g_dpool; static unsigned *g_doff; static unsigned g_dn; static int g_dict_state;   /* 0 not loaded, 1 loaded, -1 failed */
static int dict_load(void) {
    if (g_dict_state) return g_dict_state > 0;
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    size_t len = 0;
    unsigned char *raw = fs_read("data/compressed.txt", &len);
    if (!raw) { g_dict_state = -1; eng_log("dictionary: data/compressed.txt not found, no word is valid"); return 0; }
    g_dpool = (char *)malloc(len * 3 + 16);
    g_doff = (unsigned *)malloc(sizeof(unsigned) * (len / 2 + 16));
    if (!g_dpool || !g_doff) {                         /* T35: seen on the Vita when the heap was full (a crash writing through NULL) */
        eng_log("dictionary: out of memory (%lu + %lu bytes), no word is valid", (unsigned long)(len * 3 + 16), (unsigned long)(sizeof(unsigned) * (len / 2 + 16)));
        free(g_dpool); free(g_doff); g_dpool = NULL; g_doff = NULL; free(raw); g_dict_state = -1; return 0;
    }
    size_t o = 0; unsigned n = 0, unsorted = 0; char cur[96] = ""; unsigned prefix = 0;
    for (size_t i = 0; i < len;) {
        size_t j = i;
        while (j < len && raw[j] != '\n' && raw[j] != '\r') j++;
        if (j > i) {
            size_t k = i; unsigned pf = 0; int has = 0;
            while (k < j && raw[k] >= '0' && raw[k] <= '9') { pf = pf * 10 + (unsigned)(raw[k] - '0'); k++; has = 1; }
            if (has) prefix = pf;
            size_t sl = j - k;
            if (prefix > strlen(cur)) prefix = (unsigned)strlen(cur);
            if (prefix + sl < sizeof cur) {
                memcpy(cur + prefix, raw + k, sl); cur[prefix + sl] = 0;
                if (n && strcmp(g_dpool + g_doff[n - 1], cur) > 0) unsorted++;
                g_doff[n++] = (unsigned)o; memcpy(g_dpool + o, cur, prefix + sl + 1); o += prefix + sl + 1;
            }
        }
        i = j + 1;
    }
    free(raw);
    g_dn = n; g_dict_state = 1;
    eng_log("dictionary: %u words decoded (%lu KB) in %.0f ms, %u out of order", n, (unsigned long)(o / 1024), vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0.0, unsorted);
    return 1;
}
int eng_dict_check(const char *word) {
    if (!word || strlen(word) < 3 || !dict_load()) return 0;
    char lw[64]; size_t l = strlen(word);
    if (l >= sizeof lw) return 0;
    for (size_t i = 0; i <= l; i++) lw[i] = (char)tolower((unsigned char)word[i]);
    unsigned lo = 0, hi = g_dn;
    while (lo < hi) { unsigned mid = (lo + hi) / 2; int c = strcmp(g_dpool + g_doff[mid], lw); if (c == 0) return 1; if (c < 0) lo = mid + 1; else hi = mid; }
    return 0;
}
static int c_ValidateWord(VM *Lx, Value *a, int n) { (void)Lx; const char *w = str_arg(a, n, 1); return vm_ret(L, vbool(w && eng_dict_check(w))); }

/* ---- the letters (T32, T34). The original chose them in C++ (docs/battle_questions.md 8-9). T34: the base table is the exe's own, found in the game's data
 * by tools/exe_letterfreq.py (make overlay; the exe's values are fixed point << 8) and read here from the overlay's properties/letterfreq.txt, so nothing from
 * the exe is in git. Without that file: English letter frequency x 100 (Lewand; same scale, the exe's table sums to ~97,000). The exe called
 * gTileEngine:GetExtraLetterFreq(letter) (an exe string), which adds the enabled treasures' bonuses (Hope of Qua: +600 for Q, the exe table's own scale).
 * Vowel balance (ours, TODO(verify): the exe's board rule is not read): the board aims at ~40% vowels (A E I O U, the scripts' VOWELS without Y): more
 * than 1.5 below that, vowels are drawn 3x as often; more than 1.5 above, a third as often. The scripts' forced boards come first
 * (Book:GetInitialChapterLetterDistro: the chapter 2 and chapter 4 tutorials). ---- */
static const char *g_fixed_board;
void eng_battle_fix_board(const char *letters16) { g_fixed_board = letters16; }
static unsigned long rand_next(void) { g_rand = g_rand * 1103515245u + 12345u; return (g_rand >> 1) & 0x7FFFFFFFUL; }   /* the same generator as sexy.NextRand */
static int LETTER_FREQ[26] = {817, 149, 278, 425, 1270, 223, 202, 609, 697, 15, 77, 403, 241, 675, 751, 193, 10, 599, 633, 906, 276, 98, 236, 15, 197, 7};
static int g_freq_state;                              /* 0 not read, 1 the exe's table (overlay), -1 the English fallback */
static void letter_table(void) {                      /* properties/letterfreq.txt: 26 lines "A 9420" (tools/exe_letterfreq.py) */
    if (g_freq_state) return;
    g_freq_state = -1;
    size_t len = 0; unsigned char *raw = fs_read("properties/letterfreq.txt", &len);
    int w[26], n = 0, found = raw != NULL;
    if (raw) {
        char *t = (char *)malloc(len + 1); memcpy(t, raw, len); t[len] = 0; free(raw);
        for (char *line = strtok(t, "\r\n"); line && n < 26; line = strtok(NULL, "\r\n")) {
            char c; int v; if (sscanf(line, " %c %d", &c, &v) == 2 && c == 'A' + n && v > 0) w[n++] = v; else break;
        }
        free(t);
    }
    if (n == 26) { memcpy(LETTER_FREQ, w, sizeof w); g_freq_state = 1; eng_log("letters: the exe's table (properties/letterfreq.txt)"); }
    else eng_log("letters: properties/letterfreq.txt %s: English frequencies (make overlay extracts the exe's table)", found ? "malformed" : "not found");
}
static int g_extra_freq[26], g_extra_valid;          /* the treasures' bonuses, asked once per board fill (letter_extras) */
static void letter_extras(void) {
    letter_table();
    memset(g_extra_freq, 0, sizeof g_extra_freq); g_extra_valid = 1;
    Value te = global_v("gTileEngine");
    if (te.t != T_TABLE || idx_get(te, "GetExtraLetterFreq").t != T_LFUNC) return;
    for (int l = 0; l < 26; l++) {
        char ls[2] = {(char)('A' + l), 0}; Value lv = vstr(vm_cstr(ls)), r = NILV;
        if (call_m(te, "GetExtraLetterFreq", &lv, 1, &r) >= 0 && r.t == T_NUM && r.v.n > 0) g_extra_freq[l] = (int)r.v.n;
    }
}
static int is_vowel(char c) { return c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U'; }
static char draw_letter_v(int vowels_now, int filled) {   /* filled: tiles on the board besides this one; the balance aims at ~40% vowels */
    if (!g_extra_valid) letter_extras();
    double want = 0.4 * (filled + 1);
    int w[26], total = 0;
    for (int l = 0; l < 26; l++) {
        w[l] = LETTER_FREQ[l] + g_extra_freq[l];
        if (is_vowel((char)('A' + l))) { if (vowels_now + 1.5 < want) w[l] *= 3; else if (vowels_now > want + 1.5) w[l] /= 3; }
        total += w[l];
    }
    int r = (int)(((rand_next() >> 7) % (unsigned long)total));   /* the LCG's high bits: its low bits repeat with a short period */
    int k = 0; while (k < 25 && r >= w[k]) { r -= w[k]; k++; }
    return (char)('A' + k);
}
static int board_vowels(int *filled);
static char draw_letter(void) { int f = 0, v = board_vowels(&f); return draw_letter_v(v, f); }
static void make_board(char out[GRID_N * GRID_N + 1]) {
    Value d = NILV;                                    /* a forced board (the tutorials) */
    Value bm = global_v("gBookManager");
    if (bm.t == T_TABLE && idx_get(bm, "GetInitialChapterLetterDistro").t == T_LFUNC) call_global_m("gBookManager", "GetInitialChapterLetterDistro", NULL, 0, &d);
    if (d.t == T_STR && d.v.s->len == GRID_N * GRID_N) { snprintf(out, GRID_N * GRID_N + 1, "%s", d.v.s->s); eng_log("board: the chapter's forced letters %s", out); return; }
    g_extra_valid = 0;
    int vowels = 0;
    for (int i = 0; i < GRID_N * GRID_N; i++) { out[i] = draw_letter_v(vowels, i); if (is_vowel(out[i])) vowels++; }
    out[GRID_N * GRID_N] = 0;
}

/* ---- tiles and the word row (M3). The selected tiles leave the grid and sit in a row centred on x 400 (frame 04: P L A at 305, 355, 405 with a fourth slot at 455
 * means a 4-tile row centred on 400), tile tops at y 128 (tops at y 131 in the frame), pitch 50. Moves take MOVE_SECS (guess). Everything about the rules
 * (any tile, any order, 3+ letters) is the readme's; the callbacks are the Lua hooks the scripts define (CanSelect, Selected, TileStartedMoving, TileStoppedMoving,
 * TileXYChanged, ValidWordSpelled, DeselectedAllTiles). ---- */
#define ROW_Y 128
#define MOVE_SECS 0.15
typedef struct { double x, y, fx, fy, tx, ty, t; int moving, falling; } TileMove;   /* falling: a refill fall (eased like gravity, FALL_SECS) */
#define FALL_SECS 0.3
static TileMove g_tm[GRID_N * GRID_N];
static int g_word[GRID_N * GRID_N], g_nword, g_valid, g_hover = -1, g_cursor = -1, g_mx = -1, g_my = -1, g_attack_down;
static PamAnim *g_attack_fx;
static int g_attack_fired;
static Value tile_lua(int i) {
    Value tab = global_v("gLinkedObjectTable");
    return tab.t == T_TABLE ? table_get(tab.v.h, g_grid[i]) : NILV;
}
static int g_submitted;                 /* a word was submitted and its tiles have not left yet: no selection, Attack dim */
static double g_atk_hp0;                /* the enemy's health when the word was submitted (logged with the damage when Lex's attack is over) */
static char g_atk_word[64];
static double enemy_health(void) { Value e = idx_get(global_v("gBattleEngine"), "mEnemyPtr"), h = idx_get(e, "mHealth"); return h.t == T_NUM ? h.v.n : -1; }
static int in_word(int i) { for (int k = 0; k < g_nword; k++) if (g_word[k] == i) return k; return -1; }
static int on_board(int i) { return g_grid[i].t == T_TABLE && in_word(i) < 0; }   /* a tile in the cell, not in the word row (cells are empty between an attack and the refill) */
static void cell_xy(int i, double *x, double *y) { *x = GRID_X + (i % GRID_N) * 50; *y = GRID_Y + (i / GRID_N) * 50; }
static void slot_xy(int k, int n, double *x, double *y) { *x = 400 - n * 25 + k * 50; *y = ROW_Y; }
static void move_tile(int i, double tx, double ty) {
    TileMove *m = &g_tm[i];
    if (m->tx == tx && m->ty == ty && (m->moving || (m->x == tx && m->y == ty))) return;
    if (!m->moving) { Value args[2] = {g_grid[i], vbool(1)}; call_global_m("gTileEngine", "TileStartedMoving", args, 2, NULL); }
    m->fx = m->x; m->fy = m->y; m->tx = tx; m->ty = ty; m->t = 0; m->moving = 1;
}
static void layout(void) {
    for (int k = 0; k < g_nword; k++) { double x, y; slot_xy(k, g_nword, &x, &y); move_tile(g_word[k], x, y); }
    for (int i = 0; i < GRID_N * GRID_N; i++) if (on_board(i)) { double x, y; cell_xy(i, &x, &y); move_tile(i, x, y); }
}
static void tiles_move_tick(void) {
    for (int i = 0; i < GRID_N * GRID_N; i++) {
        TileMove *m = &g_tm[i];
        if (!m->moving) continue;
        m->t += 0.01 / (m->falling ? FALL_SECS : MOVE_SECS);
        int done = m->t >= 1;
        double tt = m->t < 0 ? 0 : m->t;                                  /* t < 0: a delayed fall (the scramble's extra effect) */
        double f = done ? 1 : m->falling ? tt * tt : tt;          /* a fall speeds up (t^2); slides to and from the row are linear. TODO(verify) both (question 17) */
        m->x = m->fx + (m->tx - m->fx) * f; m->y = m->fy + (m->ty - m->fy) * f;
        Value args[3] = {g_grid[i], vnum(m->x), vnum(m->y)};
        call_global_m("gTileEngine", "TileXYChanged", args, 3, NULL);
        if (done) {
            m->moving = 0; m->falling = 0;
            int others = 0;
            for (int j = 0; j < GRID_N * GRID_N; j++) if (g_tm[j].moving) others = 1;
            Value a2[2] = {g_grid[i], vbool(!others)};
            call_global_m("gTileEngine", "TileStoppedMoving", a2, 2, NULL);
        }
    }
}
/* the spelled word, Qu spelled QU; returns its length in letters */
static int word_text(char *out, int outsz) {
    int o = 0;
    for (int k = 0; k < g_nword; k++) {
        Value l = idx_get(tile_lua(g_word[k]), "mLetter");
        const char *ls = l.t == T_STR ? l.v.s->s : "?";
        for (const char *p = !strcmp(ls, "Q") ? "QU" : ls; *p && o < outsz - 1; p++) out[o++] = *p;
    }
    out[o] = 0;
    return o;
}
static void attack_fx_start(void) {
    if (!g_attack_fx) {
        char err[200];
        g_attack_fx = pam_anim_load("images/pam/fx_attackbutton.pam", NULL, NULL, err, sizeof err);   /* EnableAttackBtnPAM's file; no script id */
        if (!g_attack_fx) { eng_log("attack button glow: %s", err); return; }
    }
    pam_anim_play(g_attack_fx, "effect");
}
/* the word changed: the C++ asked the dictionary and told the scripts (TileEngine:ValidWordSpelled(is_valid, n, tiles...)) */
static void word_changed(void) {
    char w[64];
    word_text(w, sizeof w);
    int was = g_valid;
    g_valid = g_nword >= 3 && eng_dict_check(w);
    /* T5: the button's disabled state is recomputed with the word (TODO(verify), inferred): in a battle the scripts only ever disable Attack
     * (CreatureBaseClass:Purify when the board holds no valid word after a win, StunEffect), never re-enable it; only the minigames call
     * SetAttackDisabled(false). Kept sticky, Attack stayed grey for the whole next stage. Cleared before ValidWordSpelled so a script can disable it again there. */
    g_attack_disabled = 0;
    Value args[2 + GRID_N * GRID_N];
    args[0] = vbool(g_valid); args[1] = vnum(g_nword);
    for (int k = 0; k < g_nword; k++) args[2 + k] = g_grid[g_word[k]];
    call_global_m("gTileEngine", "ValidWordSpelled", args, 2 + g_nword, NULL);
    if (g_valid && !was) attack_fx_start();
    eng_log("word: %s (%d tiles) -> %s", g_nword ? w : "(empty)", g_nword, g_valid ? "valid" : g_nword < 3 ? "too short or incomplete" : "not in the dictionary");
}
static void set_hover(int i) {
    if (i == g_hover) return;
    if (g_hover >= 0) { Value t = tile_lua(g_hover); Value a = vbool(0); table_sets(L, g_grid[g_hover].v.h, "_hil", vbool(0)); if (t.t == T_TABLE) call_m(t, "Hilited", &a, 1, NULL); }
    g_hover = i;
    if (i >= 0) { Value t = tile_lua(i); Value a = vbool(1); table_sets(L, g_grid[i].v.h, "_hil", vbool(1)); if (t.t == T_TABLE) call_m(t, "Hilited", &a, 1, NULL); }
}
/* the D-pad cursor (rules: src/engine/gridcur.c). It rests only on tiles still on the board. g_cur_dir: the last direction pressed; g_cur_hidden: the board
 * ran out of tiles under an active cursor (it comes back when tiles return); g_cur_pad: the last input was the pad, so the hover glow follows the cursor. */
static int g_cur_dir, g_cur_hidden, g_cur_last, g_cur_pad;
/* T2: the pad focus can also rest on a button below the grid (gridcur_focus_move): g_focus = 0 on the grid (g_cursor), or GC_FOCUS_SCRAMBLE/ATTACK/MENU.
 * g_focus_col: the column the focus left the grid from (Up from Attack returns there). g_cursor keeps its tile while a button has the focus. */
static int g_focus, g_focus_col;
static int attack_lit(void);
static int focus_en(void) {                     /* the buttons that can take the focus: grey ones are skipped (the owner's choice) */
    return (attack_lit() ? GC_EN_ATTACK : 0) | (g_scramble_visible && !g_scramble_disabled ? GC_EN_SCRAMBLE : 0) | GC_EN_MENU;
}
static void set_hover(int i);
/* the focused button turned grey (Attack after the submit, or the word stopped being valid): the focus goes back to the grid */
static void cursor_fix(void);
static void focus_check(void) {
    if (!g_focus || gridcur_focus_enabled(g_focus, focus_en())) return;
    g_focus = 0;
    cursor_fix();
    if (g_cur_pad && g_cursor >= 0) set_hover(g_cursor);
}
const char *eng_battle_focus_name(void) { return g_focus == GC_FOCUS_ATTACK ? "attack" : g_focus == GC_FOCUS_SCRAMBLE ? "scramble" : g_focus == GC_FOCUS_MENU ? "menu" : "grid"; }
static void board_occ(unsigned char *occ) { for (int i = 0; i < GRID_N * GRID_N; i++) occ[i] = on_board(i); }
/* after the word changed: the cursor's own tile left the board -> the nearest tile; no tiles -> hidden; tiles back -> shown again. A returning tile leaves it alone. */
static void cursor_fix(void) {
    unsigned char occ[GRID_N * GRID_N];
    board_occ(occ);
    int c = g_cursor;
    if (c >= 0 && !occ[c]) {
        c = gridcur_nearest(occ, GRID_N, GRID_N, c, g_cur_dir);
        if (c < 0) { g_cur_hidden = 1; g_cur_last = g_cursor; }
    } else if (c < 0 && g_cur_hidden) {
        c = gridcur_nearest(occ, GRID_N, GRID_N, g_cur_last, g_cur_dir);
        if (c >= 0) g_cur_hidden = 0;
    }
    if (c == g_cursor) return;
    g_cursor = c;
    if (g_cur_pad && !g_focus) set_hover(c);
}
/* T30: a sound resource by its global name (the C++ board's sounds: no script plays SOUND_TILE_SELECT) */
static void play_snd(const char *global, double semis) {
    Value v = global_v(global);
    if (eng_audio_on && v.t == T_TABLE) audio_play(hidden_id(v, "__snd"), 1, 0, semis, 0);
}
/* TILE_SELECT on each pick (the owner, 2026-11-22: "missing the noise of selecting word tiles"; a removal makes no noise; the pitch does not rise with
 * the word's length) */
static int g_snd_word = 1;
static void select_tile(int i) {
    if (!on_board(i) || g_submitted || g_nword >= GRID_N * GRID_N) return;
    double x, y;
    cell_xy(i, &x, &y);
    Value args[3] = {g_grid[i], vnum(g_mx), vnum(g_my)}, ok;
    if (call_global_m("gTileEngine", "CanSelect", args, 3, &ok) < 0 || ok.t != T_BOOL || !ok.v.b) { eng_log("board rule: CanSelect said no (the player's turn is not idle yet?)"); return; }
    set_hover(-1);
    g_word[g_nword++] = i;
    if (g_snd_word) play_snd("SOUND_TILE_SELECT", 0);
    Value t = tile_lua(i), a = vbool(1);
    if (t.t == T_TABLE) call_m(t, "Selected", &a, 1, NULL);
    layout();
    word_changed();
    cursor_fix();
}
/* remove word position k and everything to its right (readme: left-click on a spelled letter) */
static void deselect_from(int k) {
    if (k < 0 || k >= g_nword) return;
    int all = k == 0;
    for (int j = k; j < g_nword; j++) { Value t = tile_lua(g_word[j]), a = vbool(0); if (t.t == T_TABLE) call_m(t, "Selected", &a, 1, NULL); }
    g_nword = k;
    layout();
    word_changed();
    cursor_fix();
    if (all) call_global_m("gTileEngine", "DeselectedAllTiles", NULL, 0, NULL);
}
static int c_DeselectAllTiles(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; if (!g_submitted) deselect_from(0); return 0; }   /* a submitted word is no longer a selection (the enemy's death calls this mid-attack) */
static int c_RehupMouse(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return 0; }   /* the hover is re-derived on the next mouse move */
/* tile:GetRow() / GetCol(): the tile's grid cell (0-based, row 0 at the top), also while it sits in the word row (its cell stays reserved). -1 if not a grid tile. */
static int tile_cell(Value t) { for (int i = 0; i < GRID_N * GRID_N; i++) if (g_grid[i].t == T_TABLE && t.t == T_TABLE && g_grid[i].v.h == t.v.h) return i; return -1; }
static int c_GetRow(VM *Lx, Value *a, int n) { (void)Lx; int c = n > 0 ? tile_cell(a[0]) : -1; return vm_ret(L, vnum(c < 0 ? -1 : c / GRID_N)); }
static int c_GetCol(VM *Lx, Value *a, int n) { (void)Lx; int c = n > 0 ? tile_cell(a[0]) : -1; return vm_ret(L, vnum(c < 0 ? -1 : c % GRID_N)); }
/* tile:IsFalling(): moving down into its cell (the refill's fall; a slide to or from the word row is not a fall). Attribute.lua waits for it before drawing a gem. */
static int c_IsFalling(VM *Lx, Value *a, int n) { (void)Lx; int c = n > 0 ? tile_cell(a[0]) : -1; return vm_ret(L, vbool(c >= 0 && g_tm[c].moving && g_tm[c].falling)); }
/* tile:Hilite(on): the hover glow on or off (the tile effects turn it off on a smashed, locked or poisoned tile; the tutorial turns it on). Sets the flag IsHilited
 * reads; the glow itself is the Lua tile's (Hilited, called by our hover code). */
/* tile:GetFallTarget(): the y the falling tile will rest at (Attribute.lua:128 puts the first gem's arrow hint there while the tile still falls; found on the
 * Vita, where the gem is made before the refill has landed). The target cell's top (cell_xy), where the tile will rest. TODO(verify) top vs centre. */
static int c_GetFallTarget(VM *Lx, Value *a, int n) {
    (void)Lx; int c = n > 0 ? tile_cell(a[0]) : -1;
    double x = 0, y = 0; if (c >= 0) { if (g_tm[c].moving) y = g_tm[c].ty; else cell_xy(c, &x, &y); }
    return vm_ret(L, vnum(y));
}
static int c_Hilite(VM *Lx, Value *a, int n) { (void)Lx; if (n > 0 && a[0].t == T_TABLE) table_sets(L, a[0].v.h, "_hil", vbool(n > 1 && a[1].t == T_BOOL && a[1].v.b)); return 0; }
static int c_IsHilited(VM *Lx, Value *a, int n) { (void)Lx; Value v = n > 0 && a[0].t == T_TABLE ? table_gets(a[0].v.h, "_hil") : NILV; return vm_ret(L, vbool(v.t == T_BOOL && v.v.b)); }
static int hit_grid(int x, int y) {
    for (int i = 0; i < GRID_N * GRID_N; i++) {
        if (!on_board(i) || g_tm[i].moving) continue;
        double cx, cy; cell_xy(i, &cx, &cy);
        if (x >= cx && x < cx + 50 && y >= cy && y < cy + 50) return i;
    }
    return -1;
}
static int hit_row(int x, int y) {
    for (int k = g_nword - 1; k >= 0; k--) { double sx, sy; slot_xy(k, g_nword, &sx, &sy); if (x >= sx && x < sx + 50 && y >= sy && y < sy + 50) return k; }
    return -1;
}
#define ATK_X 279
#define ATK_Y 541
/* T44, the Arena: while the enemy attacks, Attack shows IMAGE_TMA_ENEMY_ATTACKING and cannot be pressed (gBoard:SetTMEnemyAttacking / ChangeAttackBtnImage, called
 * by CreatureBaseClass when the enemy starts its attack and PAMBasedEnemy:FinishedAttackSequence); EnableAttackBtnPAM turns the button's glow off and on. */
static int g_tm_enemy_attacking, g_attack_pam_off;
static char g_battle_btn_img[64];
static int attack_lit(void) { return g_valid && !g_attack_disabled && !g_submitted && !g_tm_enemy_attacking; }
/* Attack (M5): what the C++ Board did, from the exe's strings in that order (CanSubmitTiles, mSubmittedTilePtrs, SubmitTiles; docs/battle_plan.md section 10):
 * gBattleEngine:CanSubmitTiles() (its body returns nothing: only an explicit false stops us), gTileEngine:SubmitPressed(word) (the TileEngine hook: clears the
 * valid-word idle state, tells the enemy), gBattleEngine.mSubmittedTilePtrs = the tile objects in word order (0-based), gBattleEngine:SubmitTiles(n_tiles, word).
 * From there the scripts run the attack themselves: Lex:IsReady() (mWordSubmitted) -> BattleEngine:UpdateState -> StartAttackSequence -> LexDefaultAttack
 * (GetFullWordValue: gDamageByWordLength[round(sum of letter values) - 1] + gem bonuses) -> DamageEffect -> enemy DecHealth. TODO(verify) the call order. */
/* a tile object leaves the game as the C++ DeleteTile would have it: gTileEngine:UnregisterTile(t), the Lua tile's Destructor, gLinkedObjectTable[t] = nil.
 * The cell is left empty (g_grid[i] = nil). TODO(verify) DeleteTile's exact steps (the exe's DeleteTile is only seen called from the Tutorial and WordScroll). */
static void delete_tile(int i) {
    Value t = g_grid[i];
    if (t.t != T_TABLE) return;
    Value lt = tile_lua(i);
    call_global_m("gTileEngine", "UnregisterTile", &t, 1, NULL);
    if (lt.t == T_TABLE) call_m(lt, "Destructor", NULL, 0, NULL);
    Value tab = global_v("gLinkedObjectTable");
    if (tab.t == T_TABLE) table_set(L, tab.v.h, t, NILV);
    table_set(L, reg("eng_tiles"), vnum(i), NILV);
    if (g_hover == i) g_hover = -1;
    g_grid[i] = NILV;
    g_tm[i].moving = 0;
}
/* gTileEngine.mCObj:CreateTile(a, b, c) / DeleteTile(ptr, a, b): scratch tiles outside the grid. WordScroll (the best-words scroll after an enemy dies) makes one
 * to draw each remembered word; the Tutorial makes its demo tiles. Ours: a Tile object linked to a Lua Tile and registered with letter "A" (RegisterTile sets the
 * base image; WordScroll sets the real letter next). The meaning of the boolean arguments is unknown (WordScroll passes true, true, false; the Tutorial false,
 * false, true): logged, ignored. TODO(verify) */
static Value pool_take(void);
static int c_CreateTile(VM *Lx, Value *a, int n) {
    (void)Lx;
    static int logged;
    if (!logged++) eng_log("CreateTile(%s, %s, %s): a scratch tile outside the grid (the arguments' meaning is unknown, ignored)", n > 1 ? vm_typename(a[1].t) : "-", n > 2 ? vm_typename(a[2].t) : "-", n > 3 ? vm_typename(a[3].t) : "-");
    Value t = pool_take();                                               /* T3: a tile made ahead (Tile:new is ~4 ms on the Vita; WordScroll makes one at the kill) */
    int pooled = t.t == T_TABLE;
    if (!pooled) t = new_cobj("Tile");
    table_set(L, reg("eng_scratch_tiles"), t, vbool(1));
    if (!pooled && create_linked("Tile", t) < 0) return 0;
    Value args[2] = {t, vstr(vm_cstr("A"))};
    call_global_m("gTileEngine", "RegisterTile", args, 2, NULL);
    return vm_ret(L, t);
}
static int c_DeleteTile(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 2 || a[1].t != T_TABLE) return 0;
    int c = tile_cell(a[1]);
    if (c >= 0) { delete_tile(c); return 0; }
    Value t = a[1], lt = NILV, tab = global_v("gLinkedObjectTable");
    if (tab.t == T_TABLE) lt = table_get(tab.v.h, t);
    call_global_m("gTileEngine", "UnregisterTile", &t, 1, NULL);
    if (lt.t == T_TABLE) call_m(lt, "Destructor", NULL, 0, NULL);
    if (tab.t == T_TABLE) table_set(L, tab.v.h, t, NILV);
    table_set(L, reg("eng_scratch_tiles"), t, NILV);
    return 0;
}
/* M6, the refill (the C++ Board's job; no script does it): in every column the tiles that are left fall down into the gaps, and new tiles with placeholder letters
 * (draw_letter) fall in from above the grid into the cells that are left at the top. Then gBattleEngine:CreateBonusTiles(new tiles...) as the C++ called it (the exe
 * lists it among the Lua entry points): with the profile's AllowGems it puts a gem on one of the new tiles for a long word (chapter 1: no gems).
 * Gravity and falling in from the top are Bookworm's way and fit frame 04 (a tile mid-fall), TODO(verify) question 6; the letter draw is a placeholder, question 9. */
void eng_battle_board(char out[GRID_N * GRID_N + 1]);
static int new_tile(int i, char letter, double x, double y);
static void puzzle_ensure(const char *why);
static double g_nt_link_s, g_nt_reg_s;    /* time in CreateLinkedObject / RegisterTile (refill timing) */
static int board_vowels(int *filled) {              /* vowels on the board now, and its tiles (the word row and empty cells do not count) */
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    int v = 0, f = 0; for (int i = 0; i < GRID_N * GRID_N; i++) { if (bd[i] >= 'A' && bd[i] <= 'Z') f++; if (is_vowel(bd[i])) v++; }
    if (filled) *filled = f;
    return v;
}
static void fx_add(double x, double y, double delay, double scale);   /* extra effects (below) */
static int g_scrambling;
static void refill(void) {
    g_nt_link_s = g_nt_reg_s = 0;
    g_extra_valid = 0;                                  /* the treasures may have changed: ask GetExtraLetterFreq again */
    Value fresh[GRID_N * GRID_N];
    int nf = 0, fell = 0;
    Table *keep = reg("eng_tiles");
    for (int col = 0; col < GRID_N; col++) {
        int dst = GRID_N - 1;
        for (int r = GRID_N - 1; r >= 0; r--) {                         /* the remaining tiles fall to the bottom of the column, in order */
            int i = r * GRID_N + col;
            if (g_grid[i].t != T_TABLE) continue;
            int j = dst * GRID_N + col;
            if (j != i) {
                g_grid[j] = g_grid[i]; g_tm[j] = g_tm[i]; g_grid[i] = NILV; g_tm[i].moving = 0;
                table_set(L, keep, vnum(j), g_grid[j]); table_set(L, keep, vnum(i), NILV);
                double x, y; cell_xy(j, &x, &y);
                move_tile(j, x, y); g_tm[j].falling = 1; fell++;
                if (g_cursor == i) g_cursor = j;                            /* the cursor stays on its tile as it falls */
            }
            dst--;
        }
        for (int r = dst; r >= 0; r--) {                                 /* new tiles stacked above the grid, falling into rows 0..dst */
            int i = r * GRID_N + col;
            double x, y; cell_xy(i, &x, &y);
            if (new_tile(i, draw_letter(), x, y - (dst + 1) * 50.0) < 0) continue;
            move_tile(i, x, y); g_tm[i].falling = 1;
            fresh[nf++] = g_grid[i];
        }
    }
    double b0 = vm_gc_clock ? vm_gc_clock() : 0;
    /* not on a scramble (the owner, 2026-11-26: Scramble duplicated gems): CreateBonusTiles spawns a gem from mBonusWordVal, the last word's value, so a
     * scramble paid the last word's gem again. TODO(verify) that the C++ scramble never spawned gems. */
    if (nf && !g_scrambling) call_global_m("gBattleEngine", "CreateBonusTiles", fresh, nf, NULL);
    eng_log("refill: %d tile(s) fell into gaps, %d new tile(s) (placeholder letters) fell in from the top; CreateBonusTiles(%d tiles); time: CreateLinkedObject %.1f ms, RegisterTile %.1f ms, CreateBonusTiles %.1f ms",
            fell, nf, nf, g_nt_link_s * 1000, g_nt_reg_s * 1000, vm_gc_clock ? (vm_gc_clock() - b0) * 1000 : 0.0);
    g_nt_link_s = g_nt_reg_s = 0;
    puzzle_ensure("refill");
}
/* T28: a riddle fight (Book 2's Sphinx) is won by spelling the answer, so the board must hold its letters. The exe calls gBattleEngine:GetCreaturePuzzleWord
 * (an exe string; the scripts only define it), so the C++ board used the answer when it chose letters; the owner: "guarantee that the answer is contained
 * within the 4x4". After the battle starts, each refill and a scramble: any answer letter the board lacks goes onto a tile whose letter the answer does not
 * need (chosen at random). A Qu tile counts as "QU". The Sphinx's own placement (HasBeenCreated) can lose a letter (seen: SKY without the S). TODO(verify) how
 * the C++ chose the tiles. Other enemies' GetCreaturePuzzleWord returns "" or nothing: no change. */
static void puzzle_ensure(const char *why) {
    Value w = NILV;
    Value be = global_v("gBattleEngine"), en = idx_get(be, "mEnemyPtr");
    if (en.t != T_TABLE || (idx_get(en, "GetCreaturePuzzleWord").t != T_LFUNC)) return;
    if (call_global_m("gBattleEngine", "GetCreaturePuzzleWord", NULL, 0, &w) < 0 || w.t != T_STR || !w.v.s->s[0]) return;
    static char last[40];
    if (strcmp(last, w.v.s->s) != 0) { snprintf(last, sizeof last, "%s", w.v.s->s); eng_log("riddle: the answer is now %s", last); }   /* the device loop spells it */
    char need[32]; int nn = 0;
    for (const char *p = w.v.s->s; *p && nn < 31; p++) {
        char c = (char)toupper((unsigned char)*p);
        if (c < 'A' || c > 'Z') continue;
        need[nn++] = c;
        if (c == 'Q' && toupper((unsigned char)p[1]) == 'U') p++;          /* the Qu tile */
    }
    int cnt[26] = {0}, want[26] = {0};
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    for (int i = 0; i < GRID_N * GRID_N; i++) if (bd[i] >= 'A' && bd[i] <= 'Z') cnt[bd[i] - 'A']++;
    for (int k = 0; k < nn; k++) want[need[k] - 'A']++;
    int changed = 0;
    for (int l = 0; l < 26; l++) {
        while (cnt[l] < want[l]) {
            int cand[GRID_N * GRID_N], nc = 0;                              /* board tiles (not in the word row) whose letter the answer can spare */
            for (int i = 0; i < GRID_N * GRID_N; i++) { char c = bd[i]; if (c >= 'A' && c <= 'Z' && cnt[c - 'A'] > want[c - 'A']) cand[nc++] = i; }
            if (!nc) { eng_log("riddle: no tile to spare for %c (answer %s)", 'A' + l, w.v.s->s); return; }
            int i = cand[rand_next() % (unsigned long)nc];
            char ls[2] = {(char)('A' + l), 0};
            Value lv = vstr(vm_cstr(ls));
            call_m(tile_lua(i), "SetLetter", &lv, 1, NULL);
            cnt[bd[i] - 'A']--; cnt[l]++; bd[i] = (char)('A' + l); changed++;
        }
    }
    if (changed) { eng_battle_board(bd); eng_log("riddle: %d letter(s) placed for the answer %s (%s): %s", changed, w.v.s->s, why, bd); }
}
/* The submitted word (TASKS.md T1, the owner, 2026-11-19): it disappears when Attack is pressed (not drawn from the next frame, eng_battle_draw) and is not on
 * screen during Lex's attack. Its tiles are deleted here, when the attack is over (the BattleEngine leaves BE_ATTACK), and the board refills (M6).
 * Script evidence: no script draws or keeps the submitted tiles (BattleEngine:SubmitTiles only copies them into mSubmittedTileTables for scoring and the
 * profile's EnemyTopWords); the row was the C++ Board's. */
static void refill_after_attack(int from, int to) {
    if (!g_submitted || from != 4 || to == 4) return;
    int n = g_nword, cells[GRID_N * GRID_N];
    for (int k = 0; k < n; k++) cells[k] = g_word[k];
    g_nword = 0; g_valid = 0; g_submitted = 0;
    double r0 = vm_gc_clock ? vm_gc_clock() : 0;
    for (int k = 0; k < n; k++) delete_tile(cells[k]);
    double r1 = vm_gc_clock ? vm_gc_clock() : 0;
    refill();
    if (vm_gc_clock) eng_log("refill timing: %d tiles deleted in %.1f ms, refill (falls, new tiles, CreateBonusTiles) %.1f ms", n, (r1 - r0) * 1000, (vm_gc_clock() - r1) * 1000);
    double hp1 = enemy_health();
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    eng_log("attack over: %s did %g damage (enemy health %g -> %g); the word's %d tiles left the board, refilled: %s", g_atk_word, g_atk_hp0 - hp1, g_atk_hp0, hp1, n, bd);
    cursor_fix();
}
static void do_attack(void) {
    if (!attack_lit() || g_submitted) return;
    char w[64]; word_text(w, sizeof w);
    g_attack_fired++;
    Value ok = NILV;
    if (call_global_m("gBattleEngine", "CanSubmitTiles", NULL, 0, &ok) > 0 && ok.t == T_BOOL && !ok.v.b) { eng_log("attack: CanSubmitTiles said no"); return; }
    Table *ptrs = vm_newtable();
    Value pv = vtab(ptrs), be = global_v("gBattleEngine");
    for (int k = 0; k < g_nword; k++) table_set(L, ptrs, vnum(k), g_grid[g_word[k]]);
    table_sets(L, be.v.h, "mSubmittedTilePtrs", pv);                   /* rooted by gBattleEngine from here on */
    Value wv = vstr(vm_cstr(w));
    g_atk_hp0 = enemy_health();
    snprintf(g_atk_word, sizeof g_atk_word, "%s", w);
    eng_log("attack: %s (%d tiles) submitted: CanSubmitTiles, gTileEngine:SubmitPressed, mSubmittedTilePtrs, gBattleEngine:SubmitTiles; enemy health %g", w, g_nword, g_atk_hp0);
    g_submitted = 1;
    set_hover(-1);
    call_global_m("gTileEngine", "SubmitPressed", &wv, 1, NULL);
    Value args[2] = {vnum(g_nword), wv};
    call_global_m("gBattleEngine", "SubmitTiles", args, 2, NULL);
    tile_round("a word submitted");
}
void eng_battle_mouse_move(int x, int y) { if (eng_tome_active()) { eng_tome_mouse(x, y, -1); return; } if (g_mg_on) { eng_minigame_mouse_move(x, y); return; } if (eng_options_active()) { eng_options_mouse(x, y, -1); return; } g_mx = x; g_my = y; g_cur_pad = 0; set_hover(hit_grid(x, y)); }
int eng_battle_cursor(void) { return g_cursor; }
/* tests: spell some valid 3-letter word from the tiles on the board (the first found in reading order), as clicks would. Returns the tiles added, 0 if none. */
/* tests: the current riddle's answer ("" when the enemy has none) */
void eng_battle_puzzle_word(char *out, int outsz) {
    Value w = NILV, en = idx_get(global_v("gBattleEngine"), "mEnemyPtr");
    if (outsz > 0) out[0] = 0;
    if (en.t != T_TABLE || idx_get(en, "GetCreaturePuzzleWord").t != T_LFUNC) return;
    if (call_global_m("gBattleEngine", "GetCreaturePuzzleWord", NULL, 0, &w) >= 0 && w.t == T_STR) snprintf(out, (size_t)outsz, "%s", w.v.s->s);
}
/* tests: select tiles spelling `word` (a Qu tile for "QU"), in order; returns the tiles selected, 0 if the board cannot spell it */
int eng_battle_spell(const char *word) {
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    if (g_nword || g_submitted) return 0;
    int cells[GRID_N * GRID_N], n = 0, used[GRID_N * GRID_N] = {0};
    for (const char *p = word; *p; p++) {
        char c = (char)toupper((unsigned char)*p);
        int found = -1;
        for (int i = 0; i < GRID_N * GRID_N && found < 0; i++) if (!used[i] && bd[i] == c) found = i;
        if (found < 0) return 0;
        used[found] = 1; cells[n++] = found;
        if (c == 'Q' && toupper((unsigned char)p[1]) == 'U') p++;
    }
    for (int k = 0; k < n; k++) select_tile(cells[k]);
    return n;
}
const char *eng_test_arena_step(void) {
    static char out[96];
    Value be = global_v("gBattleEngine"), en = idx_get(be, "mEnemyPtr"), cs = idx_get(be, "mCheckpointState");
    Value nm = idx_get(en, "mName");
    if (g_map == 3) { call_global_m("gTreasureScreen", "ContinueButtonPressed", NULL, 0, NULL); call_global_m("gTreasureScreen", "SlideOut", NULL, 0, NULL); return "hall: Continue"; }
    if (cs.t == T_NUM && cs.v.n >= 0) { eng_battle_mouse(400, 300, 1, 1); eng_battle_mouse(400, 300, 1, 0); return "checkpoint: a click"; }
    if (en.t != T_TABLE || (idx_get(en, "mIsCheckpoint").t == T_BOOL && idx_get(en, "mIsCheckpoint").v.b)) return "waiting (a checkpoint)";
    if (g_nword > 0 && !g_submitted) { if (attack_lit()) { do_attack(); return "the word waiting: Attack"; } return "the word waits (Attack not lit)"; }
    Value lex = idx_get(be, "mPlayerPtr"), a2[2] = {vnum(0.25), vnum(10)}, a3[2] = {vnum(30), vnum(30)};
    call_m(en, "SetHealth", a2, 2, NULL); call_m(lex, "SetHealth", a3, 2, NULL);
    static const char *const word = "STRANGER";        /* 8 letters: past the bosses' short-word immunities (the Nemean Lion: 3-letter words) */
    for (int c = 0; c < 8; c++) if (g_grid[c].t == T_TABLE && in_word(c) < 0) { char ls[2] = {word[c], 0}; Value lv = vstr(vm_cstr(ls)); call_m(tile_lua(c), "SetLetter", &lv, 1, NULL); }
    for (int c = 0; c < 8; c++) if (g_grid[c].t == T_TABLE && in_word(c) < 0) select_tile(c);
    char aw[16]; int k = g_valid ? g_nword : 0; snprintf(aw, sizeof aw, "%s", k ? word : "");
    if (k && attack_lit()) do_attack();
    snprintf(out, sizeof out, "%s: %s%s", nm.t == T_STR ? nm.v.s->s : "?", k ? aw : "no word yet", k && !g_submitted ? " (waits)" : "");
    return out;
}
int eng_battle_autoword(char *out, int outsz) {
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    if (out && outsz > 0) out[0] = 0;
    if (g_nword || g_submitted) return 0;
    for (int a = 0; a < 16; a++) for (int b = 0; b < 16; b++) for (int c = 0; c < 16; c++) {
        if (a == b || b == c || a == c || !on_board(a) || !on_board(b) || !on_board(c) || g_tm[a].moving || g_tm[b].moving || g_tm[c].moving) continue;
        char w[8]; int o = 0; const int cell[3] = {a, b, c};
        for (int k = 0; k < 3; k++) { char ch = bd[cell[k]]; if (ch == 'Q') { w[o++] = 'Q'; w[o++] = 'U'; } else w[o++] = ch; }
        w[o] = 0;
        if (!eng_dict_check(w)) continue;
        for (int k = 0; k < 3; k++) select_tile(cell[k]);
        if (out) snprintf(out, (size_t)outsz, "%s", w);
        return g_nword;
    }
    return 0;
}
/* the grid as 16 letters, row by row: '.' = empty cell, lowercase = the tile is in the word row (tests) */
void eng_battle_board(char out[GRID_N * GRID_N + 1]) {
    for (int i = 0; i < GRID_N * GRID_N; i++) {
        Value l = g_grid[i].t == T_TABLE ? idx_get(tile_lua(i), "mLetter") : NILV;
        char c = l.t == T_STR && l.v.s->s[0] ? l.v.s->s[0] : (g_grid[i].t == T_TABLE ? '?' : '.');
        out[i] = in_word(i) >= 0 ? (char)tolower((unsigned char)c) : c;
    }
    out[GRID_N * GRID_N] = 0;
}
void eng_battle_mouse(int x, int y, int button, int down) {
    if (eng_tome_active()) { if (button == 1) eng_tome_mouse(x, y, down ? 1 : 0); return; }     /* T44: the Arena's scoreboard over the battle */
    if (g_cr_on) { if (down && button == 1) credits_input(); return; }
    if (g_mg_on) { eng_minigame_mouse(x, y, button, down); return; }
    g_mx = x; g_my = y;
    if (global_v("gBattleEngine").t != T_TABLE && !g_map) return;     /* after a mini-game the map runs without a BattleEngine (T43) */
    if (g_cp_active) { if (button == 1 && !down) cp_advance(); return; }      /* T26: the conversation panel takes the clicks */
    if (sd_active()) { if (button == 1) sd_mouse(x, y, down); return; }      /* T43: a script dialog (DoGenericDialog / DoYesNoDialog) */
    if (eng_options_active()) { if (button == 1) eng_options_mouse(x, y, down); return; }   /* T36: over the battle menu or the map */
    if (g_map) { map_mouse(x, y, button, down); return; }
    if (g_bmenu) { if (button == 1) bm_mouse(x, y, down); return; }
    if (g_quitting) return;
    if (button == 1 && down && menu_button_hit(x, y) && !g_battle_over) { bm_open("a click on Menu"); return; }
    if (button == 1 && down && hint_click(x, y)) return;                /* an arrow hint takes the click (minigame.inc) */
    {   /* T7: the C++ Board passed every click on to the scripts' Board (gLuaBoard:MouseDown/MouseUp), which hands it to gBattleEngine:MouseDown/MouseUp:
         * the chapter's end ("click anywhere to continue"), skipping an enemy's intro, the items. The grid and the buttons stay ours (below). */
        Value args[4] = {vnum(x), vnum(y), vnum(button), vnum(1)};
        call_global_m("gLuaBoard", down ? "MouseDown" : "MouseUp", args, 4, NULL);
        if (global_v("gBattleEngine").t != T_TABLE && !g_map) return;     /* after a mini-game the map runs without a BattleEngine (T43) */
    }
    if (button == 1 && down && !g_submitted && !g_levelup_mode) { int it = item_hit(x, y); if (it >= 0) { g_item_focus = -1; item_use(it, "a click"); return; } }   /* potions */
    if (button == 1 && !down) { g_attack_down = 0; return; }
    if (!down) return;
    if (g_levelup_mode) return;                                         /* the level-up screen: the click was the scripts' (it dismisses it) */
    if (button == 1 && g_be_state == 2 && in_grid_rect(x, y) && player_stunned()) { stun_dismiss("a click on it"); return; }
    if (g_submitted) return;                                            /* the word is out: nothing to select or clear until the attack is over */
    if (button == 3) { if (g_nword) deselect_from(0); return; }        /* readme: right-click returns all tiles (the owner's description differs: question 2) */
    if (button != 1) return;
    int k = hit_row(x, y);
    if (k >= 0) { deselect_from(k); return; }
    int i = hit_grid(x, y);
    if (i >= 0) { select_tile(i); return; }
    if (x >= ATK_X && x < ATK_X + 244 && y >= ATK_Y && y < ATK_Y + 60) { g_attack_down = 1; do_attack(); }
}
/* Scramble (T17; the C++ Board's job): all 16 tiles are replaced and Lex's turn is spent. gBattleEngine:Scramble() sets mPlayerPtr.mScrambled (UpdateState then
 * ends the turn: BE_SWAP, the enemy's turn) and picks the banter; the tiles go and the board refills as after an attack (refill(): new tiles fall in); then
 * gBattleEngine:ScrambleComplete(). It is also how Lex leaves a stun: UpdateState waits for mScrambled when Lex is the attacker and cannot attack
 * (BattleEngine.lua:2790), and the owner's reference/20 shows Scramble lit during a stun. TODO(verify): the original's scramble animation (here the tiles just
 * fall in) and whether ScrambleComplete came after the tiles landed (here at once). */
/* ---- the tiles' rounds (the owner, 2026-11-26: a smashed tile never came back, and Scramble cleared it). The C++ called gTileEngine:StartRound(timed) (the
 * exe: 0x49ac90, from the word's submit, a lost turn's end (CanEndLostTurnRound / AttackerIsPlayer, then EndLostTurnRound), the immune case, and the
 * battle's setup); each tile's attributes count down there (DestroyedTile: mExpiresIn - 1, gone at 0). The scripts call gTileEngine:EndRound themselves.
 * Ours, TODO(verify): Scramble counts as a round (it spends Lex's turn) and keeps the tiles an enemy marked (an attribute that is no gem and no bonus:
 * smashed, locked, poisoned, burning); they fall with the board's gravity like any kept tile. ---- */
static void tile_round(const char *why) {
    Value tm = global_v("gTimedMode");
    Value a = vbool(tm.t == T_BOOL && tm.v.b);
    call_global_m("gTileEngine", "StartRound", &a, 1, NULL);
    eng_log("tiles: a new round (%s): gTileEngine:StartRound", why);
}
static int tile_marked(int i) {                       /* an enemy's mark on the tile (Scramble keeps it) */
    Value lt = tile_lua(i), at = idx_get(lt, "mAttributes");
    Value k = NILV, ok, ov;
    while (at.t == T_TABLE && table_next(at.v.h, k, &ok, &ov)) {
        k = ok;
        if (ov.t != T_TABLE) continue;
        Value r1 = NILV, r2 = NILV;
        call_m(ov, "IsGem", NULL, 0, &r1); call_m(ov, "IsBonus", NULL, 0, &r2);
        if (!(r1.t == T_BOOL && r1.v.b) && !(r2.t == T_BOOL && r2.v.b)) return 1;
    }
    return 0;
}
/* the gem on a tile (the owner, 2026-11-26: Scramble lost gem tiles, and a chapter's last board carries its gems into the next): the class name of the
 * first attribute with mIsGem (Attribute:AddAttribute keeps the class in _ptr), or NULL */
static const char *const g_gem_names[] = {"AmethystTile", "CrystalTile", "DiamondTile", "EmeraldTile", "GarnetTile", "RubyTile", "SapphireTile", "TopazTile", NULL};
static const char *tile_gem(int i) {
    Value lt = tile_lua(i), at = idx_get(lt, "mAttributes");
    Value k = NILV, ok, ov;
    while (at.t == T_TABLE && table_next(at.v.h, k, &ok, &ov)) {
        k = ok;
        if (ov.t != T_TABLE) continue;
        Value g = idx_get(ov, "mIsGem"), cls = idx_get(ov, "_ptr");
        if (!(g.t == T_BOOL && g.v.b) || cls.t != T_TABLE) continue;
        for (int n = 0; g_gem_names[n]; n++) { Value c = global_v(g_gem_names[n]); if (c.t == T_TABLE && c.v.h == cls.v.h) return g_gem_names[n]; }
    }
    return NULL;
}
static void board_scramble(const char *how) {
    if (g_submitted || g_scrambling) return;
    g_scrambling = 1;
    deselect_from(0);
    call_global_m("gBattleEngine", "Scramble", NULL, 0, NULL);
    int kept = 0, gems = 0, stays[GRID_N * GRID_N] = {0};
    for (int i = 0; i < GRID_N * GRID_N; i++) if (g_grid[i].t == T_TABLE) {
        if (eng_options_fx()) { double x, y; cell_xy(i, &x, &y); fx_add(x + 25, y + 25, 0, 2.6); }    /* extra effects: a puff on every tile */
        if (tile_marked(i)) { kept++; stays[i] = 1; }
        else if (tile_gem(i)) {      /* a gem tile stays (the owner: Scramble lost gems) and gets a new letter. TODO(verify) the original's exact rule */
            char ls[2] = {draw_letter(), 0}; Value lv = vstr(vm_cstr(ls));
            call_m(tile_lua(i), "SetLetter", &lv, 1, NULL); gems++; stays[i] = 1;
        } else delete_tile(i);
    }
    if (kept || gems) eng_log("scramble: %d marked tile(s) kept (smashed, locked, ...), %d gem tile(s) kept with new letters", kept, gems);
    tile_round("Scramble");
    Value olds[GRID_N * GRID_N];
    for (int i = 0; i < GRID_N * GRID_N; i++) olds[i] = stays[i] ? g_grid[i] : NILV;
    refill();
    if (eng_options_fx())          /* extra effects: the new tiles fall column by column, left to right, after the puffs (a tile that stayed falls at once) */
        for (int i = 0; i < GRID_N * GRID_N; i++) {
            int old = 0;
            for (int j = 0; j < GRID_N * GRID_N; j++) if (olds[j].t == T_TABLE && g_grid[i].t == T_TABLE && olds[j].v.h == g_grid[i].v.h) old = 1;
            if (!old && g_tm[i].moving && g_tm[i].falling) g_tm[i].t = -(0.12 + 0.07 * (i % GRID_N) + 0.02 * (GRID_N - 1 - i / GRID_N)) / FALL_SECS;
        }
    call_global_m("gBattleEngine", "ScrambleComplete", NULL, 0, NULL);
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    eng_log("scramble (%s): the board is new: %s; Lex's turn is spent", how, bd);
    cursor_fix();
    g_scrambling = 0;
}
static int script_true(const char *obj, const char *m) { Value r = NILV; if (call_global_m(obj, m, NULL, 0, &r) < 0) return 0; return r.t != T_NIL && !(r.t == T_BOOL && !r.v.b); }
/* Lex's turn and a status effect on him forbids attacking (a stun, a freeze, a petrify): UpdateState waits for mScrambled then (BattleEngine.lua:2790). Only
 * when both creatures are idle, as UpdateState checks, and only for an effect's own CanAttack() saying no: Lex:CanAttack() alone is also false during intros and
 * animations, which skipped ordinary turns. */
static int player_stunned(void) {
    Value be = global_v("gBattleEngine"), lex = idx_get(be, "mPlayerPtr"), en = idx_get(be, "mEnemyPtr"), att = idx_get(be, "mAttacker");
    if (lex.t != T_TABLE || en.t != T_TABLE || att.t != T_TABLE || att.v.h != lex.v.h) return 0;
    Value ls = idx_get(lex, "mState"), es = idx_get(en, "mState"), idle = idx_get(be, "CREATURE_IDLE");
    if (idle.t != T_NUM) idle = global_v("CREATURE_IDLE");                      /* a global the scripts reach through self (docs/opcodes.md, T_NOSELF) */
    if (idle.t != T_NUM || ls.t != T_NUM || es.t != T_NUM || ls.v.n != idle.v.n || es.v.n != idle.v.n) return 0;
    Value fx = idx_get(lex, "mStatusEffects");
    if (fx.t != T_TABLE) return 0;
    Value k = NILV, ok, ov;
    while (table_next(fx.v.h, k, &ok, &ov)) {
        k = ok;
        if (ov.t != T_TABLE) continue;
        Value f = idx_get(ov, "CanAttack"), r = NILV;
        if (f.t != T_LFUNC && f.t != T_CFUNC) continue;
        if (call_fn("effect:CanAttack", f, &ov, 1, &r) < 0) continue;
        if (r.t == T_NIL || (r.t == T_BOOL && !r.v.b)) return 1;
    }
    return 0;
}
static void scramble_pressed(const char *how) {
    if (g_submitted) return;
    int stunned = player_stunned();
    if (!g_scramble_visible || g_scramble_disabled) {
        eng_log("scramble (%s): the button is disabled (grey), nothing happens%s", how, stunned ? " (Lex is stunned: a click on the stun screen skips his turn)" : ""); return;
    }
    if (!script_true("gBattleEngine", "CanScrambleTiles")) { eng_log("scramble (%s): not now (CanScrambleTiles false)", how); return; }
    board_scramble(how);
}
/* gBoard:GetRandomizedTiles([flag]) -> every tile on the board (the C++ tile objects, keys of gTileTable), shuffled, as multiple results. The tile-affecting attacks
 * (DestroyedTileEffect: the smash, Lock, Fire, Poison, Steal, VowelToConsonant) take the first suitable ones. Without it the smash did nothing (the owner,
 * 2026-11-22, Polyphemus). The flag (true from LockTileEffect only) is not explained by its call site: ignored, TODO(verify). */
/* gBoard:GetRandomizedAdjacentTiles(tile): the tiles around it, in random order (PoisonedTile:Update spreads the poison to the first plain one; reached in
 * the Arena: Nessus). TODO(verify) the neighbourhood: here the 8 around it, the word row left out. */
static int c_GetRandomizedAdjacentTiles(VM *Lx, Value *a, int n) {
    (void)Lx;
    int c = n > 1 ? tile_cell(a[1]) : -1, idx[8], k = 0;
    if (c < 0) return 0;
    for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
        int r = c / GRID_N + dr, q = c % GRID_N + dc;
        if ((dr || dc) && r >= 0 && r < GRID_N && q >= 0 && q < GRID_N && on_board(r * GRID_N + q)) idx[k++] = r * GRID_N + q;
    }
    for (int i = k - 1; i > 0; i--) { int j = (int)(rand_next() % (unsigned long)(i + 1)), t = idx[i]; idx[i] = idx[j]; idx[j] = t; }
    for (int i = 0; i < k; i++) L->rbuf[i] = g_grid[idx[i]];
    return k;
}
static int c_GetRandomizedTiles(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    int idx[GRID_N * GRID_N], k = 0;
    /* not the submitted word's tiles (the owner, 2026-11-26: an overkill's gem sometimes never appeared): Lex:HandleOverkill puts the gem on the first
     * plain tile of this list during the attack, and the word's tiles are deleted when the attack ends */
    for (int i = 0; i < GRID_N * GRID_N; i++) if (g_grid[i].t == T_TABLE && in_word(i) < 0) idx[k++] = i;
    for (int i = k - 1; i > 0; i--) { int j = (int)(rand_next() % (unsigned long)(i + 1)), t = idx[i]; idx[i] = idx[j]; idx[j] = t; }
    for (int i = 0; i < k && i < RBUF; i++) L->rbuf[i] = g_grid[idx[i]];
    eng_log("board: GetRandomizedTiles: %d tiles in random order (a tile attack)", k);
    return k < RBUF ? k : RBUF;
}
/* The stun screen (the owner, 2026-11-22): while a status effect keeps Lex from attacking, its overlay covers the 4x4 grid and stays until the player dismisses it:
 * a click on it skips his turn and keeps the letters; Scramble (lit from chapter 4) skips it and re-deals them. UpdateState waits for mPlayerPtr.mScrambled
 * (BattleEngine.lua:2790): the dismissal sets it with no tile change. On the Vita: a tap on the grid, or Cross while the focus is not on a button. */
static void stun_dismiss(const char *how) {
    Value lex = idx_get(global_v("gBattleEngine"), "mPlayerPtr");
    Value sc = idx_get(lex, "mScrambled");
    if (lex.t != T_TABLE || (sc.t == T_BOOL && sc.v.b)) return;
    table_sets(L, lex.v.h, "mScrambled", vbool(1));
    deselect_from(0);
    eng_log("stunned: the stun screen dismissed (%s): Lex's turn is skipped, the letters stay", how);
    tile_round("a lost turn");
}
/* one log line when the stun screen comes up (the device loop waits for it, scripts/vita_agent/battle_run.py) */
static int g_stun_shown;
static void stun_screen_tick(void) {
    int up = g_be_state == 2 && !g_submitted && !g_scrambling && player_stunned();
    if (up && !g_stun_shown) eng_log("stunned: the stun screen is up (Lex cannot attack; a click on the grid or Cross dismisses it)");
    g_stun_shown = up;
}
static int in_grid_rect(int x, int y) {
    double x0, y0; cell_xy(0, &x0, &y0);
    return x >= x0 && x < x0 + GRID_N * 50 && y >= y0 && y < y0 + GRID_N * 50;
}
static int c_SetTMEnemyAttacking(VM *Lx, Value *a, int n) {
    (void)Lx; g_tm_enemy_attacking = n > 1 && a[1].t == T_BOOL && a[1].v.b;
    eng_log("board: the enemy %s (Arena: Attack %s)", g_tm_enemy_attacking ? "attacks" : "is done attacking", g_tm_enemy_attacking ? "blocked" : "free");
    return 0;
}
static int c_EnableAttackBtnPAM(VM *Lx, Value *a, int n) { (void)Lx; g_attack_pam_off = !(n > 1 && a[1].t == T_BOOL && a[1].v.b); return 0; }
static int c_BattleChangeAttackBtnImage(VM *Lx, Value *a, int n) {     /* no image: back to the normal Attack button */
    (void)Lx; g_battle_btn_img[0] = 0;
    if (n > 1 && a[1].t == T_TABLE) { EImg *e = img_get(hidden_id(a[1], "__img")); if (e && e->res >= 0) snprintf(g_battle_btn_img, sizeof g_battle_btn_img, "%s", g_man.res[e->res].id); }
    return 0;
}
static int c_Scramble(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; board_scramble("gBoard:Scramble"); return 0; }
/* ------------------------------------------------------------------ the battle menu (T9)
 * The C++ in-game menu (docs/engine_api.md: 6 in-game menu strings in the exe; reference/INDEX.md: "Menu" with Options / Quit To Main Menu / Return To Game,
 * and "Are you sure?" with YES / NO). Drawn from the pak's dialog parts: IMAGE_DIALOG (the box), IMAGE_DIALOG_BANNER_MENU / _RUSURE (the titles on its
 * ribbon), IMAGE_DIALOG_BUTTON (4 cels). The game is paused while it is open. TODO(verify) all placement, the fonts, the cel meanings (0 normal, 1 hover,
 * 2 pressed, 3 disabled) and the dimming: no frame of the original's menu yet (NEEDS_HUMAN). Options opens the Options dialog (options.inc, T36).
 * Quit: the profile is saved, the curtain closes and the host goes back to the main menu (eng_battle_quit_wanted); Adventure then starts a fresh engine. */
enum { BM_CLOSED, BM_MENU, BM_CONFIRM };
static int g_bmenu_sel, g_bmenu_down = -1;
static const char *const bm_items[2][3] = {{"Options", "Quit To Main Menu", "Return To Game"}, {"YES", "NO", NULL}};
static int bm_count(void) { return g_bmenu == BM_CONFIRM ? 2 : 3; }
static int bm_enabled(int i) { (void)i; return 1; }   /* T36: Options is built */
/* Placement from the owner's frame of the original (reference/native/InGameMenu.png), measured: the dialog box drawn as a nine-slice box (SexyApp's
 * dialogs: corners kept, the middles stretched) over (190,173)-(605,448) (the art has margins: the frame shows at y 183-410), ribbon included; the title on the ribbon, centred at x 398; three buttons
 * 248x40 at x 279, y 253/293/333, the button art (210x40 cels) stretched between its gold end caps; black labels. No dimming behind it.
 * "Are you sure?": the same box, its question under the ribbon, YES/NO lower (no frame of it yet, TODO(verify)). */
#define BM_X 190
#define BM_Y 173
#define BM_W 415
#define BM_H 275
static void bm_button_rect(int i, int *x, int *y, int *w, int *h) {
    *w = 248; *h = 40; *x = 279;
    *y = (g_bmenu == BM_CONFIRM ? 273 : 253) + i * 40;
}
static int bm_hit(int x, int y) {
    for (int i = 0; i < bm_count(); i++) { int bx, by, bw, bh; bm_button_rect(i, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return i; }
    return -1;
}
static void bm_open(const char *how) {
    if (g_bmenu || g_quitting || g_map || g_battle_over) return;
    g_bmenu = BM_MENU; g_bmenu_sel = 2; g_bmenu_down = -1;      /* the pad starts on Return To Game */
    eng_log("battle menu: open (%s); the game is paused", how);
}
static void bm_close(void) { g_bmenu = BM_CLOSED; eng_battle_reset_clock(); eng_log("battle menu: closed, back to the game"); }
static void bm_activate(int i) {
    if (i < 0 || i >= bm_count() || !bm_enabled(i)) return;
    if (g_bmenu == BM_MENU && i == 0) { eng_options_open("the battle menu"); return; }   /* T36 */
    if (g_bmenu == BM_MENU) {
        if (i == 2) bm_close();
        else { g_bmenu = BM_CONFIRM; g_bmenu_sel = 1; eng_log("battle menu: Quit To Main Menu: are you sure?"); }   /* the pad starts on NO */
        return;
    }
    if (i == 1) { g_bmenu = BM_MENU; g_bmenu_sel = 1; eng_log("battle menu: not quitting"); return; }
    g_bmenu = BM_CLOSED;
    quit_to_main_menu("battle menu");
}
static void quit_to_main_menu(const char *from) {      /* T9 / T40: the profile saved, the curtain closes, the host shows the main menu (eng_battle_quit_wanted) */
    g_quitting = 1;
    /* T42: quit in the middle of a chapter: the scripts' saved game (InGame, CurrentStage, ...) stays and the next Adventure resumes there; from the map or
     * after the battle ended it goes (the next Adventure starts the chapter picked by the scripts) */
    if (!g_map && !g_battle_over) eng_resume_pending = 1;
    else { eng_resume_pending = 0; profile_fresh_battle(); }
    int rc = eng_profile_file ? eng_profile_write() : 0;
    eng_log("%s: quit to the main menu (profile %s); the curtain closes", from, eng_profile_file ? (rc == 0 ? "saved" : "NOT saved") : "in memory only");
    curtain_close();
}
int eng_battle_quit_wanted(void) { return g_quitting && curtain_state() == CURTAIN_CLOSED; }
void eng_battle_quit_reset(void) { g_quitting = 0; }      /* T43: the host took the quit (back to the hut) */
int eng_battle_menu_open(void) { return g_bmenu; }
static void bm_mouse(int x, int y, int down) {
    int i = bm_hit(x, y);
    if (down) { g_bmenu_down = i; if (i >= 0) g_bmenu_sel = i; return; }
    if (i >= 0 && i == g_bmenu_down) bm_activate(i);
    g_bmenu_down = -1;
}
static void bm_key(int key) {
    int n = bm_count();
    switch (key) {
    case GFX_KEY_UP: case GFX_KEY_LEFT: for (int k = 0; k < n; k++) { g_bmenu_sel = (g_bmenu_sel + n - 1) % n; if (bm_enabled(g_bmenu_sel)) break; } break;
    case GFX_KEY_DOWN: case GFX_KEY_RIGHT: for (int k = 0; k < n; k++) { g_bmenu_sel = (g_bmenu_sel + 1) % n; if (bm_enabled(g_bmenu_sel)) break; } break;
    case GFX_KEY_CROSS: case GFX_KEY_SPACE: case GFX_KEY_ENTER: bm_activate(g_bmenu_sel); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: case GFX_KEY_BACKSPACE:
        if (g_bmenu == BM_CONFIRM) { g_bmenu = BM_MENU; g_bmenu_sel = 1; eng_log("battle menu: not quitting"); } else bm_close();
        break;
    default: break;
    }
}
static void bm_text(Painter *pt, const char *font, const char *s, int cx, int cy, Rgba col) {
    Value fv = global_v(font); EFont *f = fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL;
    if (!f) return;
    PTextCtx t = {pt, col, g_man.res[f->res].id, &f->font};
    font_draw(&f->font, s, cx - font_string_width(&f->font, s) / 2, cy + font_ascent(&f->font) / 2 - 1, ptext_blit, &t);
}
static void piece(Painter *pt, const char *key, const Image *im, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    if (sw == dw && sh == dh) { pt->blit(pt, key, im, sx, sy, sw, sh, dx, dy, NULL); return; }
    GfxQuad q; memset(&q, 0, sizeof q);
    q.sx = sx; q.sy = sy; q.sw = sw; q.sh = sh; q.dx = (float)dx; q.dy = (float)dy; q.dw = (float)dw; q.dh = (float)dh;
    q.r = q.g = q.b = q.a = 255; q.blend = GFX_BLEND_ALPHA;
    pt->draw_quad(pt, key, im, &q);
}
static void draw_nine(Painter *pt, const char *id, int x, int y, int w, int h) {     /* a third of the image per corner, the middles stretched */
    const Image *im = eng_image(id, NULL, NULL);
    if (!im) return;
    int cw = im->w / 3, ch = im->h / 3, mw = im->w - 2 * cw, mh = im->h - 2 * ch;
    int top = ch < h / 2 ? ch : h / 2, bot = top, left = cw < w / 2 ? cw : w / 2, right = left;
    int sxs[3] = {0, cw, cw + mw}, sws[3] = {cw, mw, cw}, sys[3] = {0, ch, ch + mh}, shs[3] = {ch, mh, ch};
    int dxs[3] = {x, x + left, x + w - right}, dws[3] = {left, w - left - right, right}, dys[3] = {y, y + top, y + h - bot}, dhs[3] = {top, h - top - bot, bot};
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++)
        piece(pt, id, im, sxs[c] + (c == 2 ? cw - dws[2] : 0), sys[r] + (r == 2 ? ch - dhs[2] : 0), c == 1 ? sws[1] : dws[c], r == 1 ? shs[1] : dhs[r], dxs[c], dys[r], dws[c], dhs[r]);
}
static void draw_button3(Painter *pt, const char *id, int cel, int x, int y, int w) {    /* one cel, its 24-px end caps kept, the middle stretched */
    int cols = 1, rows = 1; const Image *im = eng_image(id, &cols, &rows);
    if (!im || cols < 1) return;
    int cw = im->w / cols, chh = im->h / (rows < 1 ? 1 : rows), sx = (cel % cols) * cw, cap = 24;
    piece(pt, id, im, sx, 0, cap, chh, x, y, cap, chh);
    piece(pt, id, im, sx + cap, 0, cw - 2 * cap, chh, x + cap, y, w - 2 * cap, chh);
    piece(pt, id, im, sx + cw - cap, 0, cap, chh, x + w - cap, y, cap, chh);
}
static void bm_draw(Painter *pt) {
    if (!g_bmenu) return;
    draw_nine(pt, "IMAGE_DIALOG", BM_X, BM_Y, BM_W, BM_H);
    const char *tid = g_bmenu == BM_CONFIRM ? "IMAGE_DIALOG_BANNER_RUSURE" : "IMAGE_DIALOG_BANNER_MENU";
    const Image *ti = eng_image(tid, NULL, NULL);
    if (ti) pt->blit(pt, tid, ti, 0, 0, ti->w, ti->h, 398 - ti->w / 2, 211 - ti->h / 2, NULL);
    if (g_bmenu == BM_CONFIRM) bm_text(pt, "FONT_LARGE", "Quit to the main menu?", 403, 250, (Rgba){70, 45, 10, 255});
    for (int i = 0; i < bm_count(); i++) {
        int bx, by, bw, bh; bm_button_rect(i, &bx, &by, &bw, &bh);
        int en = bm_enabled(i), over = i == g_bmenu_sel || (g_mx >= bx && g_mx < bx + bw && g_my >= by && g_my < by + bh);
        draw_button3(pt, "IMAGE_DIALOG_BUTTON", !en ? 3 : g_bmenu_down == i ? 2 : over ? 1 : 0, bx, by, bw);
        bm_text(pt, "FONT_LARGE", bm_items[g_bmenu == BM_CONFIRM][i], bx + bw / 2, by + bh / 2, en ? (Rgba){0, 0, 0, 255} : (Rgba){60, 60, 40, 255});
    }
}
static int menu_button_hit(int x, int y) {
    int cols = 1, rows = 1; const Image *im = eng_image("IMAGE_BUTTON_MENU", &cols, &rows);
    int w = im && cols > 0 ? im->w / cols : 160, h = im && rows > 0 ? im->h / rows : 36;
    return x >= 571 && x < 571 + w && y >= 564 && y < 564 + h;
}
/* X on a focused button (T2). Attack does what a click does (nothing while it is grey); Scramble as L; Menu opens the battle menu (T9). */
/* ---- potions (the owner, 2026-11-26: "no potion functionality"). The C++ Board called gBattleEngine:CheckIfClickedItem / CoordOverItemCPP / UseItem (exe
 * strings); the readme: potions = 1 health, 2 power-up, 3 purify, and a potion does not end the turn. Lex's three item slots (mItemSlots, 0-based) stand on
 * their pedestals at mDisplayAnim.mXOff/mYOff, 65 x 65 (BattleEngine:CoordOverItemCPP). A click or tap on a slot with a potion: gBattleEngine:UseItem(slot)
 * (which checks CanClickItems: Lex's turn, idle). The pad (ours): Left from the grid's left column moves the focus onto the potions, Left/Right among the
 * slots that hold one, Cross drinks, Right from the last slot, Up or Down go back to the grid. ---- */
static int g_item_focus = -1;
static int item_slot(int i, int *x, int *y) {              /* 1 if slot i holds a potion; its place */
    Value lex = idx_get(global_v("gBattleEngine"), "mPlayerPtr"), slots = idx_get(lex, "mItemSlots");
    Value sl = slots.t == T_TABLE ? table_get(slots.v.h, vnum(i)) : NILV, an = idx_get(sl, "mDisplayAnim"), na = idx_get(sl, "mNumActive");
    Value xo = idx_get(an, "mXOff"), yo = idx_get(an, "mYOff");
    if (xo.t != T_NUM || yo.t != T_NUM) return 0;
    *x = (int)xo.v.n; *y = (int)yo.v.n;
    return na.t == T_NUM && na.v.n > 0;
}
static int item_hit(int mx, int my) { for (int i = 0; i < 3; i++) { int x, y; if (item_slot(i, &x, &y) && mx >= x && mx < x + 65 && my >= y && my < y + 65) return i; } return -1; }
static void item_use(int i, const char *how) {
    int x, y;
    if (i < 0 || !item_slot(i, &x, &y)) return;
    Value a = vnum(i);
    eng_log("potion: slot %d (%s): gBattleEngine:UseItem", i + 1, how);
    call_global_m("gBattleEngine", "UseItem", &a, 1, NULL);
    if (g_item_focus >= 0 && !item_slot(g_item_focus, &x, &y)) {         /* the focused slot is empty now: another, or back to the grid */
        int j = -1; for (int k = 2; k >= 0; k--) if (item_slot(k, &x, &y)) { j = k; break; }
        g_item_focus = j;
    }
}
static int item_next(int from, int step) { int x, y; for (int i = from + step; i >= 0 && i < 3; i += step) if (item_slot(i, &x, &y)) return i; return -1; }
static void focus_activate(void) {
    if (g_focus == GC_FOCUS_ATTACK) {
        if (!attack_lit()) { eng_log("focus: X on Attack while it is grey (%s): nothing happens", g_submitted ? "the word is out" : g_valid ? "attack disabled" : "no valid word"); return; }
        do_attack();
    } else if (g_focus == GC_FOCUS_SCRAMBLE) scramble_pressed("X");
    else if (g_focus == GC_FOCUS_MENU) bm_open("X on Menu");
}
void eng_battle_key(int key) {
    if (eng_tome_active()) { eng_tome_key(key); return; }
    if (g_cr_on) { if (key == GFX_KEY_CROSS || key == GFX_KEY_CIRCLE || key == GFX_KEY_ENTER || key == GFX_KEY_ESCAPE || key == GFX_KEY_SPACE) credits_input(); return; }
    if (g_mg_on) { eng_minigame_key(key); return; }
    if (global_v("gBattleEngine").t != T_TABLE && !g_map) return;     /* after a mini-game the map runs without a BattleEngine (T43) */
    int n = GRID_N * GRID_N;
    if (g_cp_active) {                              /* T26: Cross (or Square, Enter, Space) is a click on the panel */
        if (key == GFX_KEY_CROSS || key == GFX_KEY_SPACE || key == GFX_KEY_ENTER || key == GFX_KEY_SQUARE) cp_advance();
        return;
    }
    if (eng_options_active()) { eng_options_key(key); return; }
    if (sd_active()) { sd_key(key); return; }       /* T43: a script dialog */
    if (g_map) { map_key(key); return; }
    if (g_bmenu) { bm_key(key); return; }
    if (g_quitting) return;
    if (g_levelup_mode) {                       /* the pad has no "click anywhere": Cross (or Square, Enter) is a click on the level-up screen */
        if (key == GFX_KEY_CROSS || key == GFX_KEY_SPACE || key == GFX_KEY_SQUARE || key == GFX_KEY_ENTER) { eng_battle_mouse(400, 300, 1, 1); eng_battle_mouse(400, 300, 1, 0); }
        return;
    }
    focus_check();
    {   /* T44: the Arena's checkpoint (BattleEngine:UpdateCheckpointOverlay waits in mCheckpointState 2 for a click: MouseDown moves it to 3) */
        Value cs = idx_get(global_v("gBattleEngine"), "mCheckpointState");
        if (cs.t == T_NUM && cs.v.n >= 0 && (key == GFX_KEY_CROSS || key == GFX_KEY_SQUARE || key == GFX_KEY_ENTER)) {
            eng_battle_mouse(400, 300, 1, 1); eng_battle_mouse(400, 300, 1, 0);
            return;
        }
    }
    if (!strcmp(eng_battle_state_name(), "END_CHAPTER") && (key == GFX_KEY_CROSS || key == GFX_KEY_SQUARE || key == GFX_KEY_ENTER)) {     /* END_CHAPTER: the pad has no "click anywhere" */
        eng_battle_mouse(400, 300, 1, 1); eng_battle_mouse(400, 300, 1, 0);
        return;
    }
    switch (key) {
    case GFX_KEY_ENTER: case GFX_KEY_4: case GFX_KEY_SQUARE: do_attack(); break;                 /* readme: Enter or 4; Vita: square */
    case GFX_KEY_BACKSPACE: case GFX_KEY_CIRCLE: if (g_nword && !g_submitted) deselect_from(g_nword - 1); break;  /* the last tile */
    case GFX_KEY_TRIANGLE: if (g_nword && !g_submitted) deselect_from(0); break;
    case GFX_KEY_L: scramble_pressed("L"); break;
    case GFX_KEY_R: hint_close_newest(); break;                         /* ours: the pad closes the arrow hint shown */
    case GFX_KEY_LEFT: case GFX_KEY_RIGHT: case GFX_KEY_UP: case GFX_KEY_DOWN: {   /* D-pad cursor over the grid's tiles; the hover glow and our frame (cursor_draw) show it */
        unsigned char occ[GRID_N * GRID_N];
        board_occ(occ);
        int dir = key == GFX_KEY_LEFT ? GC_LEFT : key == GFX_KEY_RIGHT ? GC_RIGHT : key == GFX_KEY_UP ? GC_UP : GC_DOWN;
        g_cur_pad = 1;
        if (g_item_focus >= 0) {                              /* on the potions: along them, or back to the grid */
            int j = dir == GC_LEFT ? item_next(g_item_focus, -1) : dir == GC_RIGHT ? item_next(g_item_focus, 1) : -1;
            if (dir == GC_LEFT && j < 0) break;               /* the first one: stay */
            if (j >= 0) { g_item_focus = j; break; }
            g_item_focus = -1;
            if (g_cursor >= 0) set_hover(g_cursor);
            break;
        }
        if (g_focus) {                                        /* on a button: along the buttons, or Up back into the grid (gridcur_focus_move) */
            int f = gridcur_focus_move(occ, GRID_N, GRID_N, g_focus, dir, &g_focus_col, focus_en());
            if (f >= 0) { g_focus = 0; g_cur_hidden = 0; g_cur_dir = dir; g_cursor = f; set_hover(f); }
            else g_focus = f;
            break;
        }
        if (g_cursor < 0) {                                   /* the first press shows the cursor (top-left tile first) */
            int c = gridcur_nearest(occ, GRID_N, GRID_N, g_cur_hidden ? g_cur_last : 0, GC_NONE);
            if (c < 0) {                                      /* no tiles: it appears when one returns; Down still reaches the buttons */
                if (!g_cur_hidden) { g_cur_hidden = 1; g_cur_last = 0; }
                if (dir == GC_DOWN) { int f = gridcur_focus_move(occ, GRID_N, GRID_N, g_cur_last, GC_DOWN, &g_focus_col, focus_en()); if (f < 0) g_focus = f; }
                break;
            }
            g_cur_hidden = 0; g_cursor = c;
        } else {
            if (dir == GC_LEFT && g_cursor % GRID_N == 0 && !g_submitted) {   /* Left from the left column: the potions, if Lex has one */
                int j = item_next(3, -1);
                if (j >= 0) { g_item_focus = j; set_hover(-1); break; }
            }
            int f = gridcur_focus_move(occ, GRID_N, GRID_N, g_cursor, dir, &g_focus_col, focus_en());
            if (f < 0) { g_focus = f; set_hover(-1); break; }   /* Down from the bottom row: Attack, or the enabled button on that side */
            g_cur_dir = dir;
            g_cursor = f;
        }
        set_hover(g_cursor);
        break; }
    case GFX_KEY_CROSS: case GFX_KEY_SPACE:
        if (g_item_focus >= 0) { g_cur_pad = 1; item_use(g_item_focus, "Cross"); break; }
        if (g_focus) { g_cur_pad = 1; focus_activate(); break; }
        if (g_be_state == 2 && player_stunned()) { stun_dismiss("Cross"); break; }
        if (g_cursor >= 0 && on_board(g_cursor) && !g_submitted) { g_cur_pad = 1; select_tile(g_cursor); (void)n; }
        break;
    default: break;
    }
}
int eng_battle_word(char *out, int outsz, int *valid, int *attack_lit_out) {
    word_text(out, outsz);
    if (valid) *valid = g_valid;
    if (attack_lit_out) *attack_lit_out = attack_lit();
    return g_nword;
}
/* a tile object per cell, registered with the tile engine as the C++ did (TileEngine:RegisterTile(tile, letter) sets the letter and the base animation) */
/* a new tile object in cell i with that letter, standing at x,y (the C++ CreateTile + RegisterTile as the board did it at the start) */
/* T3: a pool of tile objects made ahead (C object + CreateLinkedObject("Tile"), i.e. Tile:new, which builds ~19 animations and ~18 particles per tile:
 * ~4 ms each on the Vita, so a 10-tile refill took ~40 ms in one update). The pool is filled at the preload and topped up one tile per frame
 * (tile_pool_fill); new_tile takes one and only registers it with its letter. The tiles exist before the original would have made them, so the
 * script RNG is consumed in a different order; harmless while the letters are placeholders. TODO(verify) */
#define TILE_POOL 16
static int g_pool_n;
static Value pool_take(void) {
    Table *pool = reg("eng_tile_pool");
    if (g_pool_n <= 0) return NILV;
    Value v = table_get(pool, vnum(g_pool_n - 1));
    table_set(L, pool, vnum(g_pool_n - 1), NILV);
    g_pool_n--;
    return v;
}
static int tile_pool_fill(int max) {
    Table *pool = reg("eng_tile_pool");
    int made = 0;
    while (g_pool_n < TILE_POOL && made < max) {
        Value cobj = new_cobj("Tile");
        table_set(L, pool, vnum(g_pool_n), cobj);                         /* rooted before any Lua runs */
        if (create_linked("Tile", cobj) < 0) { table_set(L, pool, vnum(g_pool_n), NILV); return made; }
        g_pool_n++; made++;
    }
    return made;
}
static int new_tile(int i, char letter, double x, double y) {
    Value cobj = pool_take(), args[2];
    int pooled = cobj.t == T_TABLE;
    if (!pooled) cobj = new_cobj("Tile");
    table_set(L, reg("eng_tiles"), vnum(i), cobj);                      /* rooted before any Lua runs */
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    if (!pooled && create_linked("Tile", cobj) < 0) return -1;
    double t1 = vm_gc_clock ? vm_gc_clock() : 0;
    char ch[2] = {letter, 0};
    args[0] = cobj; args[1] = vstr(vm_cstr(ch));
    if (call_global_m("gTileEngine", "RegisterTile", args, 2, NULL) < 0) return -1;
    if (vm_gc_clock) { g_nt_link_s += t1 - t0; g_nt_reg_s += vm_gc_clock() - t1; }
    g_grid[i] = cobj;
    g_tm[i] = (TileMove){x, y, x, y, x, y, 1, 0, 0};
    Value xy[3] = {cobj, vnum(x), vnum(y)};
    call_global_m("gTileEngine", "TileXYChanged", xy, 3, NULL);
    return 0;
}
static char g_carry_letters[GRID_N * GRID_N + 1];
static const char *g_carry_gem[GRID_N * GRID_N];
static int g_carry_state;              /* 0 none, 1 saved (the next board_make uses it), 2 letters placed, gems pending (eng_battle_update adds them) */
static int board_setup(const char *letters) {
    for (int i = 0; i < GRID_N * GRID_N; i++) {
        double x, y; cell_xy(i, &x, &y);
        if (new_tile(i, letters[i], x, y) < 0) return -1;
    }
    g_nword = 0; g_valid = 0; g_submitted = 0; g_hover = -1; g_cursor = -1; g_cur_dir = GC_NONE; g_cur_hidden = 0; g_cur_last = 0; g_cur_pad = 0; g_focus = 0; g_focus_col = 0;
    return 0;
}
static int board_make(void) {
    char letters[GRID_N * GRID_N + 1];
    if (g_fixed_board) snprintf(letters, sizeof letters, "%s", g_fixed_board); else make_board(letters);
    if (g_carry_state == 1 && !g_fixed_board) {          /* the last chapter's board (board_carry_save) */
        for (int i = 0; i < GRID_N * GRID_N; i++) if (g_carry_letters[i]) letters[i] = g_carry_letters[i];
        g_carry_state = 2;
        eng_log("board carry: the last chapter's letters");
    }
    eng_log("battle 3/4: the 4x4 board %s (%s)", letters, g_fixed_board ? "fixed by the caller" : g_freq_state > 0 ? "drawn from the exe's letter table" : "drawn from English letter frequencies");
    if (board_setup(letters) < 0) return -1;
    g_board_made = 1;
    return 0;
}
/* Button positions: findpos on reference/native/battle.png, FINDPOS_SHOT=1 (docs/battle_plan.md). Cels: 0 normal, 1 hover, 2 pressed, 3 disabled
 * (read off the strips; Attack also has 4 = "Immune"). Attack at 279,541, Scramble 64,564, Menu 571,564. In frames 04 and 06 (chapters 1 and 2) Scramble is the
 * grey cel: BattleEngine calls gBoard:SetScrambleVisible(false) there, which we draw as the disabled cel. The Attack button is cel 0 when the word is valid
 * (frame 04: green) and cel 3 otherwise (native/battle.png, frame 06: grey); cel 1 on hover and 2 pressed are guesses (docs/battle_questions.md 3).
 * The glow around it is images/pam/fx_attackbutton.pam (EnableAttackBtnPAM), origin placed so its 308x80 box surrounds the 244x60 button. TODO(verify) */
static void draw_cel(Painter *pt, const char *id, int cel, int x, int y) {
    int cols = 1, rows = 1;
    const Image *im = eng_image(id, &cols, &rows);
    if (!im || cols < 1) return;
    int cw = im->w / cols, ch = im->h / rows;
    pt->blit(pt, id, im, (cel % cols) * cw, (cel / cols) * ch, cw, ch, x, y, NULL);
}
static void board_draw_buttons(Painter *pt) {
    int lit = attack_lit(), over = (g_mx >= ATK_X && g_mx < ATK_X + 244 && g_my >= ATK_Y && g_my < ATK_Y + 60) || g_focus == GC_FOCUS_ATTACK;   /* pad focus: the hover cel */
    if (lit && g_attack_fx && !g_attack_pam_off) pam_anim_draw(g_attack_fx, pt, (float)(ATK_X - 32), (float)(ATK_Y - 10), NULL);
    if (g_battle_btn_img[0]) draw_cel(pt, g_battle_btn_img, 0, ATK_X, ATK_Y);       /* T44: the Arena's "enemy attacking" face */
    else draw_cel(pt, "IMAGE_BUTTON_ATTACK", !lit ? 3 : g_attack_down ? 2 : over ? 1 : 0, ATK_X, ATK_Y);
    draw_cel(pt, "IMAGE_BUTTON_SCRAMBLE", !g_scramble_visible || (g_scramble_disabled && !g_scramble_normal_look) ? 3 : 0, 64, 564);
    draw_cel(pt, "IMAGE_BUTTON_MENU", 0, 571, 564);
}
static int g_word_drawn, g_word_behind;   /* word-row tiles drawn in the last frame, and whether behind the creatures (tests: eng_battle_word_drawn) */
int eng_battle_word_drawn(int *behind) { if (behind) *behind = g_word_behind; return g_word_drawn; }
/* the word row. draw_extra_stuff = true draws the word-power sparkles under the tiles. behind: drawn before the creatures (a submitted word, see eng_battle_draw) */
static void board_draw_word(Value g, int behind) {
    Value args[2 + GRID_N * GRID_N * 3];
    int k = 2;
    args[0] = g; args[1] = vbool(1);
    g_word_drawn = 0; g_word_behind = behind;
    for (int w = 0; w < g_nword; w++, g_word_drawn++) { int i = g_word[w]; args[k++] = g_grid[i]; args[k++] = vnum(g_tm[i].x); args[k++] = vnum(g_tm[i].y); }
    if (k > 2) call_global_m("gTileEngine", "Draw", args, k, NULL);
}
/* ---- extra effects (ours, the owner 2026-12-06; the Options "Extra Effects" box, on by default): puffs when the tiles are scrambled, a glint that runs
 * over each gem tile every few seconds, a shake of the battle view when Lex loses a heart or more in one hit. Drawn with the game's own word-power sparkle
 * (IMAGE_WP_SPARKLE_MEDIUM, 14 cels of 20 px), additive. Not in the original. ---- */
#define FX_N 48
static struct { double x, y, t, scale; int on; } g_fx[FX_N];
static double g_fx_clock;          /* seconds of battle: the glints' clock */
#define FX_SECS 0.45               /* one sparkle's 14 cels */
static void fx_add(double x, double y, double delay, double scale) {
    for (int i = 0; i < FX_N; i++) if (!g_fx[i].on) { g_fx[i].x = x; g_fx[i].y = y; g_fx[i].t = -delay; g_fx[i].scale = scale; g_fx[i].on = 1; return; }
}
static void fx_tick(double dt) {
    g_fx_clock += dt;
    for (int i = 0; i < FX_N; i++) if (g_fx[i].on && (g_fx[i].t += dt) >= FX_SECS) g_fx[i].on = 0;
    if (g_shake_t > 0) g_shake_t = g_shake_t > dt ? g_shake_t - dt : 0;
}
static void fx_shake(double hearts) {
    if (!eng_options_fx() || hearts < 1) return;
    g_shake_len = g_shake_t = 0.45; g_shake_amp = hearts >= 3 ? 9 : hearts >= 2 ? 7 : 5;
    eng_log("extra effects: a shake (Lex lost %g heart(s) in one hit)", hearts);
}
static void fx_sparkle(Painter *pt, double cx, double cy, double u, double scale, int alpha) {   /* u: 0..1 through the animation */
    const Image *im = eng_image("IMAGE_WP_SPARKLE_MEDIUM", NULL, NULL);
    if (!im || u < 0 || u >= 1) return;
    int cw = im->w / 14, cel = (int)(u * 14); if (cel > 13) cel = 13;
    GfxQuad q; memset(&q, 0, sizeof q);
    q.sx = cel * cw; q.sy = 0; q.sw = cw; q.sh = im->h;
    q.dw = (float)(cw * scale); q.dh = (float)(im->h * scale); q.dx = (float)(cx - q.dw / 2); q.dy = (float)(cy - q.dh / 2);
    q.r = q.g = q.b = 255; q.a = (unsigned char)alpha; q.blend = GFX_BLEND_ADD;
    pt->draw_quad(pt, "IMAGE_WP_SPARKLE_MEDIUM", im, &q);
}
static void fx_draw(Painter *pt) {
    if (!pt || !eng_options_fx()) return;
    for (int i = 0; i < FX_N; i++) if (g_fx[i].on && g_fx[i].t >= 0) fx_sparkle(pt, g_fx[i].x, g_fx[i].y, g_fx[i].t / FX_SECS, g_fx[i].scale, 255);
    for (int i = 0; i < GRID_N * GRID_N; i++) {          /* the glints: each gem tile every 3.2 s, cells out of step, a sweep from the top-left corner */
        if (!on_board(i) || g_tm[i].moving || !tile_gem(i)) continue;
        double ph = fmod(g_fx_clock + i * 0.77, 3.2);
        if (ph >= FX_SECS) continue;
        double u = ph / FX_SECS;
        fx_sparkle(pt, g_tm[i].x + 12 + 26 * u, g_tm[i].y + 12 + 26 * u, u, 1.3, 230);
    }
}
static void board_draw_tiles(Value g) {
    Value args[2 + GRID_N * GRID_N * 3];
    int k = 0;
    args[k++] = g; args[k++] = vbool(0);
    int falling = 0;
    for (int i = 0; i < GRID_N * GRID_N; i++) if (on_board(i) && g_tm[i].falling) falling = 1;
    /* while new tiles fall in, the grid's tiles are clipped at the grid's top edge: they come out from behind it (TODO(verify) against the original) */
    if (falling && g_pt && g_pt->clip) g_pt->clip(g_pt, GRID_X - 20, GRID_Y, GRID_N * 50 + 40, 600 - GRID_Y);
    for (int i = 0; i < GRID_N * GRID_N; i++) if (on_board(i)) { args[k++] = g_grid[i]; args[k++] = vnum(g_tm[i].x); args[k++] = vnum(g_tm[i].y); }
    if (k > 2) call_global_m("gTileEngine", "Draw", args, k, NULL);
    if (falling && g_pt && g_pt->clip) g_pt->clip(g_pt, 0, 0, 0, 0);
    if (!g_submitted) board_draw_word(g, 0);          /* a submitted word is drawn behind the creatures instead (eng_battle_draw) */
    fx_draw(g_pt);
}
/* ---- the D-pad cursor overlay (ours, not the game's: the original was played with a mouse). Drawn over the board after the tiles: a soft additive glow, a
 * dark 2 px outline and a bright 4 px frame around the tile's edge, pulsing between 70 and 100% alpha at 2 Hz on the battle's update clock (100 per second, so
 * the pulse is the same at any frame rate). The glow is a generated image (no image in the pak has a tile-sized ring: the GLOW images are word-power and
 * altar shapes). Only while the cursor is on a tile; eng_cursor_overlay turns it on (the Vita app). The debug crosshair is separate (menuapp). ---- */
int eng_cursor_overlay;
#define CUR_TILE 50
#define CUR_GLOW 14          /* glow reach outside (and inside) the tile edge */
static Image g_glow_img;
static const Image *cursor_glow(void) {
    if (g_glow_img.rgba) return &g_glow_img;
    int s = CUR_TILE + 2 * CUR_GLOW;
    unsigned char *px = (unsigned char *)malloc((size_t)s * s * 4);
    if (!px) return NULL;
    for (int y = 0; y < s; y++) for (int x = 0; x < s; x++) {
        /* signed distance to the tile's edge (a 50x50 box), soft on both sides */
        double dx = fabs(x + 0.5 - s / 2.0) - CUR_TILE / 2.0, dy = fabs(y + 0.5 - s / 2.0) - CUR_TILE / 2.0;
        double out = sqrt((dx > 0 ? dx * dx : 0) + (dy > 0 ? dy * dy : 0)), in = dx > dy ? dx : dy, d = out > 0 ? out : -in;
        double v = 1 - fabs(d) / CUR_GLOW; v = v < 0 ? 0 : v * v;
        unsigned char *p = px + ((size_t)y * s + x) * 4;
        p[0] = p[1] = p[2] = 255; p[3] = (unsigned char)(v * 255 + 0.5);
    }
    g_glow_img.w = g_glow_img.h = s; g_glow_img.rgba = px;
    return &g_glow_img;
}
static void rect_ring(Painter *pt, int x, int y, int w, int h, int th, Rgba c) {   /* a w x h ring, th thick, top-left x,y */
    pt->fill(pt, x, y, w, th, c); pt->fill(pt, x, y + h - th, w, th, c); pt->fill(pt, x, y + th, th, h - 2 * th, c); pt->fill(pt, x + w - th, y + th, th, h - 2 * th, c);
}
static unsigned long g_cur_ticks;    /* updates run in this battle: the pulse clock */
/* the frame around a w x h box at x,y: the glow nine-sliced (corners and edges keep the tile's falloff on a wider box; a 50x50 box draws it 1:1), the dark
 * outline and the bright frame. A button with the pad focus (T2) gets the same frame as a tile. */
static void focus_frame(Painter *pt, int x, int y, int w, int h) {
    double pulse = 0.85 + 0.15 * sin(g_cur_ticks * (2 * 3.14159265358979 * 2 / 100.0));   /* 70..100%, 2 Hz */
    const Image *gl = cursor_glow();
    if (gl && pt->draw_quad) {
        const int G2 = 2 * CUR_GLOW, mid = gl->w - 2 * G2;              /* corner slice size; the image's middle */
        const int sx[3] = {0, G2, gl->w - G2}, sw[3] = {G2, mid, G2};
        const int dw[3] = {G2, w + 2 * CUR_GLOW - 2 * G2, G2}, dh[3] = {G2, h + 2 * CUR_GLOW - 2 * G2, G2};
        int dx = x - CUR_GLOW;
        for (int i = 0; i < 3; i++) {
            int dy = y - CUR_GLOW;
            for (int j = 0; j < 3; j++) {
                if (dw[i] > 0 && dh[j] > 0) {
                    GfxQuad q; memset(&q, 0, sizeof q);
                    q.sx = sx[i]; q.sy = sx[j]; q.sw = sw[i]; q.sh = sw[j];
                    q.dx = (float)dx; q.dy = (float)dy; q.dw = (float)dw[i]; q.dh = (float)dh[j];
                    q.r = 255; q.g = 220; q.b = 90; q.a = (unsigned char)(150 * pulse); q.blend = GFX_BLEND_ADD;
                    pt->draw_quad(pt, "eng_cursor_glow", gl, &q);
                }
                dy += dh[j] > 0 ? dh[j] : 0;
            }
            dx += dw[i] > 0 ? dw[i] : 0;
        }
    }
    unsigned char a = (unsigned char)(255 * pulse + 0.5);
    rect_ring(pt, x - 4, y - 4, w + 8, h + 8, 2, (Rgba){16, 10, 0, a});   /* dark outline, outside the frame: contrast on light tiles and on the dark panel */
    rect_ring(pt, x - 2, y - 2, w + 4, h + 4, 4, (Rgba){255, 214, 0, a}); /* bright frame, straddling the edge (2 px out, 2 px in): saturated, so it
                                                                           * does not read as the cream tile border or the game's own hover tint */
}
static void button_rect(int focus, int *x, int *y, int *w, int *h) {
    const char *id = focus == GC_FOCUS_SCRAMBLE ? "IMAGE_BUTTON_SCRAMBLE" : focus == GC_FOCUS_MENU ? "IMAGE_BUTTON_MENU" : "IMAGE_BUTTON_ATTACK";
    *x = focus == GC_FOCUS_SCRAMBLE ? 64 : focus == GC_FOCUS_MENU ? 571 : ATK_X;
    *y = focus == GC_FOCUS_ATTACK ? ATK_Y : 564;
    *w = 244; *h = 60;
    int cols = 1, rows = 1;
    const Image *im = eng_image(id, &cols, &rows);
    if (im && cols > 0 && rows > 0) { *w = im->w / cols; *h = im->h / rows; }
}
static void cursor_draw(Painter *pt) {
    if (!eng_cursor_overlay) return;
    if (g_item_focus >= 0) { int x, y; if (item_slot(g_item_focus, &x, &y)) focus_frame(pt, x, y, 65, 65); else g_item_focus = -1; return; }   /* a potion */
    if (g_focus) { int x, y, w, h; button_rect(g_focus, &x, &y, &w, &h); focus_frame(pt, x, y, w, h); return; }
    if (g_cursor < 0 || !on_board(g_cursor)) return;
    focus_frame(pt, (int)floor(g_tm[g_cursor].x + 0.5), (int)floor(g_tm[g_cursor].y + 0.5), CUR_TILE, CUR_TILE);
}
/* T3 diagnostics: a native call over 20 ms in the battle is logged with its name (class methods in the registry's class tables, then the global libraries) */
static int cf_name_in(Table *t, CFn f, const char *prefix, char *out, size_t outsz) {
    Value k = NILV, ok, ov;
    while (table_next(t, k, &ok, &ov)) { k = ok; if (ov.t == T_CFUNC && ov.v.f == f && ok.t == T_STR) { snprintf(out, outsz, "%s%s", prefix, ok.v.s->s); return 1; } }
    return 0;
}
static void slow_native(VM *Lx, CFn f, double sec) {
    (void)Lx;
    char nm[96] = "?";
    Value k = NILV, ok, ov;
    int found = 0;
    while (!found && table_next(L->registry, k, &ok, &ov)) {
        k = ok;
        if (ov.t != T_TABLE || ok.t != T_STR) continue;
        Value m = table_gets(ov.v.h, "__methods");
        if (m.t == T_TABLE) { char pre[64]; snprintf(pre, sizeof pre, "%s:", ok.v.s->s); found = cf_name_in(m.v.h, f, pre, nm, sizeof nm); }
    }
    k = NILV;
    while (!found && table_next(L->globals, k, &ok, &ov)) {
        k = ok;
        if (ok.t != T_STR) continue;
        if (ov.t == T_CFUNC && ov.v.f == f) { snprintf(nm, sizeof nm, "%s", ok.v.s->s); found = 1; }
        else if (ov.t == T_TABLE && ov.v.h != L->globals) { char pre[64]; snprintf(pre, sizeof pre, "%s.", ok.v.s->s); found = cf_name_in(ov.v.h, f, pre, nm, sizeof nm); }
    }
    eng_log("slow native call: %s took %.1f ms (state %s)", nm, sec * 1000, eng_battle_state_name());
}
static int a_false(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(0)); }
static int a_true(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(1)); }

/* the curtain transition (see a_DoCurtainTransition) and the Board's overlay callbacks (c_AddOverlayCallback) */
#define OVL_MAX 8
static char g_ovl[OVL_MAX][64]; static int g_novl;
static char g_curtain_open_cb[64];   /* T43: the callback of an opening asked for while the battle was over (the map runs it) */
static char g_curtain_cb[64];      /* DoCurtainTransition's callback, called when the curtain is closed */
/* ReturnToChapterSelect was called: the battle screen is gone in the original (the map screen is not built) */
int eng_battle_start(void) {
    Value args[4], out;
    g_pool_n = 0; g_board_made = 0;                                                        /* the pool lives in this VM's registry */
    g_battle_over = 0; g_novl = 0; g_curtain_cb[0] = 0;
    {   char m[256]; fast_install(L, m, sizeof m); eng_log("%s", m); fast_set_cel_natives(i_GetCelWidth, i_GetCelHeight);
        fast_install_fai(L, m, sizeof m); eng_log("%s", m); }
    vm_slow_native_cb = slow_native; vm_slow_native_s = eng_slow_native_ms / 1000;   /* T3 diagnostics */   /* Particle/AnimationClass:Update in C (src/engine/fastpath.c) */
    /* a new profile: the keys the battle reads without a default. The C++ created them with the profile; the values are the minimum a level-1 start needs
     * (docs/battle_questions.md, "new profile defaults"). Each one is logged. */
    {
        static const struct { const char *k; double v; } def[] = {{"XP", 0}, {"XPLevel", 1}, {"XPPercent", 0}, {"Health", 3}, {"MaxHealth", 3}, {"OffenseBonusPct", 0}, {NULL, 0}};
        for (int i = 0; def[i].k; i++)
            if (table_gets(store(), def[i].k).t == T_NIL) { table_sets(L, store(), def[i].k, vnum(def[i].v)); eng_log("profile default: %s = %g", def[i].k, def[i].v); }
    }
    {   /* per-letter word-length bonus: no script defines the values (ORIGINAL_LETTER_BONUSES is an empty table in main.lua, flagged "lidw", and nothing assigns
         * a letter), so the C++ filled it. The values are the readme's "adjusted word length" table minus the 1 that TileEngine:GetWordValue adds
         * (1 + LETTER_BONUSES[letter]); Q is the "Qu" tile. Source: the owner's readme.html, not the pak. */
        static const struct { const char *letters; double v; } lb[] = {{"AEIOUDGLNRST", 0}, {"BCFHMP", 0.25}, {"VWY", 0.5}, {"JK", 0.75}, {"XZ", 1}, {"Q", 1.75}, {NULL, 0}};
        Value ol = global_v("ORIGINAL_LETTER_BONUSES");
        if (ol.t == T_TABLE)
            for (int i = 0; lb[i].letters; i++)
                for (const char *p = lb[i].letters; *p; p++) { char key[2] = {*p, 0}; table_sets(L, ol.v.h, key, vnum(lb[i].v)); }
    }
    {   /* a profile that has been through chapter 1's tutorial: Tutorial.NeedsStageTutorial reads SeenStageDialog (list of {mChapter, mStage, mBook}), and with it
         * HasInitialTileDialog is false, so InitChapterStart calls the enemy's ChapterInit (the engage animation) at once. Without it the enemy waits for the intro
         * dialogs (convpanel, not built) and the tutorial's forced letter order (TileEngine:CanSelect) applies. TODO: the tutorial itself (a later milestone). */
        if (table_gets(store(), "SeenStageDialog").t == T_NIL) {     /* a saved profile (T8) keeps its own list */
            Table *e = vm_newtable(), *list = vm_newtable();
            table_sets(L, e, "mChapter", vnum(1)); table_sets(L, e, "mStage", vnum(0)); table_sets(L, e, "mBook", vnum(1));
            table_set(L, list, vnum(0), vtab(e));
            table_sets(L, store(), "SeenStageDialog", vtab(list));
        }
        table_sets(L, store(), "NeedsIntroTileHelp", vbool(0));
        /* Tutorial.SaveFirstProfile (Tutorial.lua:953, run when the first tutorial ends) sets AllowHealthBar = true: Lex.lua:168 reads it into mDisplayHealthBar,
         * so without it Lex has no hearts on screen. AllowXPBar stays unset: a later tutorial step (Tutorial.XPConvPanelDone) turns it on. */
        if (table_gets(store(), "AllowHealthBar").t == T_NIL) table_sets(L, store(), "AllowHealthBar", vbool(1));
        eng_log("profile default: SeenStageDialog = chapter 1 stage 0 of book 1, NeedsIntroTileHelp = false, AllowHealthBar = true (the tutorial is skipped)");
    }
    if (g_unlocked_class[0]) return hut_start_unlocked();     /* T43: a mini-game from the hut (unlocked mode: no BookManager, main.StartMinigameFromMainMenu) */
    g_arena = eng_arena; eng_arena = 0;
    {   /* T44: the Arena (timed mode). The C++ set main.SetTimedMode(true) before the BookManager loaded its books (LoadBookScripts then builds only the
         * TimedMode book, mBookNum -1, one chapter of the bosses from scripts/packs/BossList<n> for the books finished) and, for a new game,
         * main.NewTimedModeStarted (TM_Health 5, ...). TODO(verify) the checkpoint continuation (InitTimedModeCheckpoint, TM_InGame). */
        Value f = idx_get(global_v("main"), "SetTimedMode"), on = vbool(g_arena);
        if (f.t == T_LFUNC || f.t == T_CFUNC) call_fn("main.SetTimedMode", f, &on, 1, NULL);
        if (g_arena) {
            Value ig = table_gets(store(), "TM_InGame");
            Value nf = idx_get(global_v("main"), "NewTimedModeStarted");
            if (ig.t == T_BOOL && ig.v.b) eng_log("battle: the Arena run in progress continues (TM_InGame)");      /* TODO(verify): the original resumed it the same way */
            else if (nf.t == T_LFUNC || nf.t == T_CFUNC) { call_fn("main.NewTimedModeStarted", nf, NULL, 0, NULL); eng_log("battle: a new Arena run (main.NewTimedModeStarted)"); }
            Value cb = table_gets(store(), "CurrentBook");
            if (g_arena == 2 && !(cb.t == T_NUM && cb.v.n >= 4)) { table_sets(L, store(), "CurrentBook", vnum(4)); eng_log("battle: DEBUG arena: CurrentBook 4 (all three books done: every boss list)"); }
            else if (!(cb.t == T_NUM && cb.v.n >= 2)) eng_log("battle: the Arena with no book finished (CurrentBook %g): TimedMode adds no boss", cb.t == T_NUM ? cb.v.n : -1.0);
            {   /* the timed game's own keys (prefix TM_; main.lua's LoadProfileData reads TM_XP, TM_XPLevel, TM_XPPercent): the C++ made them with the game,
                 * as for the adventure's (see "a new profile" above). TM_LastEnemyIndex 0: cheat.lua's default. TODO(verify) the values the C++ used. */
                static const struct { const char *k; double v; } tdef[] = {{"TM_LastEnemyIndex", 0}, {"TM_XP", 0}, {"TM_XPLevel", 1}, {"TM_XPPercent", 0}, {"TM_CurrEnemyCounter", 0}, {NULL, 0}};
                for (int i = 0; tdef[i].k; i++)
                    if (table_gets(store(), tdef[i].k).t == T_NIL) { table_sets(L, store(), tdef[i].k, vnum(tdef[i].v)); eng_log("profile default: %s = %g", tdef[i].k, tdef[i].v); }
            }
            g_book = -1; g_chapter = 1; g_minigame = 0;
            eng_log("battle: the Arena (timed mode, the TimedMode book)");
        }
    }
    eng_log("battle 1/4: gBookManager (BookManager.NewCObject), LoadBookScripts, select book %d and the chapter (eng_battle_chapter)", g_book);
    g_bm_c = new_cobj("BookManager");
    table_sets(L, L->registry, "eng_bm_c", g_bm_c);
    if (create_linked("BookManager", g_bm_c) < 0) return -1;
    set_global_from_linked("gBookManager", g_bm_c);
    {   /* the widget's constants (C++; names in the exe, in this order): see the map section */
        static const char *const bmk[] = {"ButtonId_Back", "ButtonId_Continue", "ButtonId_Options", NULL};
        static const char *const bms[] = {"State_Normal", "State_BookSlideOut", "State_BookSlideIn", "State_MapSlideOut", "State_MapSlideIn", NULL};
        Value bm = global_v("gBookManager");
        Value cls = bm.t == T_TABLE && bm.v.h->meta ? table_gets(bm.v.h->meta, "__index") : NILV;
        Table *t = cls.t == T_TABLE ? cls.v.h : bm.t == T_TABLE ? bm.v.h : NULL;
        for (int i = 0; t && bmk[i]; i++) table_sets(L, t, bmk[i], vnum(i));
        for (int i = 0; t && bms[i]; i++) table_sets(L, t, bms[i], vnum(i));
        mb_init();
    }
    if (eng_debug_chapter > 0 && eng_debug_book >= 1 && eng_debug_book <= 3) { g_book = eng_debug_book; eng_log("battle: DEBUG start: book %d", g_book); }
    else if (eng_debug_chapter <= 0 && !g_arena) {      /* T25: the profile's book (after Book 1's end CurrentBook is 2; Book 1 has no open chapter left to start) */
        Value get = idx_get(global_v("profile"), "Get"), key = vstr(vm_cstr("CurrentBook")), cb = NILV;
        if (get.t == T_LFUNC || get.t == T_CFUNC) call_fn("profile.Get", get, &key, 1, &cb);
        if (cb.t == T_NUM && cb.v.n >= 1 && cb.v.n <= 3 && (int)cb.v.n != g_book) { g_book = (int)cb.v.n; eng_log("battle: the profile's current book: %d", g_book); }
    }
    eng_debug_book = 0;
    if (eng_debug_chapter > 0 && !eng_debug_prior_done) {      /* a debug start reopens its chapter: CompletedChapters[book] keeps only the chapters before it
                                                                 * (BookManager:StartGame needs an open chapter, or it passes nil to SetupLexWarpAnim) */
        Value get = idx_get(global_v("profile"), "Get"), set = idx_get(global_v("profile"), "Set"), key = vstr(vm_cstr("CompletedChapters")), all = NILV;
        if (get.t == T_LFUNC || get.t == T_CFUNC) call_fn("profile.Get", get, &key, 1, &all);
        Value lst = all.t == T_TABLE ? table_get(all.v.h, vnum(g_book)) : NILV;
        if (lst.t == T_TABLE) {
            Table *keep = vm_newtable(); int k = 0, dropped = 0;
            table_sets(L, L->registry, "eng_dbg_keep", vtab(keep));
            for (int i = 0; i < table_len(lst.v.h); i++) { Value c = table_get(lst.v.h, vnum(i)); if (c.t == T_NUM && c.v.n < eng_debug_chapter) table_set(L, keep, vnum(k++), c); else dropped++; }
            if (dropped) {
                table_set(L, all.v.h, vnum(g_book), vtab(keep));
                Value av[2] = {key, all};
                if (set.t == T_LFUNC || set.t == T_CFUNC) call_fn("profile.Set", set, av, 2, NULL);
                eng_log("battle: DEBUG start: chapter %d and later reopened in book %d (%d dropped from CompletedChapters)", eng_debug_chapter, g_book, dropped);
            }
            table_sets(L, L->registry, "eng_dbg_keep", NILV);
        }
    }
    if (eng_debug_chapter > 1 && eng_debug_prior_done) {      /* the book's earlier chapters done, as after a real playthrough: profile CompletedChapters[book] = {1..C-1}
                                                                * (Book.lua reads it when the book is selected; a list, 0-based like every script list) */
        Value get = idx_get(global_v("profile"), "Get"), set = idx_get(global_v("profile"), "Set"), key = vstr(vm_cstr("CompletedChapters")), all = NILV;
        if (get.t == T_LFUNC || get.t == T_CFUNC) call_fn("profile.Get", get, &key, 1, &all);
        if (all.t != T_TABLE) all = vtab(vm_newtable());
        table_sets(L, L->registry, "eng_dbg_done", all);                  /* rooted while we build it */
        Table *lst = vm_newtable();
        table_set(L, all.v.h, vnum(g_book), vtab(lst));
        for (int c = 1; c < eng_debug_chapter; c++) table_set(L, lst, vnum(c - 1), vnum(c));
        Value av[2] = {key, all};
        if (set.t == T_LFUNC || set.t == T_CFUNC) call_fn("profile.Set", set, av, 2, NULL);
        table_sets(L, L->registry, "eng_dbg_done", NILV);
        eng_log("battle: DEBUG start: chapters 1..%d of book %d marked done", eng_debug_chapter - 1, g_book);
    }
    eng_debug_prior_done = 0;
    /* BookManager:Setup = LoadBookScripts + the map's component coordinates (the slides, the buttons' rest positions: GetButtonY). The C++ called it when it
     * made the widget (no script does); without it the map's Draw finds no coordinates (T10). */
    if (call_global_m("gBookManager", "Setup", NULL, 0, NULL) < 0) return -1;
    args[0] = vnum(g_book); args[1] = vbool(1); args[2] = vbool(0);       /* load_res: Book:LoadChapterSelScreenResources sets the chapters' mini-map images the battle reads */
    if (call_global_m("gBookManager", "SelectBookNumber", args, 3, NULL) < 0) return -1;
    {   /* a saved profile (T8) whose chapter is done (the app was closed on the map, or this is the first start after a restart of the app): the first open
         * chapter instead. TODO: the original started at the map; the main menu's Adventure starts the battle directly here. */
        int nums[32], k = map_open_chapters(nums, 32), have = 0;
        for (int b = 1; k == 0 && eng_debug_chapter <= 0 && !g_arena && b <= 3; b++) {     /* the book has no open chapter (finished): the first book that has one. The original
                                                                                 * went to the map, whose Back led to the book shelf (not built) */
            if (b == g_book) continue;
            Value a3[3] = {vnum(b), vbool(1), vbool(0)};
            if (call_global_m("gBookManager", "SelectBookNumber", a3, 3, NULL) < 0) continue;
            k = map_open_chapters(nums, 32);
            if (k > 0) { eng_log("battle: book %d has no open chapter: book %d", g_book, b); g_book = b; }
        }
        if (k == 0) { Value a3[3] = {vnum(g_book), vbool(1), vbool(0)}; call_global_m("gBookManager", "SelectBookNumber", a3, 3, NULL); }
        if (eng_debug_chapter > 0) {
            g_chapter = eng_debug_chapter; eng_debug_chapter = 0; g_minigame = 0; have = 1; eng_log("battle: DEBUG start: chapter %d", g_chapter);
            if (g_chapter >= 100) {     /* T43: a mini-game (Book:AddMiniGame numbers them from 100), enabled as a won chapter would (BattleEngine: profile
                                         * EnabledMiniGames += {mBook, mNum, mCanPlay = true}, chapter.mMiniGameEnabled): without it its end (BookManager:
                                         * ChapterCompleted) failed on a fresh profile every update and the clock ran below zero (found on the Vita) */
                Value ch = book_chapter(g_chapter, 1);
                if (ch.t == T_TABLE) {
                    g_minigame = 1;
                    table_sets(L, ch.v.h, "mMiniGameEnabled", vbool(1));
                    Value get = idx_get(global_v("profile"), "Get"), set = idx_get(global_v("profile"), "Set"), key = vstr(vm_cstr("EnabledMiniGames")), all = NILV;
                    Value ga[2] = {key, vbool(0)};
                    if (get.t == T_LFUNC || get.t == T_CFUNC) call_fn("profile.Get", get, ga, 2, &all);
                    if (all.t != T_TABLE) all = vtab(vm_newtable());
                    table_sets(L, L->registry, "eng_dbg_mg", all);
                    Table *e = vm_newtable();
                    table_set(L, all.v.h, vnum(table_len(all.v.h)), vtab(e));
                    table_sets(L, e, "mBook", vnum(g_book)); table_sets(L, e, "mNum", vnum(g_chapter)); table_sets(L, e, "mCanPlay", vbool(1));
                    Value av[2] = {key, all};
                    if (set.t == T_LFUNC || set.t == T_CFUNC) call_fn("profile.Set", set, av, 2, NULL);
                    table_sets(L, L->registry, "eng_dbg_mg", NILV);
                    eng_log("battle: DEBUG start: mini-game %d enabled (profile EnabledMiniGames)", g_chapter);
                }
            }
            if (eng_resume_pending) { eng_resume_pending = 0; profile_fresh_battle(); }     /* T42: a saved battle in progress does not apply to the debug chapter */
        }
        if (g_minigame && book_chapter(g_chapter, 1).t == T_TABLE) have = 1;      /* T43: a mini-game from the map */
        else g_minigame = 0;
        for (int i = 0; i < k; i++) if (nums[i] == g_chapter) have = 1;
        if (!have && k > 0) {
            eng_log("battle: chapter %d is done or not open: chapter %d (the first open one)", g_chapter, nums[0]); g_chapter = nums[0];
            if (eng_resume_pending) {       /* T42 */
                eng_resume_pending = 0; profile_fresh_battle(); eng_log("battle: the saved battle in progress is dropped (not this chapter's)");
                if (eng_profile_file) eng_profile_write();
            }
        }
    }
    {   /* the chapter the map click would select (Book:SelectChapter also moves the map's arrows, which need the map screen): mark chapter 1 selected */
        Value book = idx_get(global_v("gBookManager"), "mSelectedBook"), ch;
        args[0] = vnum(g_chapter);
        if (g_minigame) ch = book_chapter(g_chapter, 1);
        else if (book.t != T_TABLE || call_m(book, "GetChapter", args, 1, &ch) < 0) ch = NILV;
        if (ch.t != T_TABLE) { eng_log("FAIL: Book:GetChapter(%d)", g_chapter); return -1; }
        table_sets(L, ch.v.h, "mSelected", vbool(1));
        if (g_minigame) eng_log("battle: mini-game %d", g_chapter); else eng_log("battle: chapter %d", g_chapter);
    }
    if (eng_debug_stage > 1) {
        table_sets(L, store(), "CurrentStage", vnum(eng_debug_stage)); table_sets(L, store(), "InGame", vbool(1));
        eng_log("battle: DEBUG start: enemy %d of the chapter (CurrentStage %d, InGame true)", eng_debug_stage, eng_debug_stage);
    }
    eng_debug_stage = 0;
    eng_resume_pending = 0;      /* T42: a kept battle is used once */
    eng_log("battle 2/4: gBookManager:StartGame()");
    if (call_global_m("gBookManager", "StartGame", NULL, 0, &out) < 0) return -1;
    if (g_mg_on) { eng_log("battle 4/4: ready (mini-game %s)", g_mg_class); return 0; }       /* T43: StartMiniGame made its own board */
    if (!g_board_made && board_make() < 0) return -1;           /* normally made with the battle screen (StartLoadChapterResources) */
    puzzle_ensure("battle start");
    tile_round("the battle's start");
    eng_log("battle 4/4: ready (gBoard %s, gBattleEngine %s)", vm_typename(global_v("gBoard").t), vm_typename(global_v("gBattleEngine").t));
    return 0;
}

/* ---- text layout ----
 * gCApp:GetWordWrappedHeight(text, width, lineSpacing, font) -> height in pixels: greedy word wrap at `width` (explicit '\n' breaks a line), each line costs
 * lineSpacing, -1 meaning the font's own line spacing (SexyApp's WriteWordWrapped convention, TODO(verify): the original's rounding and its handling of
 * very long words and of the '#' highlight marks, which are not counted here). Lines are separated at spaces only. */
/* "^RRGGBB^" colour codes inside text (common.DrawHilitedTextWrapped builds them: "^C80000^" red, "^" .. def_color .. "^"): no width; they set the colour
 * of what follows (alpha stays the current colour's). TODO(verify) SexyApp's exact syntax beyond these call sites. */
static int color_code(const char *p, Rgba *out) {
    if (p[0] != '^') return 0;
    unsigned v = 0;
    for (int i = 1; i <= 6; i++) {
        char c = p[i]; int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return 0;
        v = v * 16 + (unsigned)d;
    }
    if (p[7] != '^') return 0;
    if (out) { out->r = (unsigned char)(v >> 16); out->g = (unsigned char)(v >> 8); out->b = (unsigned char)v; }
    return 8;
}
static int text_width(const Font *f, const char *s, int len) {     /* the width of s[0..len) without colour codes */
    char b[300]; int k = 0;
    for (int i = 0; i < len && k < (int)sizeof b - 1; ) { int c = color_code(s + i, NULL); if (c) { i += c; continue; } b[k++] = s[i++]; }
    b[k] = 0;
    return font_string_width(f, b);
}
static int ww_count(const Font *f, const char *s, int width);     /* lines of the shared wrap (ww_layout, below) */
static int ww_height(const Font *f, int lines, int sp);
static int a_GetWordWrappedHeight(VM *Lx, Value *a, int n) {   /* (self, text, width, spacing, font) */
    (void)Lx;
    const char *s = str_arg(a, n, 1);
    EFont *f = n > 4 ? font_get(hidden_id(a[4], "__font")) : NULL;
    if (!s || !f) return vm_ret(L, vnum(0));
    int sp = (int)num_arg(a, n, 3, -1);
    if (sp < 0) sp = font_line_spacing(&f->font);
    return vm_ret(L, vnum(ww_height(&f->font, ww_count(&f->font, s, (int)num_arg(a, n, 2, 0)), sp)));
}
/* ---- more graphics calls the battle uses ---- */
/* SetScale(sx, sy, pivotX, pivotY): the following draws are scaled about the pivot (tiles pop up when hovered). Part of the state stack. */
static int g_SetScale(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (!gx) return 0;
    GState *s = &gx->st[gx->depth];
    s->scx = num_arg(a, n, 1, 1); s->scy = num_arg(a, n, 2, 1); s->pvx = num_arg(a, n, 3, 0); s->pvy = num_arg(a, n, 4, 0);
    s->scaled = !(s->scx == 1 && s->scy == 1);
    return 0;
}
/* DrawImageTiled(img, x, y, w, h): the image repeated over the rectangle, clipped by partial source rectangles at the right and bottom edges */
static void tile_rect(EGfx *gx, EImg *e, int sx, int sy, int sw, int sh, int x, int y, int w, int h) {
    if (sw <= 0 || sh <= 0) return;
    for (int yy = 0; yy < h; yy += sh)
        for (int xx = 0; xx < w; xx += sw)
            draw_img(gx, e, sx, sy, sw < w - xx ? sw : w - xx, sh < h - yy ? sh : h - yy, x + xx, y + yy);
}
static int g_DrawImageTiled(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (gx && e && e->state == 1) tile_rect(gx, e, 0, 0, img_w(e), img_h(e), (int)num_arg(a, n, 2, 0), (int)num_arg(a, n, 3, 0), (int)num_arg(a, n, 4, 0), (int)num_arg(a, n, 5, 0));
    return 0;
}
/* DrawImageBox(x, y, w, h, img): SexyApp's box drawing: the image is a 3x3 grid of equal parts; corners as they are, edges and middle tiled over the
 * rectangle. TODO(verify): tiled rather than stretched (the lore plate "tilable" image suggests tiling). */
static int g_DrawImageBox(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    EImg *e = n > 5 ? img_get(hidden_id(a[5], "__img")) : NULL;
    if (!gx || !e || e->state != 1) return 0;
    int x = (int)num_arg(a, n, 1, 0), y = (int)num_arg(a, n, 2, 0), w = (int)num_arg(a, n, 3, 0), h = (int)num_arg(a, n, 4, 0);
    int cw = img_w(e) / 3, ch = img_h(e) / 3;
    if (cw <= 0 || ch <= 0) return 0;
    if (w < 2 * cw) w = 2 * cw;
    if (h < 2 * ch) h = 2 * ch;
    tile_rect(gx, e, cw, ch, cw, ch, x + cw, y + ch, w - 2 * cw, h - 2 * ch);                       /* middle */
    tile_rect(gx, e, cw, 0, cw, ch, x + cw, y, w - 2 * cw, ch);                                     /* top, bottom */
    tile_rect(gx, e, cw, 2 * ch, cw, ch, x + cw, y + h - ch, w - 2 * cw, ch);
    tile_rect(gx, e, 0, ch, cw, ch, x, y + ch, cw, h - 2 * ch);                                     /* left, right */
    tile_rect(gx, e, 2 * cw, ch, cw, ch, x + w - cw, y + ch, cw, h - 2 * ch);
    draw_img(gx, e, 0, 0, cw, ch, x, y); draw_img(gx, e, 2 * cw, 0, cw, ch, x + w - cw, y);          /* corners */
    draw_img(gx, e, 0, 2 * ch, cw, ch, x, y + h - ch); draw_img(gx, e, 2 * cw, 2 * ch, cw, ch, x + w - cw, y + h - ch);
    return 0;
}
/* WriteWordWrapped(text, x, y, width, height, lineSpacing, justification [, measureOnly]) with the current font and colour. Justification: the call sites that
 * must be centred (chapter title in a 272 px box, "You have completed Book n!" over the full width) pass 0, so 0 = centred, -1 = left, 1 = right (SexyApp's
 * convention); TODO(verify) full justification (2). The first baseline is y + ascent. Numbers are formatted like tostring. Returns the height used. */
typedef struct { EGfx *gx; GState *st; const Font *f; const char *fid; Rgba col; const char *limit; } WWCtx;     /* col: the colour so far (colour codes change it); limit: draw only the text before it (the dialogs' typing, laid out as the whole) */
static void ww_run(WWCtx *c, const char *buf, int px, int y) {
    if (gx_screen(c->gx) && g_pt) {
        PTextCtx t = {g_pt, c->col, c->fid, c->f};
        font_draw(c->f, buf, px + c->st->tx, y + c->st->ty, ptext_blit, &t);
    } else {
        Canvas *cv = gfx_canvas(c->gx);
        if (!cv) return;
        TextCtx t = {cv, &c->col, c->st->mode};
        font_draw(c->f, buf, px + c->st->tx, y + c->st->ty, text_blit, &t);
    }
}
static void ww_line(WWCtx *c, const char *s, int len, int x, int y, int width, int just) {
    int w = text_width(c->f, s, len), px = just < 0 ? x : just == 0 ? x + (width - w) / 2 : x + width - w;
    if (c->limit) { if (s >= c->limit) return; if (s + len > c->limit) len = (int)(c->limit - s); }
    char buf[300]; int k = 0;
    for (int i = 0; i <= len; ) {
        Rgba nc = c->col; int cc = i < len ? color_code(s + i, &nc) : 0;
        if (i == len || cc) {                       /* the run so far, in the current colour */
            buf[k] = 0;
            if (k) { ww_run(c, buf, px, y); px += font_string_width(c->f, buf); }
            k = 0;
            if (i == len) break;
            c->col = nc; i += cc; continue;
        }
        if (k < (int)sizeof buf - 1) buf[k++] = s[i];
        i++;
    }
}
/* the wrap shared by drawing and measuring (a_GetWordWrappedHeight, via ww_layout with draw = 0): greedy at `width`, '\n' breaks, colour codes have no
 * width. Returns the number of lines. One implementation, so a box sized by GetWordWrappedHeight holds what WriteWordWrapped draws (T12: the enemy's
 * summary box). */
static int ww_layout(WWCtx *c, const char *s, int x, int y0, int width, int sp, int just, int draw) {
    const Font *f = c->f;
    int base = y0 + font_ascent(f) - font_ascent_padding(f), lines = 0, spw = font_string_width(f, " ");
    const char *p = s, *ls = s; int lw = 0, ll = 0;                /* current line: start, width so far, length */
    while (1) {
        const char *e = p; int ww;
        while (*e && *e != ' ' && *e != '\n') e++;
        ww = text_width(f, p, (int)(e - p));
        if (ll > 0 && lw + spw + ww > width) { if (draw) ww_line(c, ls, ll, x, base + lines * sp, width, just); lines++; ls = p; lw = ww; ll = (int)(e - p); }
        else { lw += (ll > 0 ? spw : 0) + ww; ll = (int)(e - ls); }
        p = e;
        if (*p == '\n') { if (draw) ww_line(c, ls, ll, x, base + lines * sp, width, just); lines++; p++; ls = p; lw = 0; ll = 0; if (!*p) break; continue; }
        if (!*p) { if (draw) ww_line(c, ls, ll, x, base + lines * sp, width, just); lines++; break; }
        p++;                                                   /* the space */
        if (ll == 0) ls = p;
    }
    return lines;
}
static int ww_count(const Font *f, const char *s, int width) { WWCtx c; memset(&c, 0, sizeof c); c.f = f; return ww_layout(&c, s, 0, 0, width, 1, -1, 0); }
/* the height wrapped text takes, as SexyApp's Graphics::WriteWordWrapped returns it (from memory of the framework, TODO(verify) against the exe's behaviour):
 * the first line's ascent (less the ascent padding), the last line's descent (height - ascent), and the line spacing between them. Not lines * spacing:
 * the creature's summary box is sized from this (+10), and with lines * spacing the last line's descenders hung ~5 px below it (the owner, 2026-11-22). */
static int ww_height(const Font *f, int lines, int sp) {
    if (lines <= 0) return 0;
    return font_ascent(f) - font_ascent_padding(f) + (font_height(f) - font_ascent(f)) + (lines - 1) * sp;
}
/* g:WriteWordWrapped(text, x, y, width, height, lineSpacing, justification [, centred]) -> the height used. justification -1 left, 0 centred, 1 right.
 * The last argument (20 call sites pass true, 31 false, 26 nothing): true where the text is meant to sit inside a box of the given height whose top is y
 * (an attack's lore plate, a banner), false where it is top-aligned (often with a "no limit" height such as 2332): read as "centre vertically in the
 * height". TODO(verify) against a native screenshot of a lore plate. (Before T12 it was read as "measure only, do not draw", which hid the attacks'
 * descriptions.) */
int eng_ww_overrun;        /* texts drawn taller than their box (logged once per text) */
static int g_WriteWordWrapped(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    char nb[64];
    const char *s = n > 1 ? (a[1].t == T_STR ? a[1].v.s->s : vm_tostr(L, a[1], nb, sizeof nb)) : NULL;
    if (!gx || !s) return 0;
    GState *st = &gx->st[gx->depth];
    EFont *f = font_get(st->font);
    if (!f) return 0;
    int x = (int)num_arg(a, n, 2, 0), y = (int)num_arg(a, n, 3, 0), width = (int)num_arg(a, n, 4, 0), height = (int)num_arg(a, n, 5, 0);
    int sp = (int)num_arg(a, n, 6, -1), just = (int)num_arg(a, n, 7, -1);
    int centre = n > 8 && a[8].t == T_BOOL && a[8].v.b;
    if (sp < 0) sp = font_line_spacing(&f->font);
    WWCtx c = {gx, st, &f->font, g_man.res[f->res].id, st->color, NULL};
    int lines = ww_layout(&c, s, x, y, width, sp, just, 0);
    int th = ww_height(&f->font, lines, sp);
    if (centre) y += (height - th) / 2;
    c.col = st->color;
    ww_layout(&c, s, x, y, width, sp, just, 1);
    if (!centre && height > 0 && th > height + 10) {      /* the box is drawn 10 px taller than the height it is given (PAMBasedEnemy:DrawLore) */
        static unsigned long seen[64]; static int ns;
        unsigned long hsh = 5381; for (const char *q = s; *q; q++) hsh = hsh * 33 + (unsigned char)*q;
        int known = 0; for (int i = 0; i < ns; i++) if (seen[i] == hsh) known = 1;
        if (!known) { if (ns < 64) seen[ns++] = hsh; eng_ww_overrun++;
            eng_log("text overruns its box: %d lines, %d px in a box of %d px (width %d, at %d,%d)", lines, th, height, width, x, y); }
    }
    return vm_ret(L, vnum(th));
}
/* sexy.GetOffsetRectFromImage(image) -> x, y, w, h: the bounding box of the image's visible pixels (Book:LoadChapterSelScreenResources gives a chapter its
 * map hit area from IMAGE_Bn_ICONMASKm). Visible = alpha > 0 and not black (a mask is white where it counts). TODO(verify): the original's rule. */
static int s_GetOffsetRectFromImage(VM *Lx, Value *a, int n) {
    (void)Lx;
    EImg *e = self_img(a, n);
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
    if (e && e->is_canvas) canvas_materialize(&e->cv);
    if (e && e->state == 1)
        for (int y = 0; y < e->img.h; y++)
            for (int x = 0; x < e->img.w; x++) {
                const unsigned char *p = e->img.rgba + ((size_t)y * (size_t)e->img.w + (size_t)x) * 4;
                if (p[3] > 0 && (p[0] | p[1] | p[2])) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
            }
    if (x1 < 0) { x0 = y0 = 0; x1 = y1 = -1; }
    L->rbuf[0] = vnum(x0); L->rbuf[1] = vnum(y0); L->rbuf[2] = vnum(x1 - x0 + 1); L->rbuf[3] = vnum(y1 - y0 + 1);
    return 4;
}
/* ---- overlay callbacks (T5) ----
 * gBoard:AddOverlayCallback("obj:Method") / RemoveOverlayCallback(same): the C++ Board drew the registered callbacks over the battle, in the order added
 * (TODO(verify) the order and duplicates; a second Add of the same name is ignored here). The battle registers gBattleEngine:DrawOverlay during the attack and
 * the end-of-chapter overlays; before T5 our draw called DrawOverlay every frame. */
static int c_AddOverlayCallback(VM *Lx, Value *a, int n) {
    (void)Lx; const char *cb = str_arg(a, n, 1);
    if (!cb) return 0;
    for (int i = 0; i < g_novl; i++) if (!strcmp(g_ovl[i], cb)) return 0;
    if (g_novl < OVL_MAX) snprintf(g_ovl[g_novl++], sizeof g_ovl[0], "%s", cb); else eng_log("overlay callbacks: more than %d, %s dropped", OVL_MAX, cb);
    return 0;
}
static int c_HasOverlays(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(g_novl > 0)); }
static int c_RemoveOverlayCallback(VM *Lx, Value *a, int n) {
    (void)Lx; const char *cb = str_arg(a, n, 1);
    for (int i = 0; cb && i < g_novl; i++)
        if (!strcmp(g_ovl[i], cb)) { memmove(g_ovl[i], g_ovl[i + 1], sizeof g_ovl[0] * (size_t)(g_novl - i - 1)); g_novl--; break; }
    return 0;
}
/* calls "obj:Method" (method on a global) or "obj.Function" (a function in a global table) with the given arguments */
/* "a.b.c" (a function) or "a.b:m" (a method on a.b, called with it as self): the callback names the scripts hand the C++. The path is walked with idx_get
 * (metatables apply). Before 2026-11-22 only "a:m" and "a.f" worked: Book1's "gBookManager.mSelectedBook:CueCassCutscenePart2" (the Book 1 ending) called
 * nothing. A name that resolves to no function is logged once per name. */
static void call_named(const char *name, Value *args, int nargs) {
    char buf[128]; snprintf(buf, sizeof buf, "%s", name);
    char *colon = strrchr(buf, ':'), *method = NULL;
    if (colon) { *colon = 0; method = colon + 1; }
    Value cur = NILV; int first = 1;
    for (char *tok = strtok(buf, "."); tok; tok = strtok(NULL, ".")) { cur = first ? global_v(tok) : idx_get(cur, tok); first = 0; }
    if (method) {
        Value f = idx_get(cur, method);
        if (cur.t == T_TABLE && (f.t == T_LFUNC || f.t == T_CFUNC)) {
            Value av[9]; int k = nargs > 8 ? 8 : nargs;
            av[0] = cur; for (int i = 0; i < k; i++) av[1 + i] = args[i];
            call_fn(name, f, av, k + 1, NULL);
            return;
        }
    } else if (cur.t == T_LFUNC || cur.t == T_CFUNC) { call_fn(name, cur, args, nargs, NULL); return; }
    static char warned[8][64]; static int nw;
    for (int i = 0; i < nw; i++) if (!strcmp(warned[i], name)) return;
    if (nw < 8) snprintf(warned[nw++], sizeof warned[0], "%s", name);
    eng_log("callback %s: not a function, nothing called", name);
}
static void overlays_draw(Value g) {
    char copy[OVL_MAX][64]; int k = g_novl;      /* a callback may add or remove callbacks */
    memcpy(copy, g_ovl, sizeof copy);
    for (int i = 0; i < k; i++) { call_named(copy[i], &g, 1); g_gfx[hidden_id(g, "__gfx")].depth = 0; }
}

/* ---- the curtain transition (T4; the curtain itself: curtain.c) ----
 * gCApp:DoCurtainTransition(close, "obj:Method", ms): the C++ App closed the curtain over the screen, called the callback once it was closed (the callback
 * swaps screens: BattleEngine:CurtainCallbackRTCS calls ReturnToChapterSelect) and opened it again on DoCurtainTransition(false, ...). While it moves or stays
 * closed, DoingCurtainTransition() is true (Board:MouseDrag ignores input then). The third argument (999999 at every call site) is not used. */
static int a_DoCurtainTransition(VM *Lx, Value *a, int n) {   /* (self, close, callback, ms) */
    (void)Lx;
    int close = n > 1 && a[1].t != T_NIL && !(a[1].t == T_BOOL && !a[1].v.b);
    const char *cb = str_arg(a, n, 2);
    if (!close && g_quitting) { eng_log("curtain: stays closed (quitting to the main menu)"); return 0; }
    if (!close && g_battle_over) {
        snprintf(g_curtain_open_cb, sizeof g_curtain_open_cb, "%s", cb ? cb : "");     /* T43: the mini-game's "MiniGame.DoConvPanel": run when the map opens it */
        eng_log("curtain: stays closed (the battle is over: %s)%s%s", g_battle_over == 1 ? "the chapter restarts" : "the map comes up first", g_curtain_open_cb[0] ? "; when it opens: " : "", g_curtain_open_cb);
        return 0;
    }
    snprintf(g_curtain_cb, sizeof g_curtain_cb, "%s", close && cb ? cb : "");
    if (close) curtain_close(); else curtain_open();
    eng_log("curtain: %s%s%s", close ? "closing" : "opening", g_curtain_cb[0] ? ", then " : "", g_curtain_cb);
    return 0;
}
static int a_DoingCurtainTransition(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(curtain_state() != CURTAIN_OPEN)); }
/* gCApp:ReturnToChapterSelect(lexWon, fromOptions, dontPlayMusic, returningFromMM): the C++ swapped the battle screen for the map (BookManager's widget) and
 * called gBookManager:ReturnToChapterSelect with the same arguments. Both a win and a loss go to the map (map_enter, once the curtain is closed). A win
 * (the owner, 2026-11-21): the map, the hall of treasure, the next chapter (TASKS.md T10). A loss (the owner, 2026-11-25, replacing the restart of
 * 2026-11-20): the map with the lost chapter still the one to pick (the script's ChapterCompleted(lex_won = false) leaves it open), then the hall. */
static int g_rtcs_n;
/* the board carries from a won chapter into the next (the owner, 2026-11-26): letters and gems, not ailments (smashed, locked, poison, fire). Kept outside
 * battle_reset: the next chapter is a new engine (eng_restart). A loss clears it (the chapter is replayed with a fresh board). */
static void board_carry_save(int won) {
    g_carry_state = 0;
    if (!won) return;
    char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
    int ng = 0;
    for (int i = 0; i < GRID_N * GRID_N; i++) {
        char c = (char)toupper((unsigned char)bd[i]);
        g_carry_letters[i] = c >= 'A' && c <= 'Z' ? c : 0;
        g_carry_gem[i] = g_grid[i].t == T_TABLE ? tile_gem(i) : NULL;
        if (g_carry_gem[i]) ng++;
    }
    g_carry_letters[GRID_N * GRID_N] = 0;
    g_carry_state = 1;
    eng_log("board carry: saved for the next chapter (%d gem(s))", ng);
}
static void board_carry_gems(void) {
    if (g_carry_state != 2) return;
    g_carry_state = 0;
    int ng = 0;
    for (int i = 0; i < GRID_N * GRID_N; i++) {
        if (!g_carry_gem[i] || g_grid[i].t != T_TABLE || tile_gem(i)) continue;
        Value c = global_v(g_carry_gem[i]);
        if (c.t != T_TABLE) continue;
        if (call_m(tile_lua(i), "AddAttribute", &c, 1, NULL) >= 0) ng++;
    }
    eng_log("board carry: %d gem(s) from the last chapter put back", ng);
}
static void map_reenter(Value *args, int nargs);
static int a_ReturnToChapterSelect(VM *Lx, Value *a, int n) {
    (void)Lx;
    int won = n > 1 && a[1].t != T_NIL && !(a[1].t == T_BOOL && !a[1].v.b);
    if (g_map) {         /* T25: already on the map (BookManager:NextBookCutsceneDone after a book's end: the new book's map behind the closed curtain) */
        map_reenter(n > 1 ? a + 1 : NULL, n > 1 ? (n - 1 > 4 ? 4 : n - 1) : 0);
        return 0;
    }
    board_carry_save(won);
    g_battle_over = 2;      /* a loss too: the map with the chapter still selected, Continue, the hall (the owner, 2026-11-25) */
    g_rtcs_n = 0;
    Table *keep = vm_newtable(); table_sets(L, L->registry, "eng_rtcs", vtab(keep));     /* the arguments, rooted until map_enter */
    for (int i = 1; i < n && i <= 4; i++) table_set(L, keep, vnum(g_rtcs_n++), a[i]);
    eng_log("battle over: ReturnToChapterSelect(%s): %s", won ? "Lex won" : "Lex lost", "the map comes up behind the curtain");
    return 0;
}

/* ---- the map between chapters (T10). BookManager + Book (scripts) draw the map and run the chapter choice; the C++ BookManager widget gave them the
 * Back / Continue / Options buttons (ButtonId_*: SetButtonState(id, visible, enabled), Get/PositionButton), the slide states (State_*) and the switch
 * to the next chapter (gCApp:DoCSToGameTransition) or to the hall of treasure (mCObj:DoTreasureTransition). The constants' values follow the exe's
 * string order (TODO(verify); only their distinctness matters to the scripts). ---- */
enum { MB_BACK, MB_CONTINUE, MB_OPTIONS, MB_N };
typedef struct { double x, y; int vis, en; } MapBtn;
static MapBtn g_mb[MB_N];
static int g_map;            /* 0: no map; 1: the map is up; 2: going to the next chapter (the curtain closes, then the host restarts the engine) */
static int g_chapter = 1;    /* the chapter eng_battle_start plays; survives eng_shutdown (battle_reset leaves it) */
int eng_battle_chapter(void) { return g_chapter; }
/* T15: debug start (the PC driver's --start, the Vita's debug_start.txt): the next eng_battle_start plays this chapter from this enemy (1-based), once.
 * It uses the scripts' own resume: the profile's CurrentStage with InGame = true (Book:LoadChapterResources skips the enemies before it, as for the
 * original's saved game). 0 = off. */
int eng_debug_chapter, eng_debug_stage, eng_debug_book, eng_debug_prior_done;
int eng_battle_map(void) { return g_map; }
static const char *const g_mb_img[MB_N] = {"IMAGE_UI_BOOK_BACK_BUTTON", "IMAGE_UI_BOOK_ENTER_BUTTON", "IMAGE_UI_BOOK_OPTIONS_BUTTON"};
static const Image *mb_image(int id, int *cols) { int c = 1; const Image *im = eng_image(g_mb_img[id], &c, NULL); if (cols) *cols = c < 1 ? 1 : c; return im; }
static int mb_w(int id) { int c; const Image *im = mb_image(id, &c); return im ? im->w / c : 100; }
static int mb_h(int id) { const Image *im = mb_image(id, NULL); return im ? im->h : 32; }
static void mb_init(void) {
    /* rest positions. Back and Options: the slots the map's frame art has for them, found with build/findpos on our map frame drawn without the buttons
     * (T10: cel 0 matched at (36,489), 94% of pixels within 12 levels, and (662,489), 92%). Continue: centred, TODO(verify) its x against a screenshot of
     * the original; the scripts move its y themselves (it slides in from 80 px lower). */
    memset(g_mb, 0, sizeof g_mb);
    g_mb[MB_BACK].x = 36; g_mb[MB_BACK].y = 489;
    g_mb[MB_OPTIONS].x = 662; g_mb[MB_OPTIONS].y = 489;
    g_mb[MB_CONTINUE].x = 400 - mb_w(MB_CONTINUE) / 2; g_mb[MB_CONTINUE].y = 600 - mb_h(MB_CONTINUE) - 4;
}
static int mb_id(Value *a, int n) { int id = n > 1 && a[1].t == T_NUM ? (int)a[1].v.n : -1; return id >= 0 && id < MB_N ? id : -1; }
static int c_SetButtonState(VM *Lx, Value *a, int n) {    /* (id, visible, enabled) */
    (void)Lx; int id = mb_id(a, n); if (id < 0) return 0;
    g_mb[id].vis = n > 2 && a[2].t == T_BOOL && a[2].v.b; g_mb[id].en = n > 3 && a[3].t == T_BOOL && a[3].v.b;
    return 0;
}
static int c_GetButtonX(VM *Lx, Value *a, int n) { (void)Lx; int id = mb_id(a, n); return vm_ret(L, vnum(id < 0 ? 0 : g_mb[id].x)); }
static int c_GetButtonY(VM *Lx, Value *a, int n) { (void)Lx; int id = mb_id(a, n); return vm_ret(L, vnum(id < 0 ? 0 : g_mb[id].y)); }
static int c_GetButtonW(VM *Lx, Value *a, int n) { (void)Lx; int id = mb_id(a, n); return vm_ret(L, vnum(id < 0 ? 0 : mb_w(id))); }
static int c_GetButtonH(VM *Lx, Value *a, int n) { (void)Lx; int id = mb_id(a, n); return vm_ret(L, vnum(id < 0 ? 0 : mb_h(id))); }
static int c_PositionButton(VM *Lx, Value *a, int n) {    /* (id, x or nil, y or nil); other ids are the mini-game arrows' buttons (not built) */
    (void)Lx; int id = mb_id(a, n); if (id < 0) return 0;
    if (n > 2 && a[2].t == T_NUM) g_mb[id].x = a[2].v.n;
    if (n > 3 && a[3].t == T_NUM) g_mb[id].y = a[3].v.n;
    return 0;
}
static int c_DisableContinueButton(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; g_mb[MB_CONTINUE].en = 0; return 0; }
/* ---- the hall of treasure (T10 step 3): the TreasureScreen widget (C++, script TreasureScreen.lua). The map slid out because the profile has more than 3
 * treasures (BookManager:SetupChapter) and its widget called DoTreasureTransition: the TreasureScreen comes up (Setup once, SlideIn), the player picks the
 * treasures to take (the script's mouse handling: a click on a treasure), Continue calls gTreasureScreen:ContinueButtonPressed (an exe string: the chosen
 * treasures go to the profile, the chapter is set up) and the screen slides out; at its end the widget calls DoChapterTransition: the chapter starts as
 * from the map. It shares the map's buttons (Back/Continue/Options: the same ButtonId values and the same art, TODO(verify)). g_map = 3 while it shows. */
static int map_continue(void);
static int g_hall_sel = -1;            /* the pad's treasure in the hall (-1: none yet) */
static int c_DoTreasureTransition(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    if (global_v("gTreasureScreen").t != T_TABLE) {
        Value co = new_cobj("TreasureScreen");
        table_sets(L, L->registry, "eng_ts_c", co);
        if (create_linked("TreasureScreen", co) < 0) { eng_log("hall: TreasureScreen FAILED"); return 0; }
        set_global_from_linked("gTreasureScreen", co);
        Value ts = global_v("gTreasureScreen");
        Value cls = ts.t == T_TABLE && ts.v.h->meta ? table_gets(ts.v.h->meta, "__index") : NILV;
        Table *t = cls.t == T_TABLE ? cls.v.h : ts.t == T_TABLE ? ts.v.h : NULL;
        static const char *const bk[] = {"ButtonId_Back", "ButtonId_Continue", "ButtonId_Options", NULL}, *const st[] = {"State_Normal", "State_SlidingIn", "State_SlidingOut", NULL};
        for (int i = 0; t && bk[i]; i++) table_sets(L, t, bk[i], vnum(i));
        for (int i = 0; t && st[i]; i++) table_sets(L, t, st[i], vnum(i));
        call_global_m("gTreasureScreen", "Setup", NULL, 0, NULL);
    }
    mb_init();
    g_map = 3; g_hall_sel = -1;
    call_global_m("gTreasureScreen", "SlideIn", NULL, 0, NULL);
    eng_log("hall: the hall of treasure (gTreasureScreen:SlideIn)");
    return 0;
}
static int c_DoChapterTransition(VM *Lx, Value *a, int n);
static int a_DoCSToGameTransition(VM *Lx, Value *a, int n) {   /* the map's chapter is chosen: the curtain closes, then the chapter starts (the host: eng_restart) */
    (void)Lx; (void)a; (void)n;
    Value bm = global_v("gBookManager"), ch = NILV;
    if (bm.t == T_TABLE) call_m(bm, "GetSelectedChapter", NULL, 0, &ch);
    Value num = ch.t == T_TABLE ? idx_get(ch, "mChapterNumber") : NILV, mg = ch.t == T_TABLE ? idx_get(ch, "mIsMiniGame") : NILV;
    if (num.t == T_NUM) { g_chapter = (int)num.v.n; g_minigame = mg.t == T_BOOL && mg.v.b; }
    g_map = 2;
    curtain_close();
    Value cls = g_minigame ? idx_get(ch, "mMiniGameClass") : NILV;     /* mini-games share Book.mChapters (numbered from 100) */
    if (g_minigame) eng_log("map: DoCSToGameTransition: mini-game %d (%s), the curtain closes", g_chapter, cls.t == T_STR ? cls.v.s->s : "?");
    else eng_log("map: DoCSToGameTransition: chapter %d, the curtain closes", g_chapter);
    return 0;
}
static int g_tm_ts;                    /* T44: the hall is up for an Arena checkpoint (DoTimedModeTSTransition); 2 once the battle took the board back */
/* T44: TimedMode.CheckpointDialogDone -> gCApp:DoTimedModeTSTransition: the hall of treasure over the Arena (pick the treasures for the next five bosses).
 * Its Continue (TreasureScreen:ContinueButtonPressed) takes the timed branch while gBoard exists: BattleEngine:ContinueFromTimedModeCheckpoint, which calls
 * gCApp:EnableBoardForTMCheckpointContinuation: the battle takes the screen back. TODO(verify) the original's transition (curtain or slide). */
static int a_DoTimedModeTSTransition(VM *Lx, Value *a, int n) {
    g_tm_ts = 1;
    eng_log("arena: checkpoint: the hall of treasure (DoTimedModeTSTransition)");
    return c_DoTreasureTransition(Lx, a, n);
}
static int a_EnableBoardForTMCheckpointContinuation(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    g_map = 0; g_tm_ts = 2; ticksched_reset(&g_ts);
    eng_log("arena: checkpoint over: the battle goes on (EnableBoardForTMCheckpointContinuation)");
    return 0;
}
static int c_DoChapterTransition(VM *Lx, Value *a, int n) {    /* the hall slid out: the chapter starts, as from the map */
    if (g_tm_ts) { g_tm_ts = 0; eng_log("hall: DoChapterTransition after an Arena checkpoint: ignored (the battle already goes on)"); if (g_map == 3) g_map = 0; return 0; }
    eng_log("hall: DoChapterTransition");
    return a_DoCSToGameTransition(Lx, a, n);
}
static void minigame_leave(void);
static void map_enter(void) {
    Value args[4]; int n = g_rtcs_n;
    if (g_mg_on) minigame_leave();          /* T43: the mini-game's Cleanup asked for the map: its tiles go, the map takes the frame */
    Value keep = table_gets(L->registry, "eng_rtcs");
    for (int i = 0; i < n; i++) args[i] = keep.t == T_TABLE ? table_get(keep.v.h, vnum(i)) : NILV;
    mb_init();
    g_map = 1;
    ticksched_reset(&g_ts);
    /* T29: the C++ Board widget was gone once the map was up: TreasureScreen:ContinueButtonPressed takes its timed-mode branch (BattleEngine:
     * ContinueFromTimedModeCheckpoint) while gBoard exists. The C object stays rooted in the registry (eng_board_c); the next chapter starts a fresh engine. */
    table_sets(L, L->globals, "gBoard", NILV);
    Value out = NILV;
    if (call_global_m("gBookManager", "ReturnToChapterSelect", args, n, &out) < 0) eng_log("map: gBookManager:ReturnToChapterSelect FAILED");
    eng_log("map: up (gBookManager:ReturnToChapterSelect: %g chapter(s) open), the curtain opens", out.t == T_NUM ? out.v.n : -1.0);
    if (g_curtain_open_cb[0]) {        /* T43: e.g. Moxie's "Thanks for stopping by" after a mini-game (MiniGame.DoConvPanel) */
        char cb[64]; snprintf(cb, sizeof cb, "%s", g_curtain_open_cb); g_curtain_open_cb[0] = 0;
        eng_log("map: the curtain's callback %s", cb); call_named(cb, NULL, 0);
    }
    {   /* T25: the book's final chapter won: BookManager:ChapterCompleted moved the profile's CurrentBook on, and the C++ ran gBookManager:DoEndOfBookSequence
         * (an exe string; no script calls it): the stats scene over the map (DrawEndBookScene), then on a click the next book (NextBookCutsceneDone).
         * TODO(verify) the exact moment (here: as the map comes up). */
        Value get = idx_get(global_v("profile"), "Get"), key = vstr(vm_cstr("CurrentBook")), cb = NILV;
        if (get.t == T_LFUNC || get.t == T_CFUNC) call_fn("profile.Get", get, &key, 1, &cb);
        Value bn = idx_get(idx_get(global_v("gBookManager"), "mSelectedBook"), "mBookNum");
        if (cb.t == T_NUM && bn.t == T_NUM && cb.v.n > bn.v.n) {
            eng_log("map: book %g is complete (CurrentBook %g): gBookManager:DoEndOfBookSequence", bn.v.n, cb.v.n);
            call_global_m("gBookManager", "DoEndOfBookSequence", NULL, 0, NULL);
        }
    }
    eng_profile_write();         /* T8: the chapter's result */
    curtain_open();
}
static void map_reenter(Value *args, int nargs) {
    mb_init();
    Value out = NILV;
    if (call_global_m("gBookManager", "ReturnToChapterSelect", args, nargs, &out) < 0) eng_log("map: gBookManager:ReturnToChapterSelect FAILED");
    Value bn = idx_get(idx_get(global_v("gBookManager"), "mSelectedBook"), "mBookNum");
    eng_log("map: book %g's map (%g chapter(s) open), the curtain opens", bn.t == T_NUM ? bn.v.n : -1.0, out.t == T_NUM ? out.v.n : -1.0);
    if (bn.t == T_NUM) g_book = (int)bn.v.n;
    eng_profile_write();
    curtain_open();
}
/* the chapters a click could choose (Book:MouseUp's test): not completed, not a mini-game, and chapter 1 or all its previous chapters completed */
static int map_open_chapters(int *nums, int max) {
    Value book = idx_get(global_v("gBookManager"), "mSelectedBook");
    Value chs = book.t == T_TABLE ? idx_get(book, "mChapters") : NILV, done = book.t == T_TABLE ? idx_get(book, "mCompletedChapters") : NILV;
    Value tv = idx_get(global_v("common"), "TableValsInTable");
    int k = 0;
    if (chs.t != T_TABLE) return 0;
    for (int i = 0; i < table_len(chs.v.h) && k < max; i++) {
        Value c = table_get(chs.v.h, vnum(i));
        if (c.t != T_TABLE) continue;
        Value comp = idx_get(c, "mCompleted"), mg = idx_get(c, "mIsMiniGame"), num = idx_get(c, "mChapterNumber");
        if ((comp.t == T_BOOL && comp.v.b) || (mg.t == T_BOOL && mg.v.b) || num.t != T_NUM) continue;
        int open = (int)num.v.n == 1;
        if (!open && (tv.t == T_LFUNC || tv.t == T_CFUNC)) {
            Value args[2] = {done, idx_get(c, "mPreviousChapters")}, r = NILV;
            call_fn("common.TableValsInTable", tv, args, 2, &r);
            open = r.t != T_NIL && !(r.t == T_BOOL && !r.v.b);
        }
        if (open) nums[k++] = (int)num.v.n;
    }
    return k;
}
/* T43: the pad's choices on the map: the open chapters, then the enabled mini-games as -number (Book:MouseUp lets a click pick a mini-game when
 * mMiniGameEnabled, and SelectChapter takes is_minigame) */
static int map_open_choices(int *nums, int max) {
    int k = map_open_chapters(nums, max);
    Value book = idx_get(global_v("gBookManager"), "mSelectedBook");
    Value chs = book.t == T_TABLE ? idx_get(book, "mChapters") : NILV;
    for (int i = 0; chs.t == T_TABLE && i < table_len(chs.v.h) && k < max; i++) {
        Value c = table_get(chs.v.h, vnum(i));
        Value mg = idx_get(c, "mIsMiniGame"), en = idx_get(c, "mMiniGameEnabled"), num = idx_get(c, "mChapterNumber");
        if (mg.t == T_BOOL && mg.v.b && en.t == T_BOOL && en.v.b && num.t == T_NUM) nums[k++] = -(int)num.v.n;
    }
    return k;
}
/* the chapter (or mini-game: mChapterNumber 100 + n, mIsMiniGame) with this number and kind */
static Value book_chapter(int num, int minigame) {
    Value book = idx_get(global_v("gBookManager"), "mSelectedBook");
    Value chs = book.t == T_TABLE ? idx_get(book, "mChapters") : NILV;
    for (int i = 0; chs.t == T_TABLE && i < table_len(chs.v.h); i++) {
        Value c = table_get(chs.v.h, vnum(i)), mg = idx_get(c, "mIsMiniGame"), n = idx_get(c, "mChapterNumber");
        if (n.t == T_NUM && (int)n.v.n == num && ((mg.t == T_BOOL && mg.v.b) != 0) == (minigame != 0)) return c;
    }
    return NILV;
}
static int map_update(double dt) {
    int run = ticksched_advance(&g_ts, dt, 3);       /* BATTLE_MAX_TICKS (defined below) */
    if (g_map == 3) { for (int i = 0; i < run && g_map == 3; i++) call_global_m("gTreasureScreen", "Update", NULL, 0, NULL); return run; }
    for (int i = 0; i < run && g_map == 1; i++) call_global_m("gBookManager", "Update", NULL, 0, NULL);
    Value fr = vnum(run);
    if (g_map == 1) call_global_m("gBookManager", "UpdateF", &fr, 1, NULL);
    return run;
}
static void map_draw(Painter *pt, Value g) {
    Value args[3] = {g, vnum(0), vnum(0)};
    if (g_map == 3) call_global_m("gTreasureScreen", "Draw", args, 3, NULL);
    else call_global_m("gBookManager", "Draw", args, 3, NULL);
    for (int id = 0; id < MB_N; id++) {
        if (!g_mb[id].vis) continue;
        int cols; const Image *im = mb_image(id, &cols);
        if (!im) continue;
        int w = im->w / cols, cel = g_mb[id].en ? 0 : cols - 1;    /* the last cel is the disabled look, TODO(verify) */
        pt->blit(pt, g_mb_img[id], im, cel * w, 0, w, im->h, (int)g_mb[id].x, (int)g_mb[id].y, NULL);
    }
    overlays_draw(g);        /* T25: the widget's overlay callbacks over the map (the end-of-book scene: gBookManager:DrawEndBookScene) */
    /* not gTreasureScreen:DrawOverlay: it is a black fill at alpha 160 over everything, the dimming under a dialog over the hall (the Vita frames were dark) */
}
static int map_continue(void) {
    Value bm = global_v("gBookManager"), ok = NILV;
    if (!g_mb[MB_CONTINUE].vis || !g_mb[MB_CONTINUE].en) { eng_log("map: Continue is not enabled"); return 0; }
    if (bm.t == T_TABLE && g_map != 3) call_m(bm, "CanClickContinue", NULL, 0, &ok);
    if (ok.t == T_BOOL && !ok.v.b) { eng_log("map: Continue: not now (CanClickContinue false)"); return 0; }
    if (g_map == 3) {          /* the hall: the chosen treasures, then the screen slides out (its end calls DoChapterTransition) */
        eng_log("hall: Continue");
        call_global_m("gTreasureScreen", "ContinueButtonPressed", NULL, 0, NULL);
        call_global_m("gTreasureScreen", "SlideOut", NULL, 0, NULL);
        return 1;
    }
    eng_log("map: Continue");
    call_global_m("gBookManager", "ContinueButtonPressed", NULL, 0, NULL);
    return 1;
}
static void hall_mouse(int x, int y, int button, int down) {
    if (curtain_state() != CURTAIN_OPEN) return;
    if (button == 1 && !down)
        for (int id = 0; id < MB_N; id++)
            if (g_mb[id].vis && x >= g_mb[id].x && x < g_mb[id].x + mb_w(id) && y >= g_mb[id].y && y < g_mb[id].y + mb_h(id)) {
                if (id == MB_CONTINUE) map_continue(); else if (id == MB_OPTIONS) eng_options_open("the hall"); else eng_log("hall: Back is not built yet");
                return;
            }
    /* SexyApp's button numbers: 0 left, 1 right (TreasureScreen:MouseDown drops every pick on button 1); ours: 1 left, 3 right */
    if (down) { Value args[4] = {vnum(x), vnum(y), vnum(button == 1 ? 0 : 1), vnum(1)}; call_global_m("gTreasureScreen", "MouseDown", args, 4, NULL); }
}
/* the pad in the hall (ours; the original had a mouse): the D-pad steps through the treasures (the script's MouseMove shows the one under it), Cross picks or
 * drops it (a click on it), Square is Continue (lit once 3 are picked) */
static int hall_treasure_xy(int i, int *x, int *y) {
    Value ts = idx_get(global_v("gTreasureScreen"), "mTreasures");
    Value t = ts.t == T_TABLE ? table_get(ts.v.h, vnum(i)) : NILV;
    Value hx = idx_get(t, "mHX"), hy = idx_get(t, "mHY");
    if (hx.t != T_NUM || hy.t != T_NUM) return 0;
    int cols = 1; const Image *hl = eng_image("IMAGE_TREASURE_HILIGHT", &cols, NULL);
    *x = (int)hx.v.n + (hl ? hl->w / (cols < 1 ? 1 : cols) / 2 : 30); *y = (int)hy.v.n + (hl ? hl->h / 2 : 40);
    return 1;
}
static void hall_key(int key) {
    Value ts = idx_get(global_v("gTreasureScreen"), "mTreasures");
    int n = ts.t == T_TABLE ? table_len(ts.v.h) : 0, x, y;
    if (key == GFX_KEY_SQUARE || key == GFX_KEY_ENTER) { map_continue(); return; }
    if (n == 0) return;
    if (key == GFX_KEY_LEFT || key == GFX_KEY_UP || key == GFX_KEY_RIGHT || key == GFX_KEY_DOWN) {
        int d = key == GFX_KEY_LEFT || key == GFX_KEY_UP ? -1 : 1;
        g_hall_sel = g_hall_sel < 0 ? 0 : (g_hall_sel + d + n) % n;
        if (hall_treasure_xy(g_hall_sel, &x, &y)) { Value args[2] = {vnum(x), vnum(y)}; g_mx = x; g_my = y; call_global_m("gTreasureScreen", "MouseMove", args, 2, NULL); }
        eng_log("hall: treasure %d of %d under the pad", g_hall_sel + 1, n);
    } else if ((key == GFX_KEY_CROSS || key == GFX_KEY_SPACE) && g_hall_sel >= 0 && hall_treasure_xy(g_hall_sel, &x, &y)) {
        Value args[4] = {vnum(x), vnum(y), vnum(0), vnum(1)};    /* a left click (SexyApp: 0) */
        call_global_m("gTreasureScreen", "MouseDown", args, 4, NULL);
        eng_log("hall: Cross on treasure %d", g_hall_sel + 1);
    }
}
static void map_mouse(int x, int y, int button, int down) {
    if (g_map == 3) { hall_mouse(x, y, button, down); return; }
    if (g_map != 1 || curtain_state() != CURTAIN_OPEN) return;
    if (button == 1 && !down) {
        for (int id = 0; id < MB_N; id++)
            if (g_mb[id].vis && x >= g_mb[id].x && x < g_mb[id].x + mb_w(id) && y >= g_mb[id].y && y < g_mb[id].y + mb_h(id)) {
                if (id == MB_CONTINUE) map_continue();
                else if (id == MB_BACK) quit_to_main_menu("map: Back");   /* T40: the owner: the map's Back went to the main menu */
                else eng_options_open("the map");
                return;
            }
        Value args[4] = {vnum(x), vnum(y), vnum(button), vnum(1)};
        call_global_m("gBookManager", "MouseUp", args, 4, NULL);
    }
}
static void hall_key(int key);
static void map_key(int key) {
    if (key == GFX_KEY_TRIANGLE && (g_map == 1 || g_map == 3) && curtain_state() == CURTAIN_OPEN) { eng_options_open(g_map == 3 ? "the hall" : "the map"); return; }   /* ours */
    if (g_map == 3) { if (curtain_state() == CURTAIN_OPEN) hall_key(key); return; }
    if (g_map != 1 || curtain_state() != CURTAIN_OPEN) return;
    if (key == GFX_KEY_CIRCLE) { quit_to_main_menu("map: Back (Circle)"); return; }   /* T40, ours on the pad */
    if (key == GFX_KEY_LEFT || key == GFX_KEY_RIGHT) {      /* the pad: step through the open chapters */
        int nums[32], k = map_open_choices(nums, 32);
        if (k == 0) return;
        Value ch = NILV, cur = NILV, curmg = NILV; call_global_m("gBookManager", "GetSelectedChapter", NULL, 0, &ch);
        if (ch.t == T_TABLE) { cur = idx_get(ch, "mChapterNumber"); curmg = idx_get(ch, "mIsMiniGame"); }
        int curv = cur.t == T_NUM ? ((curmg.t == T_BOOL && curmg.v.b) ? -(int)cur.v.n : (int)cur.v.n) : 0;
        int at = -1; for (int i = 0; i < k; i++) if (cur.t == T_NUM && nums[i] == curv) at = i;
        at = at < 0 ? 0 : (at + (key == GFX_KEY_RIGHT ? 1 : k - 1)) % k;
        int num = nums[at] < 0 ? -nums[at] : nums[at];
        Value book = idx_get(global_v("gBookManager"), "mSelectedBook"), chs = idx_get(book, "mChapters");
        if (chs.t != T_TABLE) return;
        /* only the selection (a click on a node, Book:ClickedChapter, also warps Lex there at once; on the pad Cross = Continue does that). SelectChapter
         * never clears the previous chapter's mSelected (Book:SetupChapter does, after it): without this, Continue still saw the old one (T43). */
        for (int i = 0; i < table_len(chs.v.h); i++) { Value c = table_get(chs.v.h, vnum(i)); if (c.t == T_TABLE) table_sets(L, c.v.h, "mSelected", vbool(0)); }
        Value args[3] = {vnum(num), vbool(nums[at] < 0), vbool(1)};
        call_global_m("gBookManager", "SelectChapter", args, 3, NULL);
        eng_log("map: %s %d selected", nums[at] < 0 ? "mini-game" : "chapter", num);
    } else if (key == GFX_KEY_CROSS || key == GFX_KEY_ENTER || key == GFX_KEY_SPACE) {
        Value eb = idx_get(global_v("gBookManager"), "mDoingEndBookScene");
        if (eb.t == T_BOOL && eb.v.b) {      /* T25: the end-of-book scene waits for a click anywhere (BookManager:MouseUp); the pad has none */
            Value args[4] = {vnum(400), vnum(300), vnum(1), vnum(1)};
            call_global_m("gBookManager", "MouseUp", args, 4, NULL);
            return;
        }
        map_continue();
    }
}
static void battle_curtain_tick(double dt) {
    curtain_tick(dt);
    if (curtain_state() == CURTAIN_CLOSED && g_curtain_cb[0]) {     /* "obj:Method" or "obj.Function" on a global, once */
        char obj[64]; snprintf(obj, sizeof obj, "%s", g_curtain_cb);
        g_curtain_cb[0] = 0;
        call_named(obj, NULL, 0);
    }
    if (g_battle_over == 2 && !g_map && curtain_state() == CURTAIN_CLOSED) map_enter();
}
int eng_battle_restart_wanted(void) { return (g_battle_over == 1 || g_map == 2) && curtain_state() == CURTAIN_CLOSED; }
int eng_battle_over(void) { return g_battle_over; }

/* add methods to an existing class (called at the end of register_all) */
static void add_methods(const char *cls, const Reg *r) {
    Value m = table_gets(reg(cls), "__methods");
    for (; r->name; r++) table_sets(L, m.v.h, r->name, vcf(r->fn));
}
/* gCApp:BreakupString(text) -> {{mStr, mRed}, ...} (0-based): the text split at its '#' marks, the parts between a pair of marks red (treasure lore and
 * the altar's description; common.DrawHilitedTextWrapped draws them with colour codes). Evidence: the only callers feed it lore strings, which carry
 * '#' in pairs (120 in 40 strings), and use the result only through DrawHilitedTextWrapped's mStr / mRed. TODO(verify) empty parts. */
static int a_BreakupString(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *s = str_arg(a, n, 1);
    Table *t = vm_newtable();
    Value tv = vtab(t);
    if (!s) return vm_ret(L, tv);
    int red = 0, idx = 0;
    for (const char *p = s; ; ) {
        const char *e = strchr(p, '#');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > 0) {
            Table *part = vm_newtable();
            table_set(L, t, vnum(idx++), vtab(part));             /* rooted in t before the next allocation */
            table_sets(L, part, "mStr", vstr(vm_str(p, len)));
            table_sets(L, part, "mRed", vbool(red));
        }
        if (!e) break;
        red = !red; p = e + 1;
    }
    return vm_ret(L, tv);
}
/* ---- the conversation panel (T26; C++ in the exe, `convpanel.*`: 27 names in its strings, 25 called by the scripts) ----
 * The story dialogs: common.CPanelNew(who, dir, pages...) = New + SetDefaults(dir, inner colour, portrait, font) + SetContinueTextColor + AddTextPage per
 * page; CPanelAddPage(who, ...) = AddNewPanel + SetInnerColor/SetContinueTextColor/SetAnim/AlignAnim/SlidePortrait/SetTextRect + pages; then the callbacks and
 * Activate. A click (or Cross) shows the next page, then the next panel; after the last the callbacks fire (finished, generic completion, inactive: the order
 * is a guess) on the next update. Active() is true meanwhile; the board takes no input. The panel has no image in the pak: a box in the speaker's inner colour,
 * the portrait (200x200, IMAGE_TUT_PIC_*) on the `dir` side (1 = left, -1 = right, TODO(verify)), the text in FONT_HUGE, "(Click to continue.)" in the
 * continue colour. All placement TODO(verify): no frame of the original's panel yet (NEEDS_HUMAN). */
#define CP_PANELS 16
#define CP_PAGES 12
typedef struct { int dir; Rgba inner, cont; int has_img; char *page[CP_PAGES]; int npage; } CPanel;
static CPanel g_cpp[CP_PANELS]; static int g_ncp, g_cp_cur, g_cp_page; static double g_cp_t;
/* the owner (2026-11-25): the text appears as it is read, not all at once; Cross (a click) shows the rest of the page, the next one goes on. The speed is ours,
 * TODO(verify) against the original. */
#define CP_CPS 40.0
static int g_cp_all;              /* the page is shown whole (Cross pressed while it typed) */
static int cp_page_done(void) { if (g_cp_all || g_cp_cur >= g_ncp || g_cp_page >= g_cpp[g_cp_cur].npage) return 1; return g_cp_t * CP_CPS >= (double)strlen(g_cpp[g_cp_cur].page[g_cp_page]); }
static char g_cp_cb[3][96]; static int g_cp_pending;
static char g_cp_upd[96], g_cp_drw[96], g_cp_start[96], g_cp_disap[96];
static Rgba g_cp_screen; static int g_cp_has_screen, g_cp_yoff;
static EGfx *SCREEN_GX_PTR(void) { return &g_gfx[hidden_id(g_screen_g, "__gfx")]; }
static Rgba cp_color(Value v, Rgba def) {
    if (v.t != T_TABLE) return def;
    Value r = table_gets(v.v.h, "r"), g = table_gets(v.v.h, "g"), b = table_gets(v.v.h, "b"), al = table_gets(v.v.h, "a");
    Rgba c = {(unsigned char)(r.t == T_NUM ? r.v.n : 0), (unsigned char)(g.t == T_NUM ? g.v.n : 0), (unsigned char)(b.t == T_NUM ? b.v.n : 0), (unsigned char)(al.t == T_NUM ? al.v.n : 255)};
    return c;
}
static Table *cp_imgs(void) {           /* the portraits, rooted: index = panel */
    Value t = table_gets(L->registry, "eng_cp_imgs");
    if (t.t != T_TABLE) { t = vtab(vm_newtable()); table_sets(L, L->registry, "eng_cp_imgs", t); }
    return t.v.h;
}
static void cp_clear(void) {
    for (int i = 0; i < g_ncp; i++) for (int k = 0; k < g_cpp[i].npage; k++) free(g_cpp[i].page[k]);
    memset(g_cpp, 0, sizeof g_cpp); g_ncp = 0; g_cp_has_screen = 0; g_cp_yoff = 0;
    table_sets(L, L->registry, "eng_cp_imgs", vtab(vm_newtable()));
}
static CPanel *cp_cur(void) {
    if (g_ncp == 0) { g_ncp = 1; g_cpp[0].dir = 1; g_cpp[0].inner = (Rgba){0, 0, 0, 255}; g_cpp[0].cont = (Rgba){255, 255, 255, 255}; }
    return &g_cpp[g_ncp - 1];
}
static void cp_set_img(Value v) { int i = g_ncp - 1; cp_cur()->has_img = v.t == T_TABLE; table_set(L, cp_imgs(), vnum(i), v); }
/* New(): a fresh panel, and the old one's callbacks go with it (Tutorial.Chap2TreasureUpdate, the update callback of one panel, makes the next one with
 * New + Activate once the curtain has moved: if the old update callback stayed it would remake the panel every frame) */
static int cp_New(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n; cp_clear(); cp_cur();
    memset(g_cp_cb, 0, sizeof g_cp_cb); g_cp_upd[0] = g_cp_drw[0] = g_cp_start[0] = g_cp_disap[0] = 0; g_cp_pending = 0;
    return 0;
}
static int cp_SetDefaults(VM *Lx, Value *a, int n) {          /* (dir, inner colour, portrait, font) */
    (void)Lx; CPanel *p = cp_cur();
    p->dir = (int)num_arg(a, n, 0, 1) < 0 ? -1 : 1; p->inner = cp_color(n > 1 ? a[1] : NILV, p->inner);
    cp_set_img(n > 2 ? a[2] : NILV);
    return 0;
}
static int cp_AddNewPanel(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    CPanel *prev = cp_cur();
    if (g_ncp >= CP_PANELS) return 0;
    CPanel *p = &g_cpp[g_ncp++]; memset(p, 0, sizeof *p); p->dir = prev->dir; p->inner = prev->inner; p->cont = prev->cont;
    return 0;
}
static int cp_AddTextPage(VM *Lx, Value *a, int n) {
    (void)Lx; const char *t = str_arg(a, n, 0); CPanel *p = cp_cur();
    if (t && p->npage < CP_PAGES) { size_t l = strlen(t) + 1; p->page[p->npage] = (char *)malloc(l); if (p->page[p->npage]) { memcpy(p->page[p->npage], t, l); p->npage++; } }
    return 0;
}
static int cp_SetInnerColor(VM *Lx, Value *a, int n) { (void)Lx; CPanel *p = cp_cur(); p->inner = cp_color(n > 0 ? a[0] : NILV, p->inner); return 0; }
static int cp_SetContinueTextColor(VM *Lx, Value *a, int n) { (void)Lx; CPanel *p = cp_cur(); p->cont = cp_color(n > 0 ? a[0] : NILV, p->cont); return 0; }
static int cp_SetAnim(VM *Lx, Value *a, int n) { (void)Lx; cp_set_img(n > 0 ? a[0] : NILV); return 0; }
static int cp_AlignAnim(VM *Lx, Value *a, int n) { (void)Lx; cp_cur()->dir = (int)num_arg(a, n, 0, 1) < 0 ? -1 : 1; return 0; }
static int cp_SetScreenColor(VM *Lx, Value *a, int n) { (void)Lx; g_cp_screen = cp_color(n > 0 ? a[0] : NILV, (Rgba){0, 0, 0, 128}); g_cp_has_screen = 1; return 0; }
static int cp_OffsetPanelY(VM *Lx, Value *a, int n) { (void)Lx; g_cp_yoff = (int)num_arg(a, n, 0, 0); return 0; }
static int cp_set(char *dst, size_t sz, Value *a, int n) { const char *s = str_arg(a, n, 0); snprintf(dst, sz, "%s", s ? s : ""); return 0; }
static int cp_SetFinished(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_cb[0], sizeof g_cp_cb[0], a, n); }
static int cp_SetGeneric(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_cb[1], sizeof g_cp_cb[1], a, n); }
static int cp_SetInactive(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_cb[2], sizeof g_cp_cb[2], a, n); }
static int cp_SetUpdate(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_upd, sizeof g_cp_upd, a, n); }
static int cp_SetDraw(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_drw, sizeof g_cp_drw, a, n); }
static int cp_SetStarted(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_start, sizeof g_cp_start, a, n); }
static int cp_SetDisappearing(VM *Lx, Value *a, int n) { (void)Lx; return cp_set(g_cp_disap, sizeof g_cp_disap, a, n); }
static int cp_Active(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(g_cp_active)); }
static int cp_Activate(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    int pages = 0; for (int i = 0; i < g_ncp; i++) pages += g_cpp[i].npage;
    if (!pages) { g_cp_pending = 1; eng_log("dialog: empty, its callbacks fire"); return 0; }
    if (eng_cp_autoskip) {       /* tests: as if clicked through at once (the callbacks fire on the next update) */
        eng_log("dialog skipped (tests: --dialogs shows them): \"%.60s\"", g_cpp[0].npage ? g_cpp[0].page[0] : "");
        g_cp_pending = 1; return 0;
    }
    if (g_cp_active) {      /* already showing: keep the page being read (Tutorial.Chap2TreasureUpdate rebuilds and re-activates the same panel every update
                             * while it shows; the original must have kept it, or nobody could read past page 1). TODO(verify) */
        if (g_cp_cur >= g_ncp) g_cp_cur = g_ncp - 1;
        if (g_cp_page >= g_cpp[g_cp_cur].npage) g_cp_page = g_cpp[g_cp_cur].npage - 1;
        return 0;
    }
    g_cp_active = 1; g_cp_cur = 0; g_cp_page = 0; g_cp_t = 0; g_cp_all = 0;
    while (g_cp_cur < g_ncp && g_cpp[g_cp_cur].npage == 0) g_cp_cur++;
    eng_log("dialog: %d panel(s), %d page(s): \"%.60s\"", g_ncp, pages, g_cpp[g_cp_cur].page[0]);
    if (g_cp_start[0]) { char cb[96]; snprintf(cb, sizeof cb, "%s", g_cp_start); call_named(cb, NULL, 0); }
    return 0;
}
static void cp_advance(void) {           /* a click: the next page, panel, or the end */
    if (!g_cp_active || g_cp_t < 0.25) return;            /* a click right as it opens is not a read */
    if (!cp_page_done()) { g_cp_all = 1; return; }        /* still typing: the whole page first */
    g_cp_t = 0; g_cp_all = 0;
    if (++g_cp_page < g_cpp[g_cp_cur].npage) return;
    g_cp_page = 0;
    do g_cp_cur++; while (g_cp_cur < g_ncp && g_cpp[g_cp_cur].npage == 0);
    if (g_cp_cur < g_ncp) return;
    g_cp_active = 0;
    eng_log("dialog: closed");
    if (g_cp_disap[0]) { char cb[96]; snprintf(cb, sizeof cb, "%s", g_cp_disap); g_cp_disap[0] = 0; call_named(cb, NULL, 0); }
    g_cp_pending = 1;
}
static void cp_tick(void) {
    if (g_cp_active) {
        if (g_cp_upd[0]) { char cb[96]; snprintf(cb, sizeof cb, "%s", g_cp_upd); call_named(cb, NULL, 0); }
        return;
    }
    if (!g_cp_pending) return;
    g_cp_pending = 0;
    char cb[3][96]; memcpy(cb, g_cp_cb, sizeof cb); memset(g_cp_cb, 0, sizeof g_cp_cb);
    g_cp_upd[0] = g_cp_drw[0] = g_cp_start[0] = 0;
    for (int i = 0; i < 3; i++) if (cb[i][0]) { eng_log("dialog: callback %s", cb[i]); call_named(cb[i], NULL, 0); }
}
static void cp_frame(double dt) { if (g_cp_active) g_cp_t += dt; }
/* The layout of the owner's frame of the original (reference/native/TextBox.png, chapter 1's first dialog), measured: the screen dimmed to about half; a
 * black band across the whole width from y 210 to 390 with the speaker's inner colour from 230 to 370; the 200x200 portrait at (20, 190) on the left
 * (dir 1; on the right for -1, TODO(verify) against a frame); the text white with a black outline (FONT_HUGE), left-aligned from x 238, centred in the
 * colour band; "(Click anywhere to continue.)" in the continue colour, centred under the text area, baseline ~388. OffsetPanelY moves the band. */
static void cp_text_outlined(WWCtx *c, const char *s, int x, int y, int w, int sp) {
    static const int ox[8] = {-1, 0, 1, -1, 1, -1, 0, 1}, oy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    for (int k = 0; k < 8; k++) { c->col = (Rgba){0, 0, 0, 255}; ww_layout(c, s, x + ox[k], y + oy[k], w, sp, -1, 1); }
    c->col = (Rgba){255, 255, 255, 255}; ww_layout(c, s, x, y, w, sp, -1, 1);
}
static void cp_draw(Painter *pt, Value g) {
    if (!g_cp_active || g_cp_cur >= g_ncp) return;
    const CPanel *p = &g_cpp[g_cp_cur];
    pt->fill(pt, 0, 0, 800, 600, g_cp_has_screen ? g_cp_screen : (Rgba){0, 0, 0, 128});
    int dy = g_cp_yoff;
    pt->fill(pt, 0, 210 + dy, 800, 180, (Rgba){0, 0, 0, 255});
    pt->fill(pt, 0, 230 + dy, 800, 140, (Rgba){p->inner.r, p->inner.g, p->inner.b, 255});
    int tx = 238, tw = 800 - 238 - 20;
    Value img = table_get(cp_imgs(), vnum(g_cp_cur));
    EImg *e = img.t == T_TABLE ? img_get(hidden_id(img, "__img")) : NULL;
    if (p->has_img && e && e->state == 1) {
        int iw = img_w(e), ih = img_h(e);
        double slide = g_cp_t < 0.3 && g_cp_page == 0 ? 1 - g_cp_t / 0.3 : 0;           /* the portrait slides in from its side (SlidePortrait). TODO(verify) */
        int ix = p->dir > 0 ? 20 - (int)(slide * (iw + 40)) : 800 - 20 - iw + (int)(slide * (iw + 40));
        draw_img(SCREEN_GX_PTR(), e, 0, 0, iw, ih, ix, 190 + dy);
        if (p->dir < 0) { tx = 20; tw = 800 - 20 - iw - 40; }
    } else { tx = 40; tw = 720; }
    Value fv = global_v("FONT_HUGE"); EFont *f = fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL;
    if (f && g_cp_page < p->npage) {
        EGfx *gx = SCREEN_GX_PTR();
        WWCtx c; memset(&c, 0, sizeof c);
        c.gx = gx; c.st = &gx->st[gx->depth]; c.f = &f->font; c.fid = g_man.res[f->res].id;
        int sp = font_line_spacing(&f->font), lines = ww_count(&f->font, p->page[g_cp_page], tw);
        int th = ww_height(&f->font, lines, sp), ty = 230 + dy + (140 - th) / 2;
        const char *pg = p->page[g_cp_page]; size_t pl = strlen(pg), shown = g_cp_all ? pl : (size_t)(g_cp_t * CP_CPS);
        c.limit = shown < pl ? pg + shown : NULL;
        cp_text_outlined(&c, pg, tx, ty, tw, sp);
    }
    Value fm = global_v("FONT_MEDIUM"); EFont *f2 = fm.t == T_TABLE ? font_get(hidden_id(fm, "__font")) : NULL;
    if (f2) {
        const char *msg = "(Click anywhere to continue.)";
        PTextCtx t = {pt, (Rgba){p->cont.r, p->cont.g, p->cont.b, 255}, g_man.res[f2->res].id, &f2->font};
        font_draw(&f2->font, msg, tx + (tw - font_string_width(&f2->font, msg)) / 2, 386 + dy, ptext_blit, &t);     /* the baseline */
    }
    if (g_cp_drw[0]) { char cb[96]; snprintf(cb, sizeof cb, "%s", g_cp_drw); call_named(cb, &g, 1); }
}
/* ---- the main menu's announcements (the C++ main menu; exe strings, in this order after the key names NeedsBestiaryDialog, NeedsMiniGamesDialog,
 * NeedsArenaDialog, NeedsExpansionBossDialog, NeedsMPDialog). BookManager:ChapterCompleted sets the flags when a book ends; the menu has Lex say what opened,
 * as a conversation panel (ours, TODO(verify) the original's look: a panel or Lex's bubble on the menu). The "I also ..." lines when more than one is due.
 * NeedsMPDialog: 'Clips and Giggles' (the media player, statsbook.inc). ---- */
int eng_menu_announce(void) {
    static const struct { const char *key, *a, *b, *also; } an[] = {
        {"NeedsBestiaryDialog", "Sweet socks! I just unlocked the 'Tome of Knowledge' after defeating Book 1!",
         "Click on the book icon to view a list of enemies, secrets and progress!", NULL},
        {"NeedsMiniGamesDialog", "Sweet jumping monkeys! I just unlocked all the mini-games by defeating Book 2!", "Click on the purple hut to play one!",
         "I also unlocked all the mini-games! Click the purple hut to play one!"},
        {"NeedsArenaDialog", "Great dancing dingos! I just unlocked the Arena by completing Book 3 of Adventure mode!",
         "Click the Arena icon to challenge the bosses to a fast-paced battle of literary proportions!", "Woo! I also opened up the Arena, for some fast-paced action against the bosses!"},
        {"NeedsExpansionBossDialog", "I just added some bosses to battle in the Arena!", "Click the Arena icon to challenge them!", "I have also added some bosses to battle in the Arena!"},
        {"NeedsMPDialog", "I just unlocked the 'Clips and Giggles' feature after beating the Arena!", "Click the film reel icon to view all the movie clips and hear all the game music!", NULL},
        {NULL, NULL, NULL, NULL}};
    Value pages[8]; int np = 0;
    for (int i = 0; an[i].key; i++) {
        Value v = table_gets(store(), an[i].key);
        if (!(v.t == T_BOOL && v.v.b)) continue;
        if (np == 0 || !an[i].also) { pages[np++] = vstr(vm_cstr(an[i].a)); pages[np++] = vstr(vm_cstr(an[i].b)); }
        else pages[np++] = vstr(vm_cstr(an[i].also));
        table_sets(L, store(), an[i].key, vbool(0));
        eng_log("main menu: %s", an[i].key);
        if (np > 6) break;
    }
    if (!np) return 0;
    Value com = global_v("common"), f = idx_get(com, "CPanelNew"), who = idx_get(com, "CPANEL_LEX"), args[10];
    if (f.t != T_LFUNC) return 0;
    args[0] = who; args[1] = vnum(1);
    for (int i = 0; i < np; i++) args[2 + i] = pages[i];
    if (call_fn("common.CPanelNew", f, args, 2 + np, NULL) < 0) return 0;
    cp_Activate(L, NULL, 0);
    if (eng_profile_file) eng_profile_write();
    return 1;
}
int eng_menu_cp_active(void) { return g_cp_active; }
void eng_menu_cp_tick(double dt) { cp_frame(dt); cp_tick(); }
void eng_menu_cp_draw(Painter *pt) {
    if (!g_cp_active || !pt) return;
    Painter *keep = g_pt; g_pt = pt;
    if (g_screen_g.t != T_TABLE) { g_screen_g = new_graphics(-1); table_sets(L, L->registry, "eng_screen_g", g_screen_g); }
    EGfx *gx = SCREEN_GX_PTR(); gx->depth = 0; memset(&gx->st[0], 0, sizeof gx->st[0]); gx->st[0].color = (Rgba){255, 255, 255, 255}; gx->st[0].font = -1;
    cp_draw(pt, g_screen_g);
    g_pt = keep;
}
void eng_menu_cp_mouse(int x, int y, int down) { (void)x; (void)y; if (down == 0) cp_advance(); }
void eng_menu_cp_key(int key) { if (key == GFX_KEY_CROSS || key == GFX_KEY_ENTER || key == GFX_KEY_SPACE || key == GFX_KEY_SQUARE) cp_advance(); }
static void battle_register(void) {
    static const Reg app_b[] = {
        {"MakeTooltip", a_MakeTooltip}, {"BreakupString", a_BreakupString}, {"GetWordWrappedHeight", a_GetWordWrappedHeight}, {"RemoveTooltip", c_noop}, {"EnableTooltips", c_noop}, {"CloseCutScene", c_noop}, {"ClearUpdateBacklog", c_noop},
        {"CanShowTilePips", c_CanShowTilePips}, {"SmoothScrolling", a_true}, {"Is3DAccelerated", a_true}, {"DoingCurtainTransition", a_DoingCurtainTransition}, {"DoCurtainTransition", a_DoCurtainTransition}, {"ReturnToChapterSelect", a_ReturnToChapterSelect}, {"AddStatsBook", a_AddStatsBook},
        {"DoTimedModeTSTransition", a_DoTimedModeTSTransition}, {"DoArenaWinDialog", a_DoArenaWinDialog}, {"SetArenaWinStats", a_SetArenaWinStats}, {"EnableBoardForTMCheckpointContinuation", a_EnableBoardForTMCheckpointContinuation}, {"DoCSToGameTransition", a_DoCSToGameTransition}, {"DoGenericDialog", a_DoGenericDialog}, {"DoYesNoDialog", a_DoYesNoDialog},
        {"ShowingConversationPanel", a_false}, {"ShowingStatsBook", a_false}, {"RegistryRead", a_RegistryRead}, {"RegistryWrite", c_noop}, {NULL, NULL}};
    add_methods("App", app_b);
    {   /* convpanel.*: the conversation panel (speech boxes with portraits) is C++ in the exe (27 names in its strings, 25 called by the scripts). Not built yet:
         * every call is a logged no-op, Active() says false, and the dialog is skipped. Its callbacks (finished, generic completion, inactive) fire on the
         * update after Activate, as if the player had clicked through it (T7: the chapter's boss waits for Book1's NextEnemyDialogComplete). */
        static const char *const cp[] = {"Activate", "SetInactiveCallback", "AddTextPage", "SetGenericCompletionCallback", "AlignAnim", "SetContinueTextColor",
            "SetTextRect", "SetInnerColor", "SetAnim", "AddNewPanel", "SetUpdateCallback", "SetFinishedCallback", "SlidePortrait", "SetScreenColor", "SetDrawPriority",
            "SetDefaults", "OffsetPanelY", "New", "DontSlidePortrait", "SetDrawCallback", "SetStartedCallback", "SetDisappearingCallback", "SetAnimXY", "SetDimensions",
            "SetBeamColor", "SetOuterColor", NULL};
        Table *ct = vm_newtable(), *cmt = new_class("convpanel", NULL, cp);
        for (int i = 0; cp[i]; i++) table_sets(L, ct, cp[i], vcf(c_noop));    /* the rest (SetDrawPriority, SetTextRect, SlidePortrait, ...): layout we do not model */
        static const Reg cpr[] = {{"Active", cp_Active}, {"Activate", cp_Activate}, {"New", cp_New}, {"SetDefaults", cp_SetDefaults}, {"AddNewPanel", cp_AddNewPanel},
            {"AddTextPage", cp_AddTextPage}, {"SetInnerColor", cp_SetInnerColor}, {"SetContinueTextColor", cp_SetContinueTextColor}, {"SetAnim", cp_SetAnim},
            {"AlignAnim", cp_AlignAnim}, {"SetScreenColor", cp_SetScreenColor}, {"OffsetPanelY", cp_OffsetPanelY}, {"SetFinishedCallback", cp_SetFinished},
            {"SetGenericCompletionCallback", cp_SetGeneric}, {"SetInactiveCallback", cp_SetInactive}, {"SetUpdateCallback", cp_SetUpdate},
            {"SetDrawCallback", cp_SetDraw}, {"SetStartedCallback", cp_SetStarted}, {"SetDisappearingCallback", cp_SetDisappearing}, {NULL, NULL}};
        for (const Reg *r = cpr; r->name; r++) table_sets(L, ct, r->name, vcf(r->fn));
        vm_setmeta(ct, cmt);
        table_sets(L, L->globals, "convpanel", vtab(ct));
    }
    static const Reg cobj_b[] = {{"Update", c_noop}, {"GridGetTile", c_GridGetTile}, {"SetScrambleVisible", c_SetScrambleVisible}, {"SetScrambleDisabled", c_SetScrambleDisabled}, {"ScrambleUseNormalForDisabled", c_ScrambleUseNormalForDisabled}, {"DoLevelUp", c_DoLevelUp}, {"AllowTooltips", c_AllowTooltips}, {"MaxAlpha", c_MaxAlpha}, {"SetAttackDisabled", c_SetAttackDisabled}, {"DoingZoomEffect", c_DoingZoomEffect}, {"DoZoom", c_DoZoom}, {"SetZoomCoords", c_SetZoomCoords}, {"GetZoomValue", c_GetZoomValue}, {"IsPaused", c_false}, {"HasOverlays", c_HasOverlays}, {"IsHilited", c_IsHilited}, {"Hilite", c_Hilite}, {"LuaSetScale", c_noop}, {"IsSelected", c_false}, {"ValidateWord", c_ValidateWord}, {"DeselectAllTiles", c_DeselectAllTiles}, {"RehupMouse", c_RehupMouse}, {"AddOverlayCallback", c_AddOverlayCallback}, {"RemoveOverlayCallback", c_RemoveOverlayCallback}, {"CursorIsOverGrid", c_false}, {"GetRow", c_GetRow}, {"GetCol", c_GetCol}, {"IsFalling", c_IsFalling}, {"GetFallTarget", c_GetFallTarget},
                                {"CreateTile", c_CreateTile}, {"DeleteTile", c_DeleteTile}, {"Scramble", c_Scramble},
                                {"SetTMEnemyAttacking", c_SetTMEnemyAttacking}, {"EnableAttackBtnPAM", c_EnableAttackBtnPAM}, {"ChangeAttackBtnImage", c_BattleChangeAttackBtnImage}, {"GetRandomizedTiles", c_GetRandomizedTiles}, {"GetRandomizedAdjacentTiles", c_GetRandomizedAdjacentTiles},
                                /* the BookManager widget (the map, T10) */
                                {"SetButtonState", c_SetButtonState}, {"GetButtonX", c_GetButtonX}, {"GetButtonY", c_GetButtonY}, {"GetButtonW", c_GetButtonW}, {"GetButtonH", c_GetButtonH},
                                {"PositionButton", c_PositionButton}, {"DisableContinueButton", c_DisableContinueButton}, {"DoTreasureTransition", c_DoTreasureTransition}, {"DoChapterTransition", c_DoChapterTransition}, {"PreventRightClick", c_noop},
                                {"SetVisible", c_noop}, {"SetDisabled", c_noop}, {"MarkDirty", c_noop}, {"RemoveMGButtons", c_noop}, {"DisableMGButtons", c_noop}, {"MakeMGButton", c_noop}, {"GiveKeyboardFocus", c_noop},
                                {NULL, NULL}};
    add_methods("CObj", cobj_b);
    Value sx = table_gets(L->globals, "sexy");
    if (sx.t == T_TABLE) table_sets(L, sx.v.h, "GetOffsetRectFromImage", vcf(s_GetOffsetRectFromImage));
    /* the tooltip object: every method is a silent no-op until tooltips are drawn (not needed for the first battle) */
    static const char *const tip_stubs[] = {"SetPriority", "SetDisplayDelay", "ClearText", "AddText", "SetXY", "SetActivationRegion", "SetShortText", "SetText", "SetArrowDir", "Disable", "Enable", "GetActivationRegion", "SetX", "SetY",
        "SetEnabled", "SetVisible", "Show", "Hide", "SetBounds", "SetActive", "SlideActivationRegion", NULL};
    new_class("Tooltip", NULL, tip_stubs);
    static const Reg ahm_m[] = {{"AddArrowHint", c_AddArrowHint}, {"GetArrowHintById", c_GetArrowHintById}, {"GetArrowHint", c_GetArrowHintById}, {"RegisterObject", c_noop},
                                {"SetState", c_SetState}, {"GetState", c_GetState}, {"GetWidget", c_GetWidget}, {NULL, NULL}};
    static const char *const ahm_stubs[] = {"DeleteArrowHint", "DeleteAllArrowHints", "DontDrawArrowHints", "DisableArrowHints", "SetDrawPriority", NULL};
    new_class("ArrowHintManager", ahm_m, ahm_stubs);
    static const Reg ah_m[] = {{"RegisterObject", c_noop}, {"GetWidget", c_GetWidget}, {NULL, NULL}};
    static const char *const ah_stubs[] = {"AddText", "SetFont", "SetCallback", "SetPulseValues", "SetDir", "SetHotSpot", "AddOverSpot", "SetExpirationTime", "SetShortText",
        "ClearText", "DrawWhenDialogs", "BlockMouseEvents", "SetXY", "SetX", "SetY", "SetDrawPriority", NULL};
    new_class("ArrowHint", ah_m, ah_stubs);
    tip_register();          /* tooltip.inc: the tooltips' and hints' real methods over the stubs */
}

/* ---- the frame loop ---- */
/* 100 updates per second (docs/pam_natives.md). Each update: gBattleEngine:Update (the Lua side advances its own pams through PAMAnimator:Update),
 * gBoard/gTileEngine:Update; UpdateF(frac) once per call with frac = dt / 0.01 (SexyApp's UpdateF convention, TODO(verify)). */
static const char *const g_upd_objs[] = {"gBattleEngine", "gLuaBoard", "gTileEngine", NULL};
static void tiles_update(void) { for (int i = 0; i < GRID_N * GRID_N; i++) if (g_grid[i].t == T_TABLE) { Value t = table_get(table_gets(L->globals, "gLinkedObjectTable").v.h, g_grid[i]); if (t.t == T_TABLE) call_m(t, "Update", NULL, 0, NULL); } }
/* Catch-up is capped: at most BATTLE_MAX_TICKS updates run per frame and the rest of the owed time is dropped, so a slow frame cannot owe more work than the
 * next frame can do (the Vita log of build 08659b7: ticks cost ~10 ms, the old cap was 0.25 s = 25 ticks, so every frame took 250+ ms and then owed 25 more). The game
 * runs slower than real time while a tick costs more than 1/3 of a frame; the stats below show how often. */
#define BATTLE_MAX_TICKS 3
static EngBattleStats g_bst;
/* the BattleEngine's state after each update: changes are logged, and the submitted word's tiles are replaced when Lex's attack is over (refill_after_attack) */
static const char *const g_be_names[] = {"UNDEFINED", "INITIALIZED", "IDLE", "PRE_ATTACK", "ATTACK", "DEFEND", "SWAP", "RESTART_BATTLE", "DYING", "END_CHAPTER", "MISC"};
static int g_be_state = -1;
double eng_slow_tick_ms = 20;
double eng_slow_native_ms = 20;
int eng_slow_tick_prof;                /* 1: profile every update and print the top functions of a slow one (build/battle --slow-prof; costs time); 2: only in ATTACK, DYING, RESTART_BATTLE */          /* updates slower than this are logged with a breakdown (build/battle --slow-tick MS) */
static void refill_after_attack(int from, int to);
const char *eng_battle_state_name(void) { return g_be_state >= 0 && g_be_state <= 10 ? g_be_names[g_be_state] : "?"; }
static double g_fx_lexhp = -1;      /* Lex's health at the last update: a drop of a heart or more in one update shakes the view (extra effects) */
static void battle_state_tick(void) {
    Value be = global_v("gBattleEngine"), st = NILV;
    {
        Value hv = idx_get(idx_get(be, "mPlayerPtr"), "mHealth");
        double hp = hv.t == T_NUM ? hv.v.n : -1;
        if (hp >= 0 && g_fx_lexhp >= 0 && g_fx_lexhp - hp >= 1 && !g_submitted) fx_shake(g_fx_lexhp - hp);
        g_fx_lexhp = hp;
    }
    Value co = be.t == T_TABLE ? table_gets(be.v.h, "mCObj") : NILV;
    if (co.t == T_TABLE) st = table_gets(co.v.h, "_state");
    int s = st.t == T_NUM ? (int)st.v.n : 0;
    if (s == g_be_state) return;
    if (g_be_state >= 0) eng_log("battle state: %s -> %s", g_be_state >= 0 && g_be_state <= 10 ? g_be_names[g_be_state] : "?", s >= 0 && s <= 10 ? g_be_names[s] : "?");
    int from = g_be_state; g_be_state = s;
    {   /* the damage Lex takes (the owner, 2026-12-01: "the Aegis of Athena is negating all damage"): his health on entering ATTACK and on leaving it,
         * logged when it is the enemy's attack (Lex's own attacks are logged by refill_after_attack), with the hearts his treasures and effects take off */
        static double lex_hp0 = -1;
        Value lex = idx_get(be, "mPlayerPtr"), hv = idx_get(lex, "mHealth");
        double hp = hv.t == T_NUM ? hv.v.n : -1;
        if (s == 4) lex_hp0 = hp;
        else if (from == 4 && !g_submitted && lex_hp0 >= 0) {
            double red = 0;
            Value tr = idx_get(lex, "mTreasures"), k = NILV, ok, ov;
            while (tr.t == T_TABLE && table_next(tr.v.h, k, &ok, &ov)) {
                k = ok;
                if (ov.t != T_TABLE) continue;
                Value en = idx_get(ov, "mEnabled"), et = idx_get(ov, "mEffectsTable"), k2 = NILV, ok2, ov2;
                if (!(en.t != T_NIL && !(en.t == T_BOOL && !en.v.b))) continue;
                while (et.t == T_TABLE && table_next(et.v.h, k2, &ok2, &ov2)) { k2 = ok2; Value ra = idx_get(ov2, "mReduceAmount"); if (ra.t == T_NUM) red += ra.v.n; }
            }
            double lvl = 0;      /* his status effects' reduction: XPDefenseBonus, +1 heart every third level (Lex:GiveLevelBonus) */
            Value se = idx_get(lex, "mStatusEffects"), k3 = NILV, ok3, ov3;
            while (se.t == T_TABLE && table_next(se.v.h, k3, &ok3, &ov3)) { k3 = ok3; Value ra = idx_get(ov3, "mReduceAmount"); if (ra.t == T_NUM) lvl += ra.v.n; }
            eng_log("enemy attack over: Lex health %g -> %g (%g taken; his armour %g heart(s) a hit: %g from treasures, %g from his level and effects; a hit no "
                    "bigger than that does nothing, the rest is multiplied by the profile's BeatdownMultiplier: Lex:DecHealth)", lex_hp0, hp, lex_hp0 - hp, red + lvl, red, lvl);
            lex_hp0 = -1;
        }
    }
    refill_after_attack(from, s);
    /* T8: the profile to the file after each enemy (the battle's own main.SaveUserData calls keep it in memory: the C++ chose when to write; closing the
     * app from the Vita's home screen gives no chance at exit) */
    if (from == 7 && (s == 2 || s == 9)) eng_profile_write();
    if (s == 2 && from != 2) {     /* IDLE: the board as it is now (tile attacks and the Sphinx change letters; the device loop reads this line) */
        char bd[GRID_N * GRID_N + 1]; eng_battle_board(bd);
        int full = 1; for (int i = 0; i < GRID_N * GRID_N; i++) if (bd[i] < 'A' || bd[i] > 'Z') full = 0;
        if (full) eng_log("board now: %s", bd);
    }
}
/* The death watchdog (the owner's long play, 2026-11-26: Cerberus killed Lex on the Vita and the battle stayed in DYING; not reproduced on PC, with or
 * without potion taps during the attack). UpdateState leaves DYING only when both creatures' mStateAnimsDone are set, mWhiteFlashAmt and mShakeTimer are 0
 * (BattleEngine.lua:2893), then a death line may wait for its word bubble (IntUpdateLexWB). A normal death takes ~7 s on the Vita (2026-12-06). After 20 s
 * in DYING: log every gate once; after 25 s, clear
 * them (ours: the original's own guard, mDeathInfinateLoopCount > 1000, has an empty body in the bytecode). */
static double g_dying_t;
static int g_dying_logged;
static void dying_watchdog(double dt) {
    if (g_be_state != 8) { g_dying_t = 0; g_dying_logged = 0; return; }
    g_dying_t += dt;
    if (g_dying_t < 20) return;
    Value be = global_v("gBattleEngine");
    const char *who[2] = {"mAttacker", "mDefender"};
    if (!g_dying_logged) {
        char b[600]; int k = 0;
        for (int i = 0; i < 2; i++) {
            Value c = idx_get(be, who[i]), nm = idx_get(c, "mName"), st = idx_get(c, "mState"), ad = idx_get(c, "mStateAnimsDone"), wb = idx_get(c, "mWordBubble");
            k += snprintf(b + k, sizeof b - k, "%s %s: mState %g, mStateAnimsDone %s, word bubble %s; ", who[i], nm.t == T_STR ? nm.v.s->s : "?",
                          st.t == T_NUM ? st.v.n : -1.0, ad.t == T_BOOL ? (ad.v.b ? "true" : "false") : ad.t == T_NIL ? "nil" : "?",
                          wb.t == T_TABLE ? (idx_get(wb, "mVisible").t == T_BOOL && idx_get(wb, "mVisible").v.b ? "visible" : "hidden") : "none");
            if (k >= (int)sizeof b) k = (int)sizeof b - 1;
        }
        Value fl = idx_get(be, "mWhiteFlashAmt"), sh = idx_get(be, "mShakeTimer"), fd = idx_get(be, "mDidFinalDeathSequence");
        eng_log("death watchdog: 20 s in DYING: %smWhiteFlashAmt %g, mShakeTimer %g, mDidFinalDeathSequence %s", b, fl.t == T_NUM ? fl.v.n : -1.0,
                sh.t == T_NUM ? sh.v.n : -1.0, fd.t == T_BOOL && fd.v.b ? "true" : "false");
        g_dying_logged = 1;
    }
    if (g_dying_t < 25 || be.t != T_TABLE) return;
    for (int i = 0; i < 2; i++) {
        Value c = idx_get(be, who[i]);
        if (c.t != T_TABLE) continue;
        table_sets(L, c.v.h, "mStateAnimsDone", vbool(1));
        Value wb = idx_get(c, "mWordBubble");
        if (wb.t == T_TABLE) table_sets(L, wb.v.h, "mVisible", vbool(0));
    }
    table_sets(L, be.v.h, "mWhiteFlashAmt", vnum(0));
    table_sets(L, be.v.h, "mShakeTimer", vnum(0));
    eng_log("death watchdog: 25 s in DYING: the gates cleared (mStateAnimsDone, flash, shake, word bubbles), the battle goes on");
    g_dying_t = 0;            /* again in 25 s if still stuck */
    g_dying_logged = 0;
}
void eng_battle_reset_clock(void) { ticksched_reset(&g_ts); }
EngBattleStats eng_battle_stats(int reset) { EngBattleStats s = g_bst; if (reset) memset(&g_bst, 0, sizeof g_bst); return s; }
int eng_battle_update(double dt) {
    if (g_cr_on) return credits_update(dt);
    if (g_mg_on) return eng_minigame_update(dt);
    if (global_v("gBattleEngine").t != T_TABLE && !g_map) return 0;
    battle_curtain_tick(dt);
    eng_audio_tick(dt);
    cp_frame(dt);
    if (g_map) { int r = map_update(dt); cp_tick(); return r; }
    if (g_battle_over) return 0;
    board_carry_gems();
    if (eng_tome_active()) { eng_tome_update(); return 0; }      /* T44: the Arena's scoreboard: the battle behind it stands still */
    tip_frame(dt);
    hint_autoskip();
    if (g_bmenu || g_quitting) return 0;
    dying_watchdog(dt);
    fx_tick(dt);       /* T9: paused under the battle menu, and while the curtain closes for the main menu */
    zoom_tick(dt);
    cp_tick();             /* the original left the battle screen here (ReturnToChapterSelect) */
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    unsigned long dropped0 = g_ts.dropped, snapped0 = g_ts.snapped;
    int run = ticksched_advance(&g_ts, dt * eng_zoom_time_scale(), BATTLE_MAX_TICKS);   /* T23: slow motion during the overkill zoom */              /* whole 1/300 s units, 60 Hz frames snapped: 1,2,2 updates per frame (src/engine/ticksched.c) */
    g_bst.dropped += g_ts.dropped - dropped0;
    g_bst.snapped += g_ts.snapped - snapped0;
    for (int n = 0; n < run; n++) {
        int prof = eng_slow_tick_prof == 1 || (eng_slow_tick_prof == 2 && (g_be_state == 4 || g_be_state == 7 || g_be_state == 8));   /* 2: ATTACK, RESTART_BATTLE, DYING only */
        if (prof) { vm_prof_reset(); vm_prof_on = 1; }
        double a = vm_gc_clock ? vm_gc_clock() : 0, part[8] = {0};
        int st0 = g_be_state;
        unsigned long ld0; double ldms0; eng_load_stats(&ld0, &ldms0);
        if (g_levelup_mode)       /* the C++ Board in level-up mode called gBattleEngine:UpdateLevelupOverlay (an exe string; no script calls it) instead of the
                                   * usual updates: LevelupEffect:Update updates Lex itself. TODO(verify) whether gLuaBoard/gTileEngine:Update still ran */
            call_global_m("gBattleEngine", "UpdateLevelupOverlay", NULL, 0, NULL);
        else for (int i = 0; g_upd_objs[i]; i++) {
            double pa = vm_gc_clock ? vm_gc_clock() : 0;
            call_global_m(g_upd_objs[i], "Update", NULL, 0, NULL);
            if (i < 8 && vm_gc_clock) part[i] = vm_gc_clock() - pa;
        }
        tiles_update();
        tiles_move_tick();
        if (g_attack_fx && attack_lit()) {
            pam_anim_tick(g_attack_fx);
            if (g_attack_fx->stopped) pam_anim_play(g_attack_fx, "effect");     /* the file is one 79-frame cycle (frame 0 and 78 match, no effectloop label): it repeats while the word is valid. TODO(verify) */
        }
        battle_state_tick();
        double c = vm_gc_clock ? vm_gc_clock() - a : 0;
        g_bst.tick_s += c; if (c > g_bst.tick_worst_s) g_bst.tick_worst_s = c;
        if (c * 1000 > eng_slow_tick_ms) {     /* T3: which object's Update took the time, and what loaded in it */
            char b[200]; int o = 0;
            for (int i = 0; g_upd_objs[i] && i < 8 && o < (int)sizeof b - 40; i++) o += snprintf(b + o, sizeof b - (size_t)o, " %s %.1f", g_upd_objs[i], part[i] * 1000);
            unsigned long ld1; double ldms1; eng_load_stats(&ld1, &ldms1);
            eng_log("slow update tick: %.1f ms (state %s -> %s):%s ms, the rest in C (tiles, refill); loads %lu (%.1f ms)", c * 1000, st0 >= 0 && st0 <= 10 ? g_be_names[st0] : "?", eng_battle_state_name(), b, ld1 - ld0, ldms1 - ldms0);
            if (prof) {
                VMProfRow rows[10]; int nr = vm_prof_top(rows, 10);
                for (int i = 0; i < nr; i++) eng_log("  slow tick profile #%d %s:%d self %.2f ms, %llu insn, %lu calls", i + 1, rows[i].src, rows[i].line, rows[i].self_s * 1000, rows[i].insn, rows[i].calls);
            }
        }
        if (prof) vm_prof_on = 0;
        if (n + 1 < run && vm_gc_clock && vm_gc_clock() - t0 > 0.025) {   /* T3: a very slow update: the frame's remaining updates go to the next frames */
            ticksched_giveback(&g_ts, run - n - 1);
            run = n + 1;
            break;
        }
    }
    g_bst.ticks += (unsigned long)run; g_bst.frames++; g_cur_ticks += (unsigned long)run;
    focus_check();
    stun_screen_tick();
    if (run > 0) tile_pool_fill(1);           /* one tile per frame back into the pool (~4 ms on the Vita) */
    Value fr = vnum(run > 0 ? run : 0);       /* UpdateF(frac): the number of updates this frame made (SexyApp passes the fraction of an update; TODO(verify)) */
    call_global_m("gBattleEngine", "UpdateF", &fr, 1, NULL);
    if (vm_gc_clock) g_bst.update_s += vm_gc_clock() - t0;
    return run;
}
/* the bottom panel (ui_bottom1/2) was drawn by the C++ board; positions measured on reference/native/battle.png with `make findpos` (FINDPOS_SHOT=1):
 * ui_bottom1 at y 267 (69.6% of its pixels within 12 levels), ui_bottom2 at y 310 (41.9%, the rest is covered by the grid, items and text); it ends at the screen's
 * bottom edge, so y = 309 is used. TODO(verify) the 1 px. */
void eng_battle_draw(Painter *pt) {
    if (g_cr_on || (g_quitting && g_cr_closing)) { credits_draw(pt); return; }   /* T36: the credits (then the curtain closes over them) */
    if (g_mg_on) { eng_minigame_draw(pt); return; }
    if ((global_v("gBattleEngine").t != T_TABLE && !g_map) || !pt) return;
    Painter *real_pt = pt;                       /* the menu and the curtain are drawn unzoomed */
    static ZoomPainter zpt;
    pt = zoom_wrap(&zpt, pt);                    /* the overkill zoom: the whole battle scaled around the anchor */
    g_pt = pt;
    if (g_screen_g.t != T_TABLE) { g_screen_g = new_graphics(-1); table_sets(L, L->registry, "eng_screen_g", g_screen_g); }
#define SCREEN_GX (&g_gfx[hidden_id(g_screen_g, "__gfx")])     /* looked up at every use: a script that calls GetGraphics during the draw reallocs g_gfx, so a pointer kept across a Lua call dangles (found by ASan, make test-gc) */
    EGfx *gx = SCREEN_GX;
    gx->depth = 0; memset(&gx->st[0], 0, sizeof gx->st[0]);
    gx->st[0].color = (Rgba){255, 255, 255, 255}; gx->st[0].font = -1;
    Value g = g_screen_g;
    if (g_map) { map_draw(pt, g); ah_draw(real_pt); cp_draw(real_pt, g); sd_draw(real_pt); eng_options_draw(real_pt); curtain_draw(real_pt); return; }
    double ph[12]; int np = 0;                       /* T3: phase times, logged when the draw is slow */
#define PH() (ph[np < 12 ? np++ : 11] = vm_gc_clock ? vm_gc_clock() : 0)
    PH();
    call_global_m("gBattleEngine", "DrawBottomLayer", &g, 1, NULL); PH();
    g_word_drawn = 0; g_word_behind = 0;
    /* a submitted word is not drawn at all: the owner (2026-11-19, from the original game): the word disappears when Attack is pressed and is not on
     * screen during Lex's attack. Its tile objects stay alive (the scripts hold them) until the attack is over, then the board refills. */
    call_global_m("gBattleEngine", "DrawCreatures", &g, 1, NULL); PH();
    SCREEN_GX->depth = 0;
    {   /* the hearts: no script calls HealthBar:Draw (grep), so the C++ battle widget did, over the top panel; both creatures' bars. TODO(verify) the order. */
        Value be = global_v("gBattleEngine");
        const char *who[2] = {"mPlayerPtr", "mEnemyPtr"};
        for (int i = 0; i < 2; i++) {
            Value c = idx_get(be, who[i]), hb = c.t == T_TABLE ? idx_get(c, "mHealthBar") : NILV;
            if (hb.t == T_TABLE) call_m(hb, "Draw", &g, 1, NULL);
        }
        SCREEN_GX->depth = 0;
    }
    {
        const Image *b1 = eng_image("IMAGE_COMBAT_UI_BOTTOM1", NULL, NULL), *b2 = eng_image("IMAGE_COMBAT_UI_BOTTOM2", NULL, NULL);
        if (b1) pt->blit(pt, "IMAGE_COMBAT_UI_BOTTOM1", b1, 0, 0, b1->w, b1->h, 0, 267, NULL);
        if (b2) pt->blit(pt, "IMAGE_COMBAT_UI_BOTTOM2", b2, 0, 0, b2->w, b2->h, 0, 309, NULL);
    }
    call_global_m("gBattleEngine", "Draw", &g, 1, NULL); PH();
    board_draw_buttons(pt); PH();
    SCREEN_GX->depth = 0;
    board_draw_tiles(g); PH();
    SCREEN_GX->depth = 0;
    cursor_draw(pt); PH();
    call_global_m("gBattleEngine", "DrawTopmostLayer", &g, 1, NULL); PH();
    overlays_draw(g); PH();       /* gBoard's overlay callbacks (gBattleEngine:DrawOverlay while registered) */
    if (g_levelup_mode && idx_get(global_v("gBattleEngine"), "mLevelupEffect").t == T_TABLE)
        call_global_m("gBattleEngine", "DrawLevelupOverlay", &g, 1, NULL);     /* the level-up screen over the battle (exe string gBattleEngine:DrawLevelupOverlay) */
    ah_draw(real_pt);             /* the arrow hints (minigame.inc) */
    tip_draw(real_pt);            /* tooltips (tooltip.inc) */
    cp_draw(real_pt, g);          /* T26: the conversation panel */
    if (eng_tome_active()) eng_tome_draw(real_pt);   /* T44: the Arena's scoreboard (gCApp:AddStatsBook) over the battle */
    sd_draw(real_pt);             /* T43: a script dialog */
    bm_draw(real_pt);             /* T9: the battle menu over the paused game */
    eng_options_draw(real_pt);    /* T36: Options over the battle menu */
    curtain_draw(real_pt);        /* the curtain transition, over everything */
    if (g_battle_over == 2 && curtain_state() == CURTAIN_CLOSED && !g_map) {     /* our own placeholder line (not game text): the map did not come up */
        Value fv = global_v("FONT_MEDIUM"); EFont *f = fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL;
        const char *msg = "Chapter won. The map did not come up (see the log).";
        if (f) { PTextCtx t = {pt, (Rgba){255, 255, 255, 255}, g_man.res[f->res].id, &f->font};
                 font_draw(&f->font, msg, 400 - font_string_width(&f->font, msg) / 2, 260, ptext_blit, &t); }
    }
    if (np > 1 && ph[np - 1] - ph[0] > 0.040) {
        static const char *const nm[] = {"DrawBottomLayer", "DrawCreatures", "hearts, bottom panel, Draw", "buttons", "tiles", "cursor", "DrawTopmostLayer", "DrawOverlay"};
        char b[300]; int o = 0;
        for (int i = 1; i < np && i <= 8 && o < (int)sizeof b - 48; i++) o += snprintf(b + o, sizeof b - (size_t)o, " %s %.1f", nm[i - 1], (ph[i] - ph[i - 1]) * 1000);
        eng_log("slow draw: %.1f ms:%s ms", (ph[np - 1] - ph[0]) * 1000, b);
    }
#undef PH
}

/* debugging aid for the PC driver: run a Lua chunk (loadstring subset) and print its first result; `build/battle --eval "return gBattleEngine.mStageNum"` */
int eng_eval(const char *code, char *out, int outsz) {
    Value src = vstr(vm_cstr(code)), fn, res;
    out[0] = 0;
    if (call_fn("loadstring", lookup("loadstring"), &src, 1, &fn) < 0 || (fn.t != T_LFUNC && fn.t != T_CFUNC)) { snprintf(out, (size_t)outsz, "(compile error)"); return -1; }
    int r = call_fn("eval", fn, NULL, 0, &res);
    if (r < 0) { snprintf(out, (size_t)outsz, "(error: %s)", L->errmsg); return -1; }
    if (r > 0) { char tmp[400]; const char *t = vm_tostr(L, res, tmp, sizeof tmp); snprintf(out, (size_t)outsz, "%s", t); }   /* vm_tostr returns the string itself for strings, the buffer for numbers */
    return 0;
}

/* ---- data dump (tools/battle_data.py): every creature, effect, tile, item, defense and treasure class instantiated in the VM as the engine would,
 * with gTimedMode false, and the numeric constants the scripts define. Written as JSON for the python tool to annotate. Not game logic: a reader. ---- */
static char *jb; static size_t jlen, jcap;
static void j_put(const char *s, size_t n) {
    if (jlen + n + 1 > jcap) { jcap = (jlen + n + 1) * 2 + 4096; jb = (char *)realloc(jb, jcap); }
    memcpy(jb + jlen, s, n); jlen += n; jb[jlen] = 0;
}
static void j_str(const char *s) {
    j_put("\"", 1);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { char e[2] = {'\\', (char)c}; j_put(e, 2); }
        else if (c == '\n') j_put("\\n", 2);
        else if (c == '\r' || c == '\t') j_put(" ", 1);
        else if (c < 32) { char e[8]; snprintf(e, sizeof e, "\\u%04x", c); j_put(e, 6); }
        else j_put((const char *)&c, 1);
    }
    j_put("\"", 1);
}
static const char *class_name_of(Table *t) {      /* the global whose table is this object's class (metatable.__index) */
    if (!t->meta) return NULL;
    Value ix = table_gets(t->meta, "__index");
    if (ix.t != T_TABLE) return NULL;
    Value k = NILV, ok, ov;
    while (table_next(L->globals, k, &ok, &ov)) { k = ok; if (ok.t == T_STR && ov.t == T_TABLE && ov.v.h == ix.v.h) return ok.v.s->s; }
    return NULL;
}
static const char *global_name_of(Table *t) {      /* a table stored as a global (a class): shown by name instead of dumped */
    Value k = NILV, ok, ov;
    while (table_next(L->globals, k, &ok, &ov)) { k = ok; if (ok.t == T_STR && ov.t == T_TABLE && ov.v.h == t && ok.v.s->s[0] >= 'A' && ok.v.s->s[0] <= 'Z' && strncmp(ok.v.s->s, "IMAGE_", 6)) return ok.v.s->s; }
    return NULL;
}
static int skip_key(const char *k) {
    static const char *const skip[] = {"mPAM", "mCObj", "mOpponent", "mTooltip", "mResources", "mOwningClass", "mParticles", "mHealthBar", "mAnim", "mOwner",
        "mCreature", "mLoreIcons", "mImage", "mDisplayAnim", "mMessageMap", NULL};
    for (int i = 0; skip[i]; i++) if (strcmp(k, skip[i]) == 0) return 1;
    return 0;
}
static void j_val(Value v, int depth, Table **path, int np) {
    char b[64];
    switch (v.t) {
    case T_NIL: j_put("null", 4); return;
    case T_BOOL: j_put(v.v.b ? "true" : "false", v.v.b ? 4 : 5); return;
    case T_NUM: snprintf(b, sizeof b, "%.10g", v.v.n); j_put(b, strlen(b)); return;
    case T_STR: j_str(v.v.s->s); return;
    case T_TABLE: break;
    default: j_put("\"<function>\"", 12); return;
    }
    Table *t = v.v.h;
    for (int i = 0; i < np; i++) if (path[i] == t) { j_put("\"<cycle>\"", 9); return; }
    if (np > 0) { const char *gn = global_name_of(t); if (gn) { char nb2[100]; snprintf(nb2, sizeof nb2, "<class %s>", gn); j_str(nb2); return; } }
    if (depth <= 0 || np >= 16) { j_put("\"<deep>\"", 8); return; }
    path[np] = t;
    /* array if every key is an integer 0..n-1 */
    int n = 0, arr = 1, cnt = 0;
    Value k = NILV, ok, ov;
    while (table_next(t, k, &ok, &ov)) { k = ok; cnt++; if (ok.t == T_NUM && ok.v.n == (double)n) n++; else if (!(ok.t == T_STR && strcmp(ok.v.s->s, "n") == 0)) arr = 0; }
    if (cnt == 0) { j_put("[]", 2); return; }
    const char *cls = class_name_of(t);
    if (arr && !cls) {
        j_put("[", 1);
        for (int i = 0; i < n && i < 300; i++) { if (i) j_put(",", 1); j_val(table_get(t, vnum(i)), depth - 1, path, np + 1); }
        j_put("]", 1);
        return;
    }
    j_put("{", 1);
    int first = 1;
    if (cls) { j_put("\"_class\":", 9); j_str(cls); first = 0; }
    k = NILV;
    while (table_next(t, k, &ok, &ov)) {
        k = ok;
        char kb[64]; const char *ks = ok.t == T_STR ? ok.v.s->s : vm_tostr(L, ok, kb, sizeof kb);
        if (ov.t == T_CFUNC || ov.t == T_LFUNC || skip_key(ks)) continue;
        if (!first) j_put(",", 1);
        first = 0;
        j_str(ks); j_put(":", 1);
        j_val(ov, depth - 1, path, np + 1);
    }
    j_put("}", 1);
}
/* the file names under scripts/<dir>/ (one level), without extension */
static int list_scripts(const char *dir, char names[][96], int max) {
    int cnt = 0;
    char full[160];
    snprintf(full, sizeof full, "scripts/%s", dir);
    size_t dl = strlen(full);
    for (int i = 0; i < fs_pak_files() && cnt < max; i++) {
        const char *nm = fs_pak_name(i);
        if (strncasecmp(nm, full, dl) != 0 || nm[dl] != '/') continue;
        const char *rest = nm + dl + 1;
        size_t k = strlen(rest);
        if (strchr(rest, '/') || k < 5 || strcasecmp(rest + k - 4, ".luc") != 0) continue;
        snprintf(names[cnt++], 96, "%.*s", (int)(k - 4), rest);
    }
    return cnt;
}
static void dump_group(const char *label, const char *dir, int instantiate, int depth) {
    static char names[400][96];
    int n = list_scripts(dir, names, 400);
    j_put("\"", 1); j_put(label, strlen(label)); j_put("\":{", 3);
    for (int i = 0; i < n; i++) {
        char path[300]; snprintf(path, sizeof path, "scripts/%.150s/%.96s.lua", dir, names[i]);
        if (i) j_put(",", 1);
        j_str(names[i]); j_put(":{\"file\":", 9); j_str(path);
        Value f = vstr(vm_cstr(path));
        Table *snap = vm_newtable();                      /* the globals before: the class is the new one if the file names it differently (PharoahOfOld) */
        table_sets(L, L->registry, "eng_dump_snap", vtab(snap));
        { Value k = NILV, ok, ov; while (table_next(L->globals, k, &ok, &ov)) { k = ok; table_set(L, snap, ok, vbool(1)); } }
        if (call_fn("dofile", lookup("dofile"), &f, 1, NULL) < 0) { j_put(",\"error\":\"dofile failed\"}", 25); continue; }
        Value cls = global_v(names[i]);
        if (cls.t != T_TABLE) {
            Value k = NILV, ok, ov;
            while (table_next(L->globals, k, &ok, &ov)) {
                k = ok;
                if (ok.t == T_STR && ov.t == T_TABLE && table_get(snap, ok).t == T_NIL && idx_get(ov, "new").t != T_NIL) { cls = ov; j_put(",\"class_name\":", 14); j_str(ok.v.s->s); break; }
            }
        }
        if (cls.t != T_TABLE) { j_put(",\"error\":\"no global class\"}", 27); continue; }
        if (instantiate && idx_get(cls, "GetInitialChapterResources").t != T_NIL) {   /* what StartLoadChapterResources' caller (Book:LoadChapterResources) sets up for a creature class */
            Value res;
            if (call_m(cls, "GetInitialChapterResources", NULL, 0, &res) >= 0 && res.t == T_TABLE) {
                Table *rt = vm_newtable();
                table_sets(L, cls.v.h, "mResources", vtab(rt)); table_sets(L, cls.v.h, "mOwningClass", cls);
                int cnt = table_len(res.v.h);
                for (int r = 0; r < cnt; r++) {
                    Value rn = table_get(res.v.h, vnum(r)), anim;
                    if (call_m(global_v("PAMAnimator"), "new", NULL, 0, &anim) >= 0) table_set(L, rt, rn, anim);
                    if (r == 0) table_sets(L, cls.v.h, "mPAM", table_get(rt, rn));
                }
            }
        }
        Value path_t[1]; (void)path_t;
        Table *stack[16];
        j_put(",\"class_fields\":", 16); j_val(cls, 2, stack, 0);
        if (instantiate) {
            Value obj;
            if (call_m(cls, "new", NULL, 0, &obj) < 0 || obj.t != T_TABLE) j_put(",\"error\":\"new() failed: see log\"", 32);
            else { j_put(",\"object\":", 10); j_val(obj, depth, stack, 0); }
        }
        j_put("}", 1);
    }
    j_put("}", 1);
}
int eng_dump_data(const char *path) {
    jlen = 0;
    table_sets(L, L->globals, "gTimedMode", vbool(0));
    { Value f = vstr(vm_cstr("scripts/TileEngine.lua")); call_fn("dofile", lookup("dofile"), &f, 1, NULL); f = vstr(vm_cstr("scripts/BattleEngine.lua")); call_fn("dofile", lookup("dofile"), &f, 1, NULL); }
    j_put("{", 1);
    /* constants: numbers/bools/strings named in capitals, and small capital-named tables without functions (damage and gem tables, letter bonuses, ...) */
    j_put("\"constants\":{", 13);
    {
        Value k = NILV, ok, ov; int first = 1;
        while (table_next(L->globals, k, &ok, &ov)) {
            k = ok;
            if (ok.t != T_STR) continue;
            const char *nm = ok.v.s->s;
            int caps = 1, lower = 0;
            for (const char *p = nm; *p; p++) { if (*p >= 'a' && *p <= 'z') { caps = 0; lower = 1; } }
            int g_named = nm[0] == 'g' && nm[1] >= 'A' && nm[1] <= 'Z';
            if (!(caps || g_named) || !strncmp(nm, "IMAGE_", 6) || !strncmp(nm, "SOUND_", 6) || !strncmp(nm, "FONT_", 5)) continue;
            (void)lower;
            if (ov.t == T_TABLE) {                       /* skip tables of objects/functions */
                int ok2 = 1; Value k2 = NILV, kk, vv; int cnt = 0;
                while (table_next(ov.v.h, k2, &kk, &vv)) { k2 = kk; cnt++; if (vv.t == T_CFUNC || vv.t == T_LFUNC || (vv.t == T_TABLE && vv.v.h->meta)) ok2 = 0; }
                if (!ok2 || cnt > 120) continue;
            } else if (ov.t != T_NUM && ov.t != T_BOOL && ov.t != T_STR) continue;
            if (!first) j_put(",", 1);
            first = 0;
            Table *stack[16];
            j_str(nm); j_put(":", 1); j_val(ov, 5, stack, 0);
        }
    }
    j_put("},", 2);
    dump_group("creatures_book1", "creatures/Book1", 1, 7); j_put(",", 1);
    dump_group("creatures_book2", "creatures/Book2", 1, 7); j_put(",", 1);
    dump_group("creatures_book3", "creatures/Book3", 1, 7); j_put(",", 1);
    dump_group("creatures_other", "creatures", 0, 2); j_put(",", 1);
    dump_group("attacks", "attacks", 0, 2); j_put(",", 1);
    dump_group("defenses", "defenses", 0, 2); j_put(",", 1);
    dump_group("effects", "effects", 1, 3); j_put(",", 1);
    dump_group("tiles", "tiles", 0, 2); j_put(",", 1);
    dump_group("items", "items", 1, 3); j_put(",", 1);
    dump_group("treasures", "treasures", 1, 3);
    j_put("}\n", 2);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fwrite(jb, 1, jlen, f);
    fclose(f);
    return 0;
}

/* ---- loading work done before the first frame ----
 * Images are decoded on first use and the GPU painter uploads a texture on first draw; on the Vita that made the first battle frame take 735 ms (build 08659b7).
 * eng_battle_preload decodes and uploads everything the battle scene is known to use (the explicit list below plus one full frame, which pulls in the arena, the creatures'
 * pam parts, the tiles and the UI), then collects once while nothing is running. The GC headroom is raised first: live + 24 MB (docs/gc.md). */
static int g_no_freeze;
void eng_gc_set_freeze(int on) { g_no_freeze = !on; }     /* tests/soak.c --no-freeze: measure the pause without it */
int eng_battle_preload(Painter *pt) {
    static const char *const ids[] = {"IMAGE_WORDPOWER_GLOW_LEFT", "IMAGE_WORDPOWER_GLOW_MIDDLE", "IMAGE_WORDPOWER_GLOW_RIGHT", "IMAGE_WORDPOWER_GLOW_LEFT_SMALL",
        "IMAGE_WORDPOWER_GLOW_MIDDLE_SMALL", "IMAGE_WORDPOWER_GLOW_RIGHT_SMALL", "IMAGE_WORDPOWER_GLOW_INNER_LEFT", "IMAGE_WORDPOWER_GLOW_INNER_MID",
        "IMAGE_WORDPOWER_GLOW_INNER_RIGHT", "IMAGE_WP_SPARKLE_SMALL", "IMAGE_WP_SPARKLE_MEDIUM", "IMAGE_TILE_BASIC",
        "IMAGE_BUTTON_ATTACK", "IMAGE_BUTTON_SCRAMBLE", "IMAGE_BUTTON_MENU",
        /* T3: decoded in the middle of play before (the Vita log's "image decoded during play" lines, 2026-11-19): the hit (impact, heart bits), the kill's
         * RIP marker (Gravestone.lua: gravestone, smoke, glow; 48 ms for the gravestone alone on the Vita, in the same update as EndBattle), the status icons
         * and lore plate (first frames, and again after the stage change), the speech bubble (WordBubble.lua) */
        "IMAGE_IMPACT_LARGE", "IMAGE_IMPACT_SMALL", "IMAGE_HEART_BITS", "IMAGE_GRAVESTONE", "IMAGE_GRAVESTONE_SMOKE", "IMAGE_GRAVESTONE_GLOW",
        "IMAGE_STATUS_ICONS", "IMAGE_LORE_PLATE_TILABLE", "IMAGE_WORD_BUBBLE", "IMAGE_WORD_BUBBLE_DOWN_ARROW", NULL};
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    vm_gc_set_headroom(24ul * 1024 * 1024);
    int n = 0;
    for (int i = 0; ids[i]; i++) {
        const Image *im = eng_image(ids[i], NULL, NULL);
        if (!im) continue;
        n++;
        if (pt) pt->blit(pt, ids[i], im, 0, 0, 1, 1, 0, 0, NULL);          /* a 1 px draw uploads the whole texture */
    }
    {   /* T19: the tutorial's curtains over the treasure slots and the lore panel (Tutorial.mHideTreasures / mHideLore, chapters 2 and 3): 1370x208, decoded
         * on first use they took 113 ms in one update on the Vita (2026-11-22). Only when one is up: they are big and most battles never draw them. */
        /* The tutorial raises them during the chapter intro (after this preload) and then opens them; the profile's HideTreasures / HideLore turn false once
         * opened (main.lua:924), so preload unless the profile says false. */
        Value get = idx_get(global_v("profile"), "Get");
        static const char *const cur[] = {"IMAGE_TUT_CURTAIN_LEFT", "IMAGE_TUT_CURTAIN_RIGHT"}, *const key[] = {"HideTreasures", "HideLore"};
        for (int i = 0; i < 2; i++) {
            Value k = vstr(vm_cstr(key[i])), on = NILV;
            if (get.t == T_LFUNC || get.t == T_CFUNC) call_fn("profile.Get", get, &k, 1, &on);
            if (on.t == T_BOOL && !on.v.b) continue;
            const Image *im = eng_image(cur[i], NULL, NULL);
            if (im) { n++; if (pt) pt->blit(pt, cur[i], im, 0, 0, 1, 1, 0, 0, NULL); eng_log("preload: %s (the tutorial's curtain is not opened yet in this profile)", cur[i]); }
        }
    }
    {   /* T3: every font of the manifest (10 small bitmap fonts). FONT_BANTER (the enemy's speech bubble, first drawn after the stage change) loaded on first use
         * in the middle of play before. */
        int nf = 0;
        for (int i = 0; i < g_nfont; i++) if (font_get(i)) nf++;
        eng_log("preload: %d of %d fonts", nf, g_nfont);
    }
    {   int made = tile_pool_fill(TILE_POOL); eng_log("preload: %d tiles made ahead for the refills (tile pool)", made); }
    attack_fx_start();                                                       /* loads the glow pam's parts */
    dict_load();                                                             /* the dictionary is decoded here, not at the first word of 3+ letters (0.4 s freeze on the Vita) */
    if (pt) { eng_battle_draw(pt); eng_log("preload: %d listed images, one full frame drawn", n); }
    double t1 = vm_gc_clock ? vm_gc_clock() : 0;
    size_t frozen = g_no_freeze ? (vm_gc_collect(L), 0) : vm_gc_freeze(L);        /* one collection, then the loaded code is skipped by marking and sweeping (docs/gc.md) */
    if (vm_gc_clock) eng_log("preload: %.0f ms (images and uploads), then a collection and freeze %.0f ms: %lu KB of code frozen, %lu KB heap in all", (t1 - t0) * 1000, (vm_gc_clock() - t1) * 1000, (unsigned long)(frozen / 1024), (unsigned long)(vm_gc_bytes() / 1024));
    eng_battle_reset_clock();
    g_img_log_lazy = 1;
    return n;
}

/* ---- leak report: the live objects that could accumulate. List sizes: every array-like table member of the battle objects (particles, floating images, ...). ---- */
EngLive eng_live_counts(void) {
    EngLive e; memset(&e, 0, sizeof e);
    e.pam_live = (unsigned long)g_npa; e.pam_made = g_pam_made; e.pam_dropped = g_pam_dropped;
    e.gfx_slots = (unsigned long)g_ngfx; e.img_slots = (unsigned long)g_nimg; e.cobjs = (unsigned long)g_cobj_n;
    Value lt = global_v("gLinkedObjectTable");
    if (lt.t == T_TABLE) { Value k = NILV, ok, ov; while (table_next(lt.v.h, k, &ok, &ov)) { k = ok; e.linked++; } }
    { Value k = NILV, ok, ov; while (table_next(L->registry, k, &ok, &ov)) { k = ok; e.registry++; } }
    VMObjCounts oc = vm_obj_counts(); e.tables = oc.tables; e.closures = oc.closures; e.strings = oc.strings;
    static const char *const objs[] = {"gBattleEngine", "gLuaBoard", "gTileEngine", NULL};
    for (int i = 0; objs[i]; i++) {
        Value o = global_v(objs[i]);
        if (o.t != T_TABLE) continue;
        Value k = NILV, ok, ov;
        while (table_next(o.v.h, k, &ok, &ov)) {
            k = ok;
            if (ok.t != T_STR || ov.t != T_TABLE || ov.v.h == o.v.h) continue;
            unsigned long n = (unsigned long)table_len(ov.v.h);
            if (n < 2) continue;                              /* keep only lists that hold something */
            int at = e.nlist < 8 ? e.nlist : 7;
            if (e.nlist < 8) e.nlist++;
            else if (e.list[7].n >= n) continue;
            snprintf(e.list[at].name, sizeof e.list[at].name, "%s.%.28s", objs[i] + 1, ok.v.s->s); e.list[at].n = n;
            for (int j = at; j > 0 && e.list[j].n > e.list[j - 1].n; j--) { char tn[40]; unsigned long tc = e.list[j].n; memcpy(tn, e.list[j].name, 40); memcpy(e.list[j].name, e.list[j - 1].name, 40); e.list[j].n = e.list[j - 1].n; memcpy(e.list[j - 1].name, tn, 40); e.list[j - 1].n = tc; }
        }
    }
    return e;
}
void eng_gc_collect(void) { vm_gc_collect(L); }
unsigned long long eng_insn_count(void) { return L->insn_count; }
EngHeapReport eng_heap_report(void) {
    EngHeapReport r; memset(&r, 0, sizeof r);
    VMCensus tot; VMClassCount cc[16];
    r.heap_before_kb = (unsigned long)(vm_gc_bytes() / 1024);
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    vm_gc_collect(L);
    r.collect_ms = vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0;
    r.ncls = vm_gc_census(&tot, cc, 16);
    r.heap_kb = (unsigned long)(vm_gc_bytes() / 1024); r.frozen_kb = (unsigned long)(vm_gc_frozen_bytes() / 1024);
    r.tables = tot.tables; r.table_kb = (unsigned long)(tot.table_bytes / 1024); r.closures = tot.closures;
    r.strings = tot.strings; r.string_kb = (unsigned long)(tot.string_bytes / 1024); r.groups = tot.groups;
    for (int i = 0; i < r.ncls; i++) {
        const char *nm = !cc[i].cls ? "(plain)" : cc[i].cls == (const Table *)-1 ? "(other)" : NULL;
        if (!nm) {      /* any global that holds the class table; classes are globals in these scripts */
            Value k = NILV, ok, ov;
            while (table_next(L->globals, k, &ok, &ov)) { k = ok; if (ok.t == T_STR && ov.t == T_TABLE && ov.v.h == cc[i].cls) { nm = ok.v.s->s; break; } }
        }
        snprintf(r.cls[i].name, sizeof r.cls[i].name, "%.31s", nm ? nm : "(anon)");
        r.cls[i].id = cc[i].cls; r.cls[i].n = cc[i].n; r.cls[i].kb = (unsigned long)(cc[i].bytes / 1024);
    }
    return r;
}
int eng_heap_report_text(const EngHeapReport *r, char *out, int outsz) {
    int o = 0;
    out[0] = 0;
    for (int i = 0; i < r->ncls && o < outsz - 48; i++) o += snprintf(out + o, (size_t)(outsz - o), " %s=%lu", r->cls[i].name, r->cls[i].n);
    return o;
}

/* Collection at a safe point: the main loop calls this between frames (after present), where nothing from C is in flight. When the heap has grown by the soft
 * headroom since the last collection a cycle starts, and every call then gives the incremental collector one time slice (vm_gc_step) until the cycle is done,
 * so no frame pays for a whole collection. The VM's own threshold (live + 24 MB, vm_gc_set_headroom) stays as a backstop: a full collection in the middle of a tick.
 * eng_gc_configure(0, ...) gives the old behaviour (one full collection when the soft limit is due) for comparisons. Measurements: docs/gc.md. */
static EngGcStats g_gcs;
static int g_gc_inc = 1; static double g_gc_slice = EngGcSlice; static size_t g_gc_soft = EngSoftHeadroom;
void eng_gc_configure(int incremental, double slice_s, size_t soft_headroom) { g_gc_inc = incremental; if (slice_s > 0) g_gc_slice = slice_s; if (soft_headroom) g_gc_soft = soft_headroom; }
int eng_gc_step(void) {
    if (vm_gc_state() == 0 && !vm_gc_soft_due(g_gc_soft)) return 0;
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    int done = 1;
    if (g_gc_inc) done = vm_gc_step(L, g_gc_slice); else vm_gc_collect(L);
    double dt = vm_gc_clock ? vm_gc_clock() - t0 : 0;
    static const double edge[ENG_GC_HIST - 1] = {0.0005, 0.001, 0.002, 0.004, 0.008, 0.016};
    int hb = 0; while (hb < ENG_GC_HIST - 1 && dt >= edge[hb]) hb++;
    g_gcs.hist[hb]++; g_gcs.slices++; g_gcs.total_s += dt; g_gcs.cur_s += dt; g_gcs.cur_slices++;
    if (dt > g_gcs.worst_s) g_gcs.worst_s = dt;
    if (done) { g_gcs.cycles++; g_gcs.last_cycle_s = g_gcs.cur_s; g_gcs.last_cycle_slices = g_gcs.cur_slices; if (g_gcs.cur_slices > g_gcs.most_slices) g_gcs.most_slices = g_gcs.cur_slices; g_gcs.cur_s = 0; g_gcs.cur_slices = 0; }
    return done;
}
EngGcStats eng_gc_stats(void) { return g_gcs; }
void eng_gc_step_stats(unsigned long *n, double *total_s, double *worst_s) { *n = g_gcs.cycles; *total_s = g_gcs.total_s; *worst_s = g_gcs.worst_s; }
int eng_gc_stats_text(char *out, int outsz) {
    static const char *nm[ENG_GC_HIST] = {"<0.5", "0.5-1", "1-2", "2-4", "4-8", "8-16", ">=16"};
    int o = 0; out[0] = 0;
    for (int i = 0; i < ENG_GC_HIST && o < outsz - 24; i++) o += snprintf(out + o, (size_t)(outsz - o), "%s%s ms: %lu", i ? ", " : "", nm[i], g_gcs.hist[i]);
    return o;
}

/* ---- test hooks (tests/ and build/battle --script): what the draw natives and the Attack glow are doing ---- */
int eng_test_set_color_table(int r, int g, int b, int a, unsigned char out[4]) {     /* Graphics:SetColor(Color) on the screen Graphics, then read the state */
    if (g_screen_g.t != T_TABLE) { g_screen_g = new_graphics(-1); table_sets(L, L->registry, "eng_screen_g", g_screen_g); }
    EGfx *gx = &g_gfx[hidden_id(g_screen_g, "__gfx")];
    Table *c = vm_newtable();
    Value args[2] = {g_screen_g, vtab(c)};
    table_sets(L, c, "r", vnum(r)); table_sets(L, c, "g", vnum(g)); table_sets(L, c, "b", vnum(b)); table_sets(L, c, "a", vnum(a));
    g_SetColor(L, args, 2);
    out[0] = gx->st[gx->depth].color.r; out[1] = gx->st[gx->depth].color.g; out[2] = gx->st[gx->depth].color.b; out[3] = gx->st[gx->depth].color.a;
    return 0;
}
int eng_attack_fx_state(int *frame, int *stopped, int *nframes) {
    if (!g_attack_fx) return 0;
    *frame = g_attack_fx->frame; *stopped = g_attack_fx->stopped; *nframes = g_attack_fx->pam->main.nframes;
    return 1;
}

/* every battle global that refers to the VM or to the battle in progress, back to its start value: eng_shutdown calls it so a new VM (eng_restart, a
 * chapter restart after a defeat) starts clean. Kept: the dictionary (no VM objects), the fixed test board, the curtain (it stays closed across the restart). */
static void battle_reset(void) {
    g_cobj_n = 0;
    g_bm_c = g_board_c = g_te_c = g_be_c = NILV;
    g_screen_g = NILV;
    ticksched_reset(&g_ts);
    g_nhint = 0;
    for (int i = 0; i < GRID_N * GRID_N; i++) g_grid[i] = NILV;
    g_attack_disabled = 0; g_scramble_visible = 1; g_scramble_disabled = 0; g_scramble_normal_look = 0; g_bmenu = BM_CLOSED; g_quitting = 0; g_bmenu_down = -1; g_levelup_mode = 0; g_allow_tooltips = 1; g_zoom_phase = 0; g_zoom_t = 0;
    memset(g_tm, 0, sizeof g_tm);
    g_nword = 0; g_valid = 0; g_hover = -1; g_cursor = -1; g_mx = g_my = -1; g_attack_down = 0;
    if (g_attack_fx) { pam_anim_free(g_attack_fx); g_attack_fx = NULL; }
    g_attack_fired = 0; g_submitted = 0; g_atk_hp0 = 0; g_atk_word[0] = 0;
    g_cur_dir = g_cur_hidden = g_cur_last = g_cur_pad = 0; g_focus = g_focus_col = 0;
    g_pool_n = 0; g_word_drawn = g_word_behind = 0; g_cur_ticks = 0;
    g_battle_over = 0; g_curtain_cb[0] = 0; g_curtain_open_cb[0] = 0; g_novl = 0; g_map = 0; g_rtcs_n = 0; minigame_reset();      /* g_chapter stays: the next engine plays it */
    memset(g_cp_cb, 0, sizeof g_cp_cb); g_cp_pending = 0;
    memset(&g_bst, 0, sizeof g_bst); g_be_state = -1;
    g_img_log_lazy = 0;
    g_dying_t = 0; g_dying_logged = 0;
    tip_reset();
    g_tm_enemy_attacking = 0; g_attack_pam_off = 0; g_battle_btn_img[0] = 0; g_tm_ts = 0;
    if (g_arena || g_book < 1) g_book = 1;        /* T44: after the Arena (book -1) the next start reads the profile's CurrentBook again */
    g_arena = 0;
    memset(g_fx, 0, sizeof g_fx); g_fx_clock = 0; g_shake_t = 0; g_fx_lexhp = -1;
}
