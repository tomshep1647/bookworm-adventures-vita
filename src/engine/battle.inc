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
    int r = vm_pcall(L, base, nargs);
    if (r < 0) { eng_log("FAIL %s: %s", what, L->errmsg); L->top = base; return -1; }
    if (out) *out = r > 0 ? base[0] : NILV;
    L->top = base;
    return r;
}
/* obj:method(args...) */
static int call_m(Value obj, const char *method, const Value *args, int nargs, Value *out) {
    Value a[12];
    if (nargs > 11) return -1;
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
static double g_tick_acc;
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
                      !strcmp(cls, "Board") ? "scripts/Board.lua" : !strcmp(cls, "BookManager") ? "scripts/BookManager.lua" : "");
    Value args[2] = {vstr(vm_cstr(cls)), cobj};
    return call_fn("CreateLinkedObject", lookup("CreateLinkedObject"), args, 2, NULL);
}
/* gCApp:StartLoadChapterResources(continuing, list): the C++ loaded the list (images load on first use here, the pams were loaded by
 * PAMAnimator:new already) and created the battle widgets. Evidence: Book:StartGame treats an existing gBoard as "continuing",
 * and the code after this call uses gBoard/gBattleEngine. TODO(verify) order of creation. Returns true. */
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
    if (global_v("gBoard").t == T_NIL) {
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
        table_sets(L, L->globals, "gTilesWide", vnum(4));            /* TODO(verify) who sets these; docs/battle_questions.md */
        table_sets(L, L->globals, "gTilesHigh", vnum(4));
    }
    return vm_ret(L, vbool(1));
}
/* ---- tooltips: gCApp:MakeTooltip(...) returns a C++ tooltip object; the battle only needs it to exist (tooltips are not drawn yet) ---- */
static Value new_tooltip(void) { return new_object(reg("Tooltip"), "__tip", ++g_cobj_n); }
static int a_MakeTooltip(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, new_tooltip()); }
static int a_RegistryRead(VM *Lx, Value *a, int n) { (void)Lx; return n > 1 ? vm_ret(L, a[1]) : 0; }   /* TODO(verify): second arg = default; nothing is stored yet */
static int a_instant(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; eng_log("app: transition/dialog call finishes at once (stub)"); return 0; }
static int a_false(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(0)); }
static int a_closecutscene(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return 0; }
static int a_true(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(1)); }

int eng_battle_start(void) {
    Value args[4], out;
    /* a new profile: the keys the battle reads without a default. The C++ created them with the profile; the values are the minimum a level-1 start needs
     * (docs/battle_questions.md, "new profile defaults"). Each one is logged. */
    {
        static const struct { const char *k; double v; } def[] = {{"XP", 0}, {"XPLevel", 1}, {"XPPercent", 0}, {"Health", 3}, {"MaxHealth", 3}, {NULL, 0}};
        for (int i = 0; def[i].k; i++)
            if (table_gets(store(), def[i].k).t == T_NIL) { table_sets(L, store(), def[i].k, vnum(def[i].v)); eng_log("profile default: %s = %g", def[i].k, def[i].v); }
    }
    eng_log("battle 1/4: gBookManager (BookManager.NewCObject), LoadBookScripts, select book 1 chapter 1 (no map screen: Setup builds the map's buttons)");
    g_bm_c = new_cobj("BookManager");
    table_sets(L, L->registry, "eng_bm_c", g_bm_c);
    if (create_linked("BookManager", g_bm_c) < 0) return -1;
    set_global_from_linked("gBookManager", g_bm_c);
    if (call_global_m("gBookManager", "LoadBookScripts", NULL, 0, NULL) < 0) return -1;
    args[0] = vnum(1); args[1] = vbool(1); args[2] = vbool(0);       /* load_res: Book:LoadChapterSelScreenResources sets the chapters' mini-map images the battle reads */
    if (call_global_m("gBookManager", "SelectBookNumber", args, 3, NULL) < 0) return -1;
    {   /* the chapter the map click would select (Book:SelectChapter also moves the map's arrows, which need the map screen): mark chapter 1 selected */
        Value book = idx_get(global_v("gBookManager"), "mSelectedBook"), ch;
        args[0] = vnum(1);
        if (book.t != T_TABLE || call_m(book, "GetChapter", args, 1, &ch) < 0 || ch.t != T_TABLE) { eng_log("FAIL: Book:GetChapter(1)"); return -1; }
        table_sets(L, ch.v.h, "mSelected", vbool(1));
    }
    eng_log("battle 2/4: gBookManager:StartGame()");
    if (call_global_m("gBookManager", "StartGame", NULL, 0, &out) < 0) return -1;
    eng_log("battle 3/4: ready (gBoard %s, gBattleEngine %s)", vm_typename(global_v("gBoard").t), vm_typename(global_v("gBattleEngine").t));
    return 0;
}

/* ---- text layout ----
 * gCApp:GetWordWrappedHeight(text, width, lineSpacing, font) -> height in pixels: greedy word wrap at `width` (explicit '\n' breaks a line), each line costs
 * lineSpacing, -1 meaning the font's own line spacing (SexyApp's WriteWordWrapped convention, TODO(verify): the original's rounding and its handling of
 * very long words and of the '#' highlight marks, which are not counted here). Lines are separated at spaces only. */
static int wrap_lines(const Font *f, const char *s, int width) {
    int lines = 1, x = 0, sp = font_string_width(f, " ");
    const char *p = s;
    while (*p) {
        if (*p == '\n') { lines++; x = 0; p++; continue; }
        if (*p == ' ') { x += sp; p++; continue; }
        const char *e = p; char w[256]; size_t k = 0;
        while (*e && *e != ' ' && *e != '\n') { if (k < sizeof w - 1) w[k++] = *e; e++; }
        w[k] = 0;
        int ww = font_string_width(f, w);
        if (x > 0 && x + ww > width) { lines++; x = 0; }
        x += ww; p = e;
    }
    return lines;
}
static int a_GetWordWrappedHeight(VM *Lx, Value *a, int n) {   /* (self, text, width, spacing, font) */
    (void)Lx;
    const char *s = str_arg(a, n, 1);
    EFont *f = n > 4 ? font_get(hidden_id(a[4], "__font")) : NULL;
    if (!s || !f) return vm_ret(L, vnum(0));
    int sp = (int)num_arg(a, n, 3, -1);
    if (sp < 0) sp = font_line_spacing(&f->font);
    return vm_ret(L, vnum(wrap_lines(&f->font, s, (int)num_arg(a, n, 2, 0)) * sp));
}
/* sexy.GetOffsetRectFromImage(image) -> x, y, w, h: the bounding box of the image's visible pixels (Book:LoadChapterSelScreenResources gives a chapter its
 * map hit area from IMAGE_Bn_ICONMASKm). Visible = alpha > 0 and not black (a mask is white where it counts). TODO(verify): the original's rule. */
static int s_GetOffsetRectFromImage(VM *Lx, Value *a, int n) {
    (void)Lx;
    EImg *e = self_img(a, n);
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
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
/* add methods to an existing class (called at the end of register_all) */
static void add_methods(const char *cls, const Reg *r) {
    Value m = table_gets(reg(cls), "__methods");
    for (; r->name; r++) table_sets(L, m.v.h, r->name, vcf(r->fn));
}
static void battle_register(void) {
    static const Reg app_b[] = {
        {"MakeTooltip", a_MakeTooltip}, {"GetWordWrappedHeight", a_GetWordWrappedHeight}, {"RemoveTooltip", c_noop}, {"EnableTooltips", c_noop}, {"CloseCutScene", c_noop}, {"ClearUpdateBacklog", c_noop},
        {"CanShowTilePips", a_true}, {"SmoothScrolling", a_true}, {"Is3DAccelerated", a_true}, {"DoingCurtainTransition", a_false},
        {"ShowingConversationPanel", a_false}, {"ShowingStatsBook", a_false}, {"RegistryRead", a_RegistryRead}, {"RegistryWrite", c_noop}, {NULL, NULL}};
    add_methods("App", app_b);
    Value sx = table_gets(L->globals, "sexy");
    if (sx.t == T_TABLE) table_sets(L, sx.v.h, "GetOffsetRectFromImage", vcf(s_GetOffsetRectFromImage));
    /* the tooltip object: every method is a silent no-op until tooltips are drawn (not needed for the first battle) */
    static const char *const tip_stubs[] = {"SetDisplayDelay", "ClearText", "AddText", "SetXY", "SetActivationRegion", "SetShortText", "SetText", "SetArrowDir",
        "SetEnabled", "SetVisible", "Show", "Hide", "SetBounds", "SetActive", NULL};
    new_class("Tooltip", NULL, tip_stubs);
}
