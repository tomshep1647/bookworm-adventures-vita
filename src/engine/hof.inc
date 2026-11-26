/* hof.inc - the Hall of Fame (T46; included into engine.c after cutscene.inc). C++ in the original (class Sexy::HallOfFame; no script draws it).
 * Evidence: the owner's frames reference/native/Hall of Fame/{Adventure,Arena,MiniGame}HOF.png (800x600), data/hof_{adventure,arena,mg}.xml (the layout), and the
 * exe (the owner allows reading it; the real program is a second PE inside BookwormAdventures.exe, at file offset 0x911a1; addresses below are in it):
 *  - Top 10 Words: every user's profile TopWordsEverSpelled ({mValue = the length, mWord}) with ten defaults (0x460f20: ROBOTS/Architekt 6, CRAZY/Ticus,
 *    VEGAN/Isaac, CIVET/MikeR, NEURO/Andrea, GAMES/PopCap, PANTS/Shawn 5, SPAZ/Tommy 4, MAC/Chad, TOP/Sukhtek 3), longest first.
 *  - Power Rating: per user (0x462b00) power = (int)(avg * 100 + XPLevel - 10 * TotalDeaths), avg = the mean length of WordLengthsEverSpelled ({mLength,
 *    mFreq}, lengths below 17), XPLevel 1 and TotalDeaths 0 when missing; written back as the profile's HOFPower. Defaults (0x4624c0): Tysen 600, Julie 550,
 *    Tessa 500, Dan 450, Esmo 400, Justin 350, Komai 300, Sara 200, Steve 100, Russ 0. The grade (0x463050): IMAGE_HOF_POWER_RATING cel 0 below 100, 1 below
 *    200, 2 below 300, then one cel per 50 up to 11 at 700 and over (F F+ D D+ C C+ B B+ A A+ A++ A+++). The owner's frame agrees (Tysen A+, Komai D+).
 *  - Arena (the owner: the arena itself is left out; the page shows what the profiles hold): Boss Achievement TM_Top10Times ({mTime in 1/100 s, mStage}) with
 *    defaults Bill 120000/11, Steve 102000/10, Walter 89000/9, Matt 72000/8, Rich 60000/7, Ben 39000/5, Brian 30000/4, Jason 21000/3, John 12000/2,
 *    Shanon 6000/1; the boss from main.GetArenaBossNameFromStageNum / GetArenaImageStrFromStageNum / GetArenaCelFromStageNum. Skill Rating TM_Top10Bonuses
 *    ({mXP, mNumBonuses}) with defaults DRoberts 100/5, Dave Haas 90/2, James 80/0, Kathy 70/1, Hans 60/6, Rachael 50/2, Charlie 40/1, Dennis 30/0,
 *    Nick 20/4, Chako 10/3.
 *  - Mini-games: per MINIGAME_REG_TABLE entry (mBannerImage, mClass) the users' Best<Class>Score ({mScore, mWords}, the scripts keep 10) with ten "Adventurer"
 *    defaults (1000..100 by 100, words 5 5 4 4 3 3 2 2 1 1, the owner's frame).
 * After a game from the hut (gCApp:DoHighScoreScreenFromMG) the Mini-Games page comes up with Main Menu and Play Again (the layout's MultiMMBtn / MultiPlayBtn).
 * Ours, TODO(verify): the order of equal entries (users in the users list order, then the defaults); the arena's sort (stage, then time); the tab cels
 * (0 the page shown, 1 the others, 2 under the pointer or the pad); Main Menu after a game goes to the main menu (not the hut); the newest score is not marked;
 * the pad (Left/Right along a row, Up/Down between the tabs and the buttons, L/R the pages, Cross, Circle = Main Menu). */
#define HOF_N 10
#define HOF_CAND 160
typedef struct { char name[24], text[40], img[48]; int v, v2, cel; } HofRow;
static struct {
    int open, tab, focus, down, picked, after, ngames;
    char after_cls[32];
    HofRow words[HOF_N], power[HOF_N], boss[HOF_N], skill[HOF_N], mg[3][HOF_N];
    int nwords, npower, nboss, nskill, nmg[3];
    char mg_cls[3][32], mg_banner[3][48];
} g_hof;
enum { HOF_TAB_ADV, HOF_TAB_ARENA, HOF_TAB_MG, HOF_BTN_MENU = 10, HOF_BTN_AGAIN = 11 };
int eng_hof_active(void) { return g_hof.open; }

/* the candidates, sorted (stable) by v then v2, the best HOF_N kept */
static void hof_top(HofRow *cand, int n, HofRow *out, int *nout, int by_v2_too) {
    for (int i = 1; i < n; i++) {
        HofRow t = cand[i]; int j = i - 1;
        while (j >= 0 && (cand[j].v < t.v || (by_v2_too && cand[j].v == t.v && cand[j].v2 < t.v2))) { cand[j + 1] = cand[j]; j--; }
        cand[j + 1] = t;
    }
    *nout = n < HOF_N ? n : HOF_N;
    memcpy(out, cand, sizeof(HofRow) * (size_t)*nout);
}
static int hof_num(Value t, const char *k, int def) { Value v = t.t == T_TABLE ? table_gets(t.v.h, k) : NILV; return v.t == T_NUM ? (int)v.v.n : def; }
static int hof_power(Value prof) {                    /* the exe's formula (see the top) */
    Value wl = table_gets(prof.v.h, "WordLengthsEverSpelled");
    long long cnt[17] = {0}, total = 0, weighted = 0;
    for (int i = 0; wl.t == T_TABLE && i < table_len(wl.v.h); i++) {
        Value e = table_get(wl.v.h, vnum(i));
        int len = hof_num(e, "mLength", -1), f = hof_num(e, "mFreq", 0);
        if (len >= 0 && len < 17) cnt[len] += f;
        total += f;
    }
    for (int i = 0; i < 17; i++) weighted += cnt[i] * i;
    double avg = total ? (double)weighted / (double)total : 0;
    return (int)(avg * 100.0 + hof_num(prof, "XPLevel", 1) - 10 * hof_num(prof, "TotalDeaths", 0));
}
static int hof_grade(int p) { return p < 100 ? 0 : p < 200 ? 1 : p < 300 ? 2 : p >= 700 ? 11 : 3 + (p - 300) / 50; }
/* a user's profile: the current one is the live store; the others are read from their files (users.inc) */
static Value hof_user_profile(int i) {
    if (i == g_um_cur || g_um_n == 0) return vtab(store());
    char path[600]; um_path(path, sizeof path, g_um[i].file);
    FILE *f = fopen(path, "rb");
    if (!f) return NILV;
    size_t cap = 1 << 14, len = 0; char *d = (char *)malloc(cap);
    for (;;) {
        if (!d) break;
        if (len == cap) { char *nd = (char *)realloc(d, cap * 2); if (!nd) { free(d); d = NULL; break; } d = nd; cap *= 2; }
        size_t r = fread(d + len, 1, cap - len, f);
        if (r == 0) break;
        len += r;
    }
    fclose(f);
    size_t ml = sizeof PROF_MAGIC - 1;
    Value v = NILV;
    if (d && len >= ml && memcmp(d, PROF_MAGIC, ml) == 0) {
        const char *p = d + ml;
        table_sets(L, L->registry, "eng_pv_keep", vtab(vm_newtable()));
        if (pv_undump(&p, d + len, &v, 0) != 0 || v.t != T_TABLE) v = NILV;
        table_sets(L, L->registry, "eng_pv_keep", NILV);
        table_sets(L, L->registry, "eng_hof_prof", v);           /* rooted while it is read */
    }
    free(d);
    return v;
}
static void hof_set(HofRow *r, const char *name, const char *text, int v, int v2) {
    memset(r, 0, sizeof *r);
    snprintf(r->name, sizeof r->name, "%.23s", name); snprintf(r->text, sizeof r->text, "%.39s", text ? text : ""); r->v = v; r->v2 = v2;
}
static void hof_collect(void) {
    static HofRow cw[HOF_CAND], cp[HOF_CAND], cb[HOF_CAND], cs[HOF_CAND], cm[3][HOF_CAND];
    int nw = 0, np = 0, nb = 0, ns = 0, nm[3] = {0, 0, 0};
    Value reg_t = global_v("MINIGAME_REG_TABLE");
    g_hof.ngames = 0;
    for (int k = 0; reg_t.t == T_TABLE && k < table_len(reg_t.v.h) && g_hof.ngames < 3; k++) {
        Value e = table_get(reg_t.v.h, vnum(k)), c = idx_get(e, "mClass"), b = idx_get(e, "mBannerImage");
        if (c.t != T_STR) continue;
        snprintf(g_hof.mg_cls[g_hof.ngames], sizeof g_hof.mg_cls[0], "%s", c.v.s->s);
        snprintf(g_hof.mg_banner[g_hof.ngames], sizeof g_hof.mg_banner[0], "%s", b.t == T_STR ? b.v.s->s : "");
        g_hof.ngames++;
    }
    int nusers = g_um_n > 0 ? g_um_n : 1;
    for (int u = 0; u < nusers; u++) {
        Value p = hof_user_profile(u);
        if (p.t != T_TABLE) continue;
        const char *name = g_um_n > 0 ? g_um[u].name : "Lex";
        Value tw = table_gets(p.v.h, "TopWordsEverSpelled");
        for (int i = 0; tw.t == T_TABLE && i < table_len(tw.v.h) && nw < HOF_CAND; i++) {
            Value e = table_get(tw.v.h, vnum(i)), w = idx_get(e, "mWord");
            if (w.t == T_STR) hof_set(&cw[nw++], name, w.v.s->s, hof_num(e, "mValue", 0), 0);
        }
        int pw = hof_power(p);
        if (u == g_um_cur || g_um_n == 0) {          /* the exe writes the user's HOFPower */
            table_sets(L, store(), "HOFPower", vnum(pw));
            eng_log("hof: %s's power rating %d (grade cel %d)", name, pw, hof_grade(pw));
        }
        if (np < HOF_CAND) hof_set(&cp[np++], name, NULL, pw, 0);
        Value tt = table_gets(p.v.h, "TM_Top10Times");
        for (int i = 0; tt.t == T_TABLE && i < table_len(tt.v.h) && nb < HOF_CAND; i++) { Value e = table_get(tt.v.h, vnum(i)); hof_set(&cb[nb++], name, NULL, hof_num(e, "mStage", 0), hof_num(e, "mTime", 0)); }
        Value tb = table_gets(p.v.h, "TM_Top10Bonuses");
        for (int i = 0; tb.t == T_TABLE && i < table_len(tb.v.h) && ns < HOF_CAND; i++) { Value e = table_get(tb.v.h, vnum(i)); hof_set(&cs[ns++], name, NULL, hof_num(e, "mXP", 0), hof_num(e, "mNumBonuses", 0)); }
        for (int g = 0; g < g_hof.ngames; g++) {
            char key[64]; snprintf(key, sizeof key, "Best%sScore", g_hof.mg_cls[g]);
            Value bs = table_gets(p.v.h, key);
            for (int i = 0; bs.t == T_TABLE && i < table_len(bs.v.h) && nm[g] < HOF_CAND; i++) { Value e = table_get(bs.v.h, vnum(i)); hof_set(&cm[g][nm[g]++], name, NULL, hof_num(e, "mScore", 0), hof_num(e, "mWords", 0)); }
        }
    }
    table_sets(L, L->registry, "eng_hof_prof", NILV);
    static const struct { const char *w, *n; } dw[] = {{"ROBOTS", "Architekt"}, {"CRAZY", "Ticus"}, {"VEGAN", "Isaac"}, {"CIVET", "MikeR"}, {"NEURO", "Andrea"},
        {"GAMES", "PopCap"}, {"PANTS", "Shawn"}, {"SPAZ", "Tommy"}, {"MAC", "Chad"}, {"TOP", "Sukhtek"}};
    for (int i = 0; i < 10 && nw < HOF_CAND; i++) hof_set(&cw[nw++], dw[i].n, dw[i].w, (int)strlen(dw[i].w), 0);
    static const char *const dp[] = {"Tysen", "Julie", "Tessa", "Dan", "Esmo", "Justin", "Komai", "Sara", "Steve", "Russ"};
    static const int dpv[] = {600, 550, 500, 450, 400, 350, 300, 200, 100, 0};
    for (int i = 0; i < 10 && np < HOF_CAND; i++) hof_set(&cp[np++], dp[i], NULL, dpv[i], 0);
    static const char *const db[] = {"Bill", "Steve", "Walter", "Matt", "Rich", "Ben", "Brian", "Jason", "John", "Shanon"};
    static const int dbt[] = {120000, 102000, 89000, 72000, 60000, 39000, 30000, 21000, 12000, 6000}, dbs[] = {11, 10, 9, 8, 7, 5, 4, 3, 2, 1};
    for (int i = 0; i < 10 && nb < HOF_CAND; i++) hof_set(&cb[nb++], db[i], NULL, dbs[i], dbt[i]);
    static const char *const ds[] = {"DRoberts", "Dave Haas", "James", "Kathy", "Hans", "Rachael", "Charlie", "Dennis", "Nick", "Chako"};
    static const int dsx[] = {100, 90, 80, 70, 60, 50, 40, 30, 20, 10}, dsb[] = {5, 2, 0, 1, 6, 2, 1, 0, 4, 3};
    for (int i = 0; i < 10 && ns < HOF_CAND; i++) hof_set(&cs[ns++], ds[i], NULL, dsx[i], dsb[i]);
    for (int g = 0; g < g_hof.ngames; g++) for (int i = 0; i < 10 && nm[g] < HOF_CAND; i++) hof_set(&cm[g][nm[g]++], "Adventurer", NULL, 1000 - 100 * i, 5 - i / 2);
    hof_top(cw, nw, g_hof.words, &g_hof.nwords, 0);
    hof_top(cp, np, g_hof.power, &g_hof.npower, 0);
    for (int i = 0; i < g_hof.npower; i++) g_hof.power[i].cel = hof_grade(g_hof.power[i].v);
    hof_top(cb, nb, g_hof.boss, &g_hof.nboss, 1);
    hof_top(cs, ns, g_hof.skill, &g_hof.nskill, 0);
    for (int g = 0; g < g_hof.ngames; g++) hof_top(cm[g], nm[g], g_hof.mg[g], &g_hof.nmg[g], 0);
    /* the arena's bosses: their names and map icons from the scripts (Lua runs here: the rows are plain C by now) */
    Value mainv = global_v("main");
    for (int i = 0; i < g_hof.nboss; i++) {
        HofRow *r = &g_hof.boss[i]; Value st = vnum(r->v), o = NILV;
        Value fn = idx_get(mainv, "GetArenaBossNameFromStageNum");
        if ((fn.t == T_LFUNC || fn.t == T_CFUNC) && call_fn("main.GetArenaBossNameFromStageNum", fn, &st, 1, &o) > 0 && o.t == T_STR) snprintf(r->text, sizeof r->text, "%s", o.v.s->s);
        fn = idx_get(mainv, "GetArenaImageStrFromStageNum"); o = NILV;
        if ((fn.t == T_LFUNC || fn.t == T_CFUNC) && call_fn("main.GetArenaImageStrFromStageNum", fn, &st, 1, &o) > 0 && o.t == T_STR) snprintf(r->img, sizeof r->img, "%s", o.v.s->s);
        fn = idx_get(mainv, "GetArenaCelFromStageNum"); o = NILV;
        if ((fn.t == T_LFUNC || fn.t == T_CFUNC) && call_fn("main.GetArenaCelFromStageNum", fn, &st, 1, &o) > 0 && o.t == T_NUM) r->cel = (int)o.v.n;
    }
    eng_log("hof: %d top words (first %s %s), %d power ratings (first %s %d), %d mini-games", g_hof.nwords, g_hof.nwords ? g_hof.words[0].name : "-",
            g_hof.nwords ? g_hof.words[0].text : "-", g_hof.npower, g_hof.npower ? g_hof.power[0].name : "-", g_hof.npower ? g_hof.power[0].v : 0, g_hof.ngames);
}
int eng_hof_open(void) {
    memset(&g_hof, 0, sizeof g_hof);
    hof_collect();
    g_hof.open = 1; g_hof.tab = HOF_TAB_ADV; g_hof.focus = HOF_TAB_ADV; g_hof.down = -1;
    eng_log("hof: open (the Adventure page)");
    return 0;
}
int eng_hof_after_game(void) {                        /* gCApp:DoHighScoreScreenFromMG's page: the Mini-Games page with Play Again */
    char cls[32]; snprintf(cls, sizeof cls, "%s", g_hof_after_cls); g_hof_after_cls[0] = 0;
    eng_hof_open();
    g_hof.after = 1; snprintf(g_hof.after_cls, sizeof g_hof.after_cls, "%s", cls);
    g_hof.tab = HOF_TAB_MG; g_hof.focus = HOF_BTN_AGAIN;
    eng_log("hof: after %s: the Mini-Games page, Main Menu / Play Again", cls[0] ? cls : "?");
    return 0;
}
int eng_hof_picked(void) { int p = g_hof.picked; g_hof.picked = 0; return p; }

/* ---- drawing: measured on the owner's frames (800x600). Rows: text baselines 258 + 25 i (the panel's stripes); names in orange, words and times in
 * gold-brown, the power and skill names in blue, column heads in green. ---- */
#define HOF_PX 44
#define HOF_PY 145
#define HOF_FONT "FONT_MEDIUM_BOLD"
static const Rgba HOF_ORANGE = {219, 140, 0, 255}, HOF_BROWN = {160, 101, 1, 255}, HOF_BLUE = {51, 130, 179, 255}, HOF_GREEN = {1, 160, 20, 255}, HOF_BLACK = {0, 0, 0, 255};
static int hof_text(Painter *pt, const char *font, const char *s, int x, int base, int align, Rgba col) {   /* align: -1 left, 0 centre, 1 right; the width */
    EFont *f = sd_font(font);
    if (!f || !s) return 0;
    int w = font_string_width(&f->font, s);
    PTextCtx t = {pt, col, g_man.res[f->res].id, &f->font};
    font_draw(&f->font, s, align < 0 ? x : align == 0 ? x - w / 2 : x - w, base, ptext_blit, &t);
    return w;
}
static void hof_btn_rect(int b, int *x, int *y, int *w, int *h) {
    *w = 244; *h = 52; *y = 530;
    *x = b == HOF_BTN_AGAIN ? 435 : g_hof.after ? 105 : 278;
}
static void hof_tab_rect(int t, int *x, int *y, int *w, int *h) { *x = 70 + 220 * t; *y = 97; *w = 220; *h = 49; }
static int hof_hit(int x, int y) {
    for (int t = 0; t < 3; t++) { int bx, by, bw, bh; hof_tab_rect(t, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return t; }
    for (int b = HOF_BTN_MENU; b <= (g_hof.after ? HOF_BTN_AGAIN : HOF_BTN_MENU); b++) { int bx, by, bw, bh; hof_btn_rect(b, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return b; }
    return -1;
}
static int hof_over(int item) {
    int x, y, w, h;
    if (item < 3) hof_tab_rect(item, &x, &y, &w, &h); else hof_btn_rect(item, &x, &y, &w, &h);
    return g_hof.focus == item || (g_mx >= x && g_mx < x + w && g_my >= y && g_my < y + h);
}
static void hof_blit(Painter *pt, const char *id, int x, int y) { const Image *im = eng_image(id, NULL, NULL); if (im) pt->blit(pt, id, im, 0, 0, im->w, im->h, x, y, NULL); }
static void hof_time(char *out, size_t n, int cs) { int s = cs / 100; snprintf(out, n, "(%d:%02d:%02d)", s / 3600, s / 60 % 60, s % 60); }
void eng_hof_draw(Painter *pt) {
    if (!g_hof.open || !pt) return;
    hof_blit(pt, "IMAGE_HOF_BG", 0, 0);
    hof_blit(pt, g_hof.tab == HOF_TAB_MG ? "IMAGE_HOF_PANEL_3" : "IMAGE_HOF_PANEL_2", HOF_PX, HOF_PY);
    static const char *const tabs[3] = {"IMAGE_HOF_TAB_ADVENTURE", "IMAGE_HOF_TAB_ARENA", "IMAGE_HOF_TAB_MINIGAMES"};
    for (int t = 0; t < 3; t++) { int x, y, w, h; hof_tab_rect(t, &x, &y, &w, &h); draw_cel(pt, tabs[t], t == g_hof.tab ? 0 : g_hof.down == t ? 3 : hof_over(t) ? 2 : 1, x, y); }
    char buf[64];
    if (g_hof.tab == HOF_TAB_ADV || g_hof.tab == HOF_TAB_ARENA) {
        int adv = g_hof.tab == HOF_TAB_ADV;
        const char *b1 = adv ? "IMAGE_HOF_BANNER_TOP_10" : "IMAGE_HOF_BANNER_BOSS";
        const Image *bi = eng_image(b1, NULL, NULL);
        if (bi) hof_blit(pt, b1, HOF_PX + 22 + (434 - bi->w) / 2, HOF_PY + 28);
        hof_blit(pt, adv ? "IMAGE_HOF_BANNER_LEX_POWER" : "IMAGE_HOF_BANNER_LEX_SKILL", HOF_PX + 465, HOF_PY + 12);
        for (int i = 0; i < HOF_N; i++) {
            int base = adv ? 257 + 25 * i : 256 + 25 * i;
            if (adv && i < g_hof.nwords) { hof_text(pt, HOF_FONT, g_hof.words[i].name, 77, base, -1, HOF_ORANGE); hof_text(pt, HOF_FONT, g_hof.words[i].text, 492, base, 1, HOF_BROWN); }
            if (adv && i < g_hof.npower) { hof_text(pt, HOF_FONT, g_hof.power[i].name, 528, base, -1, HOF_BLUE); draw_cel(pt, "IMAGE_HOF_POWER_RATING", g_hof.power[i].cel, 681, base - 18); }
            if (!adv && i < g_hof.nboss) {
                HofRow *r = &g_hof.boss[i];
                hof_text(pt, HOF_FONT, r->name, 74, base, -1, HOF_ORANGE);
                hof_time(buf, sizeof buf, r->v2);
                int tw = hof_text(pt, HOF_FONT, buf, 471, base, 1, HOF_BROWN);
                hof_text(pt, HOF_FONT, r->text, 471 - tw - 4, base, 1, HOF_BLACK);
                if (r->img[0]) {                       /* the boss's map icon, shrunk to the row */
                    int cols = 1, rows = 1; const Image *im = eng_image(r->img, &cols, &rows);
                    if (im && cols > 0 && pt->draw_quad) {
                        int cw = im->w / cols, ch = im->h / rows;
                        GfxQuad q; memset(&q, 0, sizeof q);
                        q.sx = (r->cel % cols) * cw; q.sy = (r->cel / cols) * ch; q.sw = cw; q.sh = ch;
                        q.dx = 477; q.dy = (float)(base - 15); q.dw = 20; q.dh = 20; q.r = q.g = q.b = q.a = 255; q.blend = GFX_BLEND_ALPHA;
                        pt->draw_quad(pt, r->img, im, &q);
                    }
                }
            }
            if (!adv && i < g_hof.nskill) {
                HofRow *r = &g_hof.skill[i];
                hof_text(pt, HOF_FONT, r->name, 529, base, -1, HOF_BLUE);
                snprintf(buf, sizeof buf, "%d", r->v); hof_text(pt, HOF_FONT, buf, 674, base, 1, HOF_BLACK);
                const Image *tk = eng_image("IMAGE_TM_LEVELUP_TOKEN", NULL, NULL);
                if (tk) pt->blit(pt, "IMAGE_TM_LEVELUP_TOKEN", tk, 0, 0, tk->w, tk->h, 693 - tk->w / 2, base - 5 - tk->h / 2, NULL);
                snprintf(buf, sizeof buf, "%d", r->v2); hof_text(pt, HOF_FONT, buf, 719, base, 0, HOF_BLACK);
            }
        }
        if (!adv) { hof_text(pt, "FONT_SMALL", "Score", 673, 235, 1, HOF_GREEN); hof_text(pt, "FONT_SMALL", "Bonuses", 707, 235, 0, HOF_GREEN); }
    } else {
        for (int g = 0; g < g_hof.ngames; g++) {
            int x0 = 65 + 229 * g;
            if (g_hof.mg_banner[g][0]) hof_blit(pt, g_hof.mg_banner[g], HOF_PX + 8 + 229 * g, HOF_PY + 28);
            for (int k = 0; k < 2; k++) {              /* drawn twice over itself: the heavier look of the owner's frame (TODO(verify) the font) */
                hof_text(pt, "FONT_SMALL", "score", 224 + 229 * g, 238, 1, HOF_GREEN);
                hof_text(pt, "FONT_SMALL", "words", 259 + 229 * g, 238, 0, HOF_GREEN);
            }
            for (int i = 0; i < g_hof.nmg[g]; i++) {
                int base = 260 + 25 * i;
                hof_text(pt, HOF_FONT, g_hof.mg[g][i].name, x0, base, -1, HOF_ORANGE);
                snprintf(buf, sizeof buf, "%d", g_hof.mg[g][i].v); hof_text(pt, HOF_FONT, buf, 222 + 229 * g, base, 1, HOF_BROWN);
                snprintf(buf, sizeof buf, "%d", g_hof.mg[g][i].v2); hof_text(pt, HOF_FONT, buf, 260 + 229 * g, base, 0, HOF_BROWN);
            }
        }
    }
    for (int b = HOF_BTN_MENU; b <= (g_hof.after ? HOF_BTN_AGAIN : HOF_BTN_MENU); b++) {
        int x, y, w, h; hof_btn_rect(b, &x, &y, &w, &h);
        draw_cel(pt, b == HOF_BTN_AGAIN ? "IMAGE_HOF_BTN_PLAYAGAIN" : "IMAGE_HOF_BTN_MAINMENU", g_hof.down == b ? 2 : hof_over(b) ? 1 : 0, x, y);
    }
}
static void hof_activate(int item) {
    if (item >= 0 && item < 3) { if (g_hof.tab != item) eng_log("hof: the %s page", item == 0 ? "Adventure" : item == 1 ? "Arena" : "Mini-Games"); g_hof.tab = item; return; }
    if (item == HOF_BTN_MENU) { eng_log("hof: Main Menu"); g_hof.open = 0; return; }
    if (item == HOF_BTN_AGAIN && g_hof.after_cls[0]) {
        snprintf(g_unlocked_class, sizeof g_unlocked_class, "%s", g_hof.after_cls);
        g_hof.picked = 1; g_hof.open = 0;
        eng_log("hof: Play Again (%s: the curtain closes, a fresh engine runs it in unlocked mode)", g_unlocked_class);
    }
}
void eng_hof_mouse(int x, int y, int down) {
    g_mx = x; g_my = y;
    if (down < 0) return;
    int i = hof_hit(x, y);
    if (down) { g_hof.down = i; return; }
    if (i >= 0 && i == g_hof.down) hof_activate(i);
    g_hof.down = -1;
}
void eng_hof_key(int key) {
    int f = g_hof.focus, row_btn = f >= HOF_BTN_MENU;
    switch (key) {
    case GFX_KEY_LEFT: if (!row_btn) { f = (f + 2) % 3; hof_activate(f); } else if (g_hof.after) f = f == HOF_BTN_AGAIN ? HOF_BTN_MENU : HOF_BTN_AGAIN; break;
    case GFX_KEY_RIGHT: if (!row_btn) { f = (f + 1) % 3; hof_activate(f); } else if (g_hof.after) f = f == HOF_BTN_AGAIN ? HOF_BTN_MENU : HOF_BTN_AGAIN; break;
    case GFX_KEY_L: hof_activate((g_hof.tab + 2) % 3); if (!row_btn) f = g_hof.tab; break;
    case GFX_KEY_R: hof_activate((g_hof.tab + 1) % 3); if (!row_btn) f = g_hof.tab; break;
    case GFX_KEY_UP: if (row_btn) f = g_hof.tab; break;
    case GFX_KEY_DOWN: if (!row_btn) f = g_hof.after ? HOF_BTN_AGAIN : HOF_BTN_MENU; break;
    case GFX_KEY_CROSS: case GFX_KEY_ENTER: case GFX_KEY_SPACE: hof_activate(f); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: hof_activate(HOF_BTN_MENU); break;
    default: break;
    }
    g_hof.focus = f;
}
