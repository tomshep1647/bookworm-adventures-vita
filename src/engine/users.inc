/* users.inc - the users (T38), included by engine.c after reallyquit.inc (uses draw_nine, draw_button3, bm_text, opt_text_left, opt_blit_centred).
 *
 * The C++ main menu kept a users folder (exe strings: "users/<name>.bwa" (a wildcard), "users/%s.bwa") with one profile per user; the menu's "(Click here to change
 * users)" opens "SELECT A USER" (the owner's frame reference/native/User_menu.png) with NEW, DELETE, OK, CANCEL. The dialog lines (welcome, blank name,
 * all spaces, name taken) come from the exe at runtime: eng_text IDs user_welcome, user_blank, user_spaces, user_taken (tools/exe_text.py). Images: IMAGE_DIALOG, IMAGE_DIALOG_BUTTON, IMAGE_DIALOG_BANNER_NEWUSER,
 * IMAGE_DIALOG_USER_ENTRY. Measured on the frame (800x600): the box (ribbon x 205..595 from y 105, frame x 227..572 down to y 490), the title centred at
 * (400,130) in FONT_LARGE_OUTLINE (its width matches), the list x 252..546, y 180..380 (dark, a 1 px black border), rows 20 px, the selected one red with
 * the name in yellow FONT_MEDIUM_BOLD; buttons 148 wide at x 242 / 410, y 399 and 446.
 *
 * Ours (no frame of these yet, an open question): the New User dialog's layout (the banner, the welcome line wrapped, the entry box, OK / CANCEL, a problem
 * shown in red under the box); the delete question with YES / NO; at most 10 users (the rows the list shows; the exe's MaxProfiles default is not known);
 * the last user can be deleted (DELETE is live with one user in the frame); then New User comes up as "Welcome" (IMAGE_DIALOG_BANNER_WELCOME) and cannot be cancelled. Storage: eng_users_dir/users.txt lists the users and their files; a user's profile is our profile format in
 * user_<name in hex>.dat (the first user, made from the single-profile builds, keeps profile.dat). Text comes from the host's text entry (the Vita's
 * system keyboard): eng_text_input_hook / eng_text_take_hook. TODO(verify) everything marked ours against frames of the original. */
const char *eng_users_dir;
void (*eng_text_input_hook)(int on);
int (*eng_text_take_hook)(char *out, int outsz);
#define UM_MAX 10
#define UM_NAME 16
static struct { char name[UM_NAME + 1], file[64]; } g_um[UM_MAX];
static int g_um_n, g_um_cur = -1, g_um_loaded;
static char g_um_profile[600];                          /* eng_profile_file points here */
enum { UM_CLOSED, UM_SELECT, UM_NEW, UM_DELETE };
static int g_um_state, g_um_row, g_um_focus = -1, g_um_down = -1, g_um_switched;   /* focus: -1 the list, 0..3 NEW DELETE OK CANCEL (dialog buttons) */
static char g_um_entry[UM_NAME + 1], g_um_problem[160];
static int g_um_welcome;                                /* no user left: New User is "Welcome" and cannot be cancelled */
static unsigned g_um_ticks;                             /* frames, for the entry's blinking cursor */

static void um_path(char *out, size_t sz, const char *file) { snprintf(out, sz, "%s/%s", eng_users_dir ? eng_users_dir : ".", file); }
static void um_save(void) {
    if (!eng_users_dir) return;
    char p[600], t[620]; um_path(p, sizeof p, "users.txt"); snprintf(t, sizeof t, "%s.tmp", p);
    FILE *f = fopen(t, "w");
    if (!f) { eng_log("users: cannot write %s", t); return; }
    fprintf(f, "BWVITA-USERS 1\ncurrent\t%s\n", g_um_cur >= 0 ? g_um[g_um_cur].name : "");
    for (int i = 0; i < g_um_n; i++) fprintf(f, "%s\t%s\n", g_um[i].name, g_um[i].file);
    fclose(f);
    remove(p); rename(t, p);
}
static void um_set_profile(void) {
    if (g_um_cur < 0) return;
    um_path(g_um_profile, sizeof g_um_profile, g_um[g_um_cur].file);
}
/* the users list (eng_users_dir/users.txt); none yet: one user "Lex" with the single-profile builds' profile.dat (the owner's only user in the frame).
 * Sets eng_profile_file to the current user's; call before eng_boot. */
void eng_users_load(void) {
    g_um_loaded = 1; g_um_n = 0; g_um_cur = -1;
    if (!eng_users_dir) return;
    char p[600], line[200], cur[UM_NAME + 1] = ""; um_path(p, sizeof p, "users.txt");
    FILE *f = fopen(p, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *tab = strchr(line, '\t');
            if (!tab || !strncmp(line, "BWVITA-USERS", 12)) continue;
            *tab = 0;
            if (!strcmp(line, "current")) { snprintf(cur, sizeof cur, "%.16s", tab + 1); continue; }
            if (g_um_n < UM_MAX && line[0]) { snprintf(g_um[g_um_n].name, sizeof g_um[0].name, "%.16s", line); snprintf(g_um[g_um_n].file, sizeof g_um[0].file, "%.63s", tab + 1); g_um_n++; }
        }
        fclose(f);
    }
    if (!g_um_n) { snprintf(g_um[0].name, sizeof g_um[0].name, "Lex"); snprintf(g_um[0].file, sizeof g_um[0].file, "profile.dat"); g_um_n = 1; snprintf(cur, sizeof cur, "Lex"); }
    for (int i = 0; i < g_um_n; i++) if (!strcmp(g_um[i].name, cur)) g_um_cur = i;
    if (g_um_cur < 0) g_um_cur = 0;
    um_set_profile();
    eng_profile_file = g_um_profile;
    if (!f) um_save();
    eng_log("users: %d (current %s, profile %s)", g_um_n, g_um[g_um_cur].name, g_um_profile);
}
const char *eng_users_current_name(void) { return g_um_cur >= 0 ? g_um[g_um_cur].name : g_um_loaded ? "(Add A New User)" : "Lex"; }
int eng_users_take_switched(void) { int s = g_um_switched; g_um_switched = 0; return s; }
static int um_icmp(const char *a, const char *b) { for (; *a && *b; a++, b++) { int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b); if (x != y) return x - y; } return (unsigned char)*a - (unsigned char)*b; }
/* T38: the user's profile from now on: the current one written, the store emptied, the new one's file read (none: a new profile) */
static void um_switch(int i) {
    if (i < 0 || i >= g_um_n || i == g_um_cur) return;
    if (eng_profile_file) eng_profile_write();
    g_um_cur = i; um_set_profile(); eng_profile_file = g_um_profile;
    table_sets(L, L->registry, "profile_store", vtab(vm_newtable()));
    eng_profile_read();
    um_save();
    g_um_switched = 1;
    eng_log("users: now %s (profile %s)", g_um[i].name, g_um_profile);
}
static void um_text(int on) { if (eng_text_input_hook) eng_text_input_hook(on); }

int eng_users_active(void) { return g_um_state != UM_CLOSED; }
void eng_users_open(void) {
    if (!g_um_loaded) eng_users_load();
    g_um_state = UM_SELECT; g_um_row = g_um_cur < 0 ? 0 : g_um_cur; g_um_focus = -1; g_um_down = -1;
    eng_log("users: Select a user (%d)", g_um_n);
}
static void um_new_open(void) {
    if (g_um_n >= UM_MAX) { eng_log("users: the list is full (%d)", UM_MAX); return; }
    g_um_state = UM_NEW; g_um_entry[0] = 0; g_um_problem[0] = 0; g_um_focus = 2; g_um_down = -1;
    um_text(1);
    eng_log("users: New User");
}
static void um_new_ok(void) {
    const char *e = g_um_entry; int spaces = 1;
    for (const char *q = e; *q; q++) if (*q != ' ') spaces = 0;
    if (!e[0]) { snprintf(g_um_problem, sizeof g_um_problem, "%s", eng_text("user_blank", "Please enter a name.")); return; }
    if (spaces) { snprintf(g_um_problem, sizeof g_um_problem, "%s", eng_text("user_spaces", "A name needs more than spaces.")); return; }
    for (int i = 0; i < g_um_n; i++)
        if (!um_icmp(g_um[i].name, e)) {     /* the line has one %s for the name: spliced, never used as a format */
            const char *t = eng_text("user_taken", "The name \"%s\" is taken. Please choose another."), *ps = strstr(t, "%s");
            if (ps) snprintf(g_um_problem, sizeof g_um_problem, "%.*s%s%s", (int)(ps - t), t, e, ps + 2); else snprintf(g_um_problem, sizeof g_um_problem, "%s", t);
            return;
        }
    int k = g_um_n++;
    snprintf(g_um[k].name, sizeof g_um[0].name, "%s", e);
    char hex[2 * UM_NAME + 1]; int o = 0;
    for (const unsigned char *q = (const unsigned char *)e; *q && o < 2 * UM_NAME; q++) o += snprintf(hex + o, sizeof hex - (size_t)o, "%02x", *q);
    snprintf(g_um[k].file, sizeof g_um[0].file, "user_%s.dat", hex);
    um_text(0);
    eng_log("users: added %s (%s)", g_um[k].name, g_um[k].file);
    if (g_um_cur < 0) {                                          /* after Welcome: the new user is the user, with a new profile */
        g_um_cur = k; um_set_profile(); eng_profile_file = g_um_profile; g_um_welcome = 0; g_um_switched = 1;
        eng_profile_read();
        um_save(); g_um_state = UM_CLOSED;
        eng_log("users: now %s (profile %s)", g_um[k].name, g_um_profile);
        return;
    }
    um_save();
    g_um_state = UM_SELECT; g_um_row = k; g_um_focus = 2;      /* back to the list with the new user picked; OK uses it */
}
static void um_delete_yes(void) {
    int i = g_um_row;
    if (i < 0 || i >= g_um_n) return;
    char p[600]; um_path(p, sizeof p, g_um[i].file);
    int was_cur = i == g_um_cur;
    if (was_cur && g_um_n > 1) um_switch(i == 0 ? 1 : 0);     /* off the user first (its profile is written, then removed) */
    else if (was_cur) {                                          /* the last user: no profile until a new name is given */
        g_um_cur = -1; eng_profile_file = NULL;
        table_sets(L, L->registry, "profile_store", vtab(vm_newtable()));
    }
    remove(p);
    eng_log("users: deleted %s (%s)", g_um[i].name, g_um[i].file);
    for (int k = i; k < g_um_n - 1; k++) g_um[k] = g_um[k + 1];
    g_um_n--;
    if (g_um_cur > i) g_um_cur--;
    if (g_um_cur >= 0) { um_set_profile(); eng_profile_file = g_um_profile; }
    um_save();
    g_um_row = g_um_cur; g_um_state = UM_SELECT; g_um_focus = -1;
    if (!g_um_n) { g_um_welcome = 1; um_new_open(); eng_log("users: no user left: Welcome"); }
}
/* buttons of the current dialog: rects and labels */
static int um_buttons(int *x, int *y, int *w, const char **lab) {
    if (g_um_state == UM_SELECT) {
        static const char *const l[4] = {"NEW", "DELETE", "OK", "CANCEL"};
        for (int i = 0; i < 4; i++) { x[i] = i % 2 ? 410 : 242; y[i] = i < 2 ? 397 : 444; w[i] = 148; lab[i] = l[i]; }
        return 4;
    }
    static const char *const ln[2] = {"OK", "CANCEL"}, *const ld[2] = {"YES", "NO"};
    for (int i = 0; i < 2; i++) { x[i] = i ? 410 : 242; y[i] = 444; w[i] = 148; lab[i] = g_um_state == UM_NEW ? ln[i] : ld[i]; }
    return 2;
}
static int um_btn_enabled(int i) {
    if (g_um_state == UM_SELECT && i == 0) return g_um_n < UM_MAX;
    if (g_um_state == UM_SELECT && (i == 1 || i == 2)) return g_um_n > 0;
    if (g_um_state == UM_NEW && i == 1) return !g_um_welcome;
    return 1;
}
static void um_press(int i) {
    if (!um_btn_enabled(i)) return;
    if (g_um_state == UM_SELECT) {
        if (i == 0) um_new_open();
        else if (i == 1) { g_um_state = UM_DELETE; g_um_focus = 1; eng_log("users: delete %s? (ARE YOU SURE?)", g_um[g_um_row].name); }
        else if (i == 2) { um_switch(g_um_row); g_um_state = UM_CLOSED; eng_log("users: OK (%s)", g_um[g_um_cur].name); }
        else { g_um_state = UM_CLOSED; eng_log("users: CANCEL"); }
    } else if (g_um_state == UM_NEW) {
        if (i == 0) um_new_ok(); else if (!g_um_welcome) { um_text(0); g_um_state = UM_SELECT; g_um_focus = -1; eng_log("users: New User cancelled"); }
    } else {
        if (i == 0) um_delete_yes(); else { g_um_state = UM_SELECT; g_um_focus = 1; eng_log("users: not deleted"); }
    }
}
static int um_hit(int x, int y) {          /* 0.. buttons, 100 + row in the list, 200 the entry box, -1 nothing */
    int bx[4], by[4], bw[4]; const char *lab[4]; int n = um_buttons(bx, by, bw, lab);
    for (int i = 0; i < n; i++) if (x >= bx[i] && x < bx[i] + bw[i] && y >= by[i] && y < by[i] + 40) return i;
    if (g_um_state == UM_SELECT && x >= 252 && x < 546 && y >= 180 && y < 380) { int r = (y - 182) / 20; return r >= 0 && r < g_um_n ? 100 + r : -1; }
    if (g_um_state == UM_NEW && x >= 296 && x < 505 && y >= 310 && y < 347) return 200;
    return -1;
}
void eng_users_mouse(int x, int y, int down) {
    if (!g_um_state) return;
    if (x != GFX_TOUCH_NONE) { g_mx = x; g_my = y; }
    if (down == -1) return;
    int h = x == GFX_TOUCH_NONE ? g_um_down : um_hit(x, y);
    if (down == 1) { g_um_down = h; if (h >= 100 && h < 200) { g_um_row = h - 100; g_um_focus = -1; } return; }
    if (h >= 0 && h == g_um_down) {
        if (h < 100) um_press(h);
        else if (h == 200) { g_um_entry[0] = 0; um_text(1); }   /* the entry box: the keyboard again (it hands back the whole name: a new entry) */
    }
    g_um_down = -1;
}
void eng_users_key(int key) {
    if (!g_um_state) return;
    if (g_um_state == UM_NEW) {
        size_t l = strlen(g_um_entry);
        if (key == GFX_KEY_BACKSPACE) { if (l) g_um_entry[l - 1] = 0; return; }
        if (key == GFX_KEY_ENTER) { um_new_ok(); return; }
        if (key == GFX_KEY_SPACE || key == GFX_KEY_OTHER) return;      /* typing (the text arrives through eng_users_tick) */
        if (key == GFX_KEY_TRIANGLE) { g_um_entry[0] = 0; um_text(1); return; }   /* the keyboard again (a new entry) */
    }
    int bx[4], by[4], bw[4]; const char *lab[4]; int n = um_buttons(bx, by, bw, lab);
    switch (key) {
    case GFX_KEY_UP:
        if (g_um_state == UM_SELECT) { if (g_um_focus < 0) { if (g_um_row > 0) g_um_row--; } else if (g_um_focus >= 2) g_um_focus -= 2; else g_um_focus = -1; }
        break;
    case GFX_KEY_DOWN:
        if (g_um_state == UM_SELECT) { if (g_um_focus < 0) { if (g_um_row < g_um_n - 1) g_um_row++; else g_um_focus = 2; } else if (g_um_focus < 2) g_um_focus += 2; }
        break;
    case GFX_KEY_LEFT: case GFX_KEY_RIGHT:
        if (g_um_focus < 0) g_um_focus = 2;
        else g_um_focus = n == 4 ? (g_um_focus ^ 1) : !g_um_focus;
        break;
    case GFX_KEY_CROSS: case GFX_KEY_SPACE: case GFX_KEY_ENTER:
        um_press(g_um_focus < 0 ? 2 : g_um_focus);          /* on the list: OK */
        break;
    case GFX_KEY_SQUARE: if (g_um_state == UM_SELECT) um_press(0); break;        /* Square: NEW (ours) */
    case GFX_KEY_TRIANGLE: if (g_um_state == UM_SELECT) um_press(1); break;      /* Triangle: DELETE (ours) */
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: case GFX_KEY_BACKSPACE: um_press(g_um_state == UM_SELECT ? 3 : 1); break;   /* um_press skips a disabled button */
    default: break;
    }
}
void eng_users_tick(void) {               /* the typed text (the host's text entry) into the New User box; every frame */
    g_um_ticks++;
    if (g_um_state != UM_NEW || !eng_text_take_hook) return;
    char t[128]; int n = eng_text_take_hook(t, sizeof t);
    for (int i = 0; i < n; i++) {
        size_t l = strlen(g_um_entry);
        unsigned char c = (unsigned char)t[i];
        if (c < 32 || c == 127 || c == '\t' || c >= 128) continue;    /* printable ASCII (the game's fonts) */
        if (l < UM_NAME) { g_um_entry[l] = (char)c; g_um_entry[l + 1] = 0; }
    }
    if (n) g_um_problem[0] = 0;
}
/* a line wrapped to width w, centred, from y (line height lh) */
static int um_wrap(Painter *pt, const char *font, const char *s, int cx, int y, int w, int lh, Rgba col) {
    Value fv = global_v(font); EFont *f = fv.t == T_TABLE ? font_get(hidden_id(fv, "__font")) : NULL;
    if (!f) return y;
    char line[200]; const char *p = s;
    while (*p) {
        int n = 0, last_space = -1;
        while (p[n] && n < (int)sizeof line - 1) {
            if (p[n] == ' ') last_space = n;
            if (font_string_width_n(&f->font, p, n + 1) > w) break;
            n++;
        }
        if (p[n] && last_space > 0) n = last_space;
        memcpy(line, p, (size_t)n); line[n] = 0;
        bm_text(pt, font, line, cx, y, col);
        p += n; while (*p == ' ') p++;
        y += lh;
    }
    return y;
}
void eng_users_draw(struct Painter *pt) {
    if (!g_um_state) return;
    const Rgba ink = {26, 18, 8, 255};
    draw_nine(pt, "IMAGE_DIALOG", 192, 95, 415, 405);     /* the art's ~35 px margins: the frame lands on x 227..572 (the frame) */
    if (g_um_state == UM_SELECT) {
        bm_text(pt, "FONT_LARGE_OUTLINE", "SELECT A USER", 400, 130, (Rgba){255, 255, 255, 255});   /* white: the glyphs carry their own colours (black, light outline) */
        pt->fill(pt, 251, 179, 296, 202, (Rgba){0, 0, 0, 255});
        pt->fill(pt, 252, 180, 294, 200, (Rgba){38, 30, 12, 255});
        for (int i = 0; i < g_um_n; i++) {
            int y = 182 + i * 20;
            if (i == g_um_row) pt->fill(pt, 253, y, 292, 19, g_um_focus < 0 ? (Rgba){190, 0, 0, 255} : (Rgba){130, 20, 10, 255});
            bm_text(pt, "FONT_MEDIUM_BOLD", g_um[i].name, 400, y + 10, i == g_um_row ? (Rgba){255, 222, 0, 255} : (Rgba){230, 210, 160, 255});
        }
    } else if (g_um_state == UM_NEW) {
        opt_blit_centred(pt, g_um_welcome ? "IMAGE_DIALOG_BANNER_WELCOME" : "IMAGE_DIALOG_BANNER_NEWUSER", 400, 130);
        um_wrap(pt, "FONT_MEDIUM", eng_text("user_welcome", "Enter your name:"), 400, 200, 280, 18, ink);
        opt_blit_centred(pt, "IMAGE_DIALOG_USER_ENTRY", 400, 328);
        {   char shown[UM_NAME + 2]; snprintf(shown, sizeof shown, "%s%s", g_um_entry, (g_um_ticks / 30) & 1 ? "_" : "");
            bm_text(pt, "FONT_LARGE", shown, 400, 328, (Rgba){0, 0, 0, 255}); }
        if (g_um_problem[0]) um_wrap(pt, "FONT_MEDIUM", g_um_problem, 400, 366, 290, 16, (Rgba){180, 10, 10, 255});
    } else {
        bm_text(pt, "FONT_LARGE_OUTLINE", "ARE YOU SURE?", 400, 130, (Rgba){255, 255, 255, 255});
        char q[220]; snprintf(q, sizeof q, "Are you sure you wish to delete all saved game information for user \"%s\"? You can't undo this action.", g_um[g_um_row].name);
        um_wrap(pt, "FONT_MEDIUM", q, 400, 220, 280, 20, ink);
    }
    int bx[4], by[4], bw[4]; const char *lab[4]; int n = um_buttons(bx, by, bw, lab);
    for (int i = 0; i < n; i++) {
        int en = um_btn_enabled(i), over = i == g_um_focus || (g_mx >= bx[i] && g_mx < bx[i] + bw[i] && g_my >= by[i] && g_my < by[i] + 40);
        draw_button3(pt, "IMAGE_DIALOG_BUTTON", !en ? 3 : g_um_down == i ? 2 : over ? 1 : 0, bx[i], by[i], bw[i]);
        bm_text(pt, "FONT_LARGE_OUTLINE", lab[i], bx[i] + bw[i] / 2, by[i] + 20, en ? (Rgba){255, 255, 255, 255} : (Rgba){150, 150, 130, 255});
    }
}

int eng_tome_active(void);
int eng_dialog_open(void) { return eng_users_active() || eng_options_active() || eng_reallyquit_active() || eng_tome_active(); }   /* T38: any of the menu dialogs (the Tome too) */
