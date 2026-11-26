/* cutscene.inc - the Flash cutscenes (T47; included into engine.c after hut.inc). The exe played images/cutscenes/NAME.swf with flash.ocx (CutScene, FlashWidget
 * in its strings); ours are H.264 videos made from them on the PC (make cutscenes: tools/swfrender.c + ffmpeg, in the overlay next to a copy of the .swf, which
 * the scripts io.open() before they ask for it). The engine only hands the film to the host and runs the scripts' callback when it is over:
 *   gCApp:PlayCutScene(swf, callback, title, flag, flag): BookManager after a book's last chapter (BookN+1Intro.swf, "gBookManager:NextBookCutsceneDone") and at
 *   the end of Book 3 (Book3End.swf, "gBookManager:EndGameSWFComplete"). title is the book's iconified text (not drawn: TODO(verify) where the C++ showed it;
 *   the two flags (false, true at every call) are not used).
 *   The main menu's Adventure: main.NeedsIntroCutscene() (the profile's NeedsIntroCutscene, set when a book was finished and the app closed before its intro
 *   played) -> that film first (eng_intro_cutscene), then NeedsIntroCutscene = "". The exe also names images/cutscenes/intro.swf itself: ours plays it before a
 *   new profile's first adventure (no CurrentBook yet). TODO(verify) with the owner: when the original played it.
 *   gCApp:DoEndGame (BookManager after Book 3's summary): the exe's strings put it next to the credits (data/credits.xml, not built): ours returns to the main
 *   menu. TODO(verify). */
static struct { int pending; char swf[128], cb[96], title[128]; } g_cs;
static int a_PlayCutScene(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *swf = str_arg(a, n, 1), *cb = str_arg(a, n, 2), *title = str_arg(a, n, 3);
    snprintf(g_cs.swf, sizeof g_cs.swf, "%s", swf ? swf : ""); snprintf(g_cs.cb, sizeof g_cs.cb, "%s", cb ? cb : ""); snprintf(g_cs.title, sizeof g_cs.title, "%s", title ? title : "");
    g_cs.pending = 1;
    eng_log("cutscene: PlayCutScene(%s, then %s)", g_cs.swf, g_cs.cb[0] ? g_cs.cb : "nothing");
    return 0;
}
static int credits_start(void);
/* the host: a film to play now (once); its path in the game's terms (images/cutscenes/NAME.swf) */
int eng_cutscene_take(char *swf, int n) { if (!g_cs.pending) return 0; g_cs.pending = 0; snprintf(swf, (size_t)n, "%s", g_cs.swf); return 1; }
int eng_cutscene_pending(void) { return g_cs.pending; }
void eng_cutscene_done(void) {                       /* the host: the film is over (or skipped): the scripts' callback */
    char cb[96]; snprintf(cb, sizeof cb, "%s", g_cs.cb); g_cs.cb[0] = 0;
    eng_log("cutscene: over%s%s", cb[0] ? ", then " : "", cb);
    if (cb[0]) call_named(cb, NULL, 0);
}
static int a_DoEndGame(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    eng_log("cutscene: DoEndGame (the game is finished): the credits (T36), then the main menu");
    if (credits_start() != 0) quit_to_main_menu("the end of the game (no credits)");
    return 0;
}
/* the main menu's Adventure: a film owed before the battle (the profile's NeedsIntroCutscene, or intro.swf for a new adventure); cleared as it is handed over */
int eng_intro_cutscene(char *swf, int n) {
    Value v = NILV;
    if (eng_call("main.NeedsIntroCutscene", &v) == 0 && v.t == T_BOOL && v.v.b) {
        Value s = table_gets(store(), "NeedsIntroCutscene");
        if (s.t == T_STR && s.v.s->len > 0) {
            snprintf(swf, (size_t)n, "%s", s.v.s->s);
            table_sets(L, store(), "NeedsIntroCutscene", vstr(vm_cstr("")));
            eng_log("cutscene: the profile's NeedsIntroCutscene: %s", swf);
            return 1;
        }
    }
    Value cb = table_gets(store(), "CurrentBook"), seen = table_gets(store(), "SeenIntroSWF");
    if (cb.t == T_NIL && seen.t == T_NIL) {
        table_sets(L, store(), "SeenIntroSWF", vbool(1));
        snprintf(swf, (size_t)n, "images/cutscenes/intro.swf");
        eng_log("cutscene: a new adventure: images/cutscenes/intro.swf");
        return 1;
    }
    return 0;
}
static void cutscene_register(void) {
    static const Reg app_m[] = {{"PlayCutScene", a_PlayCutScene}, {"DoEndGame", a_DoEndGame}, {NULL, NULL}};
    add_methods("App", app_m);
}
