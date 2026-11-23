/* reallyquit.inc - "Really Quit?" over the main menu (T37), included by engine.c after options.inc (uses draw_nine, draw_button3, bm_text, opt_blit_centred).
 *
 * The C++ main menu's quit dialog. Evidence: the owner's frame reference/native/quit.png; the exe string "Quit? Can you really say no to such an adorable
 * face?"; images IMAGE_MM_REALLY_QUIT_WEEPY (the crying Lex, 294x293) and IMAGE_MM_REALLY_QUIT_BANNER ("Really Quit?", 173x72). The buttons read "Quit" and
 * "Play!" in the frame (too short for the string dump). Measured on the frame (800x600): the menu dimmed behind; Lex centred at x 400 from y ~28, the box over
 * his lower half; the box (IMAGE_DIALOG, nine-sliced) with its ribbon at y ~318..495; the banner centred at (407,345); the line centred at (412,415); buttons
 * (IMAGE_DIALOG_BUTTON) 165 wide at x 245 and 417, y 454. TODO(verify): the dimming amount, the font (FONT_LARGE here), the exact box size.
 * Quit -> the host plays "Don't leave me!" and quits when it ends (the owner, T30); Play! (or Circle) closes it. The pad starts on Play! (ours: the safe one). */
static int g_rq_open, g_rq_sel = 1, g_rq_down = -1, g_rq_quit;
int eng_reallyquit_active(void) { return g_rq_open; }
int eng_reallyquit_take_quit(void) { int q = g_rq_quit; g_rq_quit = 0; return q; }
void eng_reallyquit_open(void) { g_rq_open = 1; g_rq_sel = 1; g_rq_down = -1; g_rq_quit = 0; eng_log("really quit: open"); }
static void rq_button_rect(int i, int *x, int *y, int *w, int *h) { *w = 165; *h = 40; *y = 454; *x = i == 0 ? 245 : 417; }
static void rq_activate(int i) {
    g_rq_open = 0;
    if (i == 0) { g_rq_quit = 1; eng_log("really quit: Quit"); }
    else eng_log("really quit: Play! (back to the menu)");
}
static int rq_hit(int x, int y) {
    for (int i = 0; i < 2; i++) { int bx, by, bw, bh; rq_button_rect(i, &bx, &by, &bw, &bh); if (x >= bx && x < bx + bw && y >= by && y < by + bh) return i; }
    return -1;
}
void eng_reallyquit_mouse(int x, int y, int down) {         /* down: 1 press, 0 release, -1 move */
    if (!g_rq_open) return;
    if (x != GFX_TOUCH_NONE) { g_mx = x; g_my = y; }
    if (down == -1) return;
    int i = x == GFX_TOUCH_NONE ? g_rq_down : rq_hit(x, y);
    if (down == 1) { g_rq_down = i; if (i >= 0) g_rq_sel = i; return; }
    if (i >= 0 && i == g_rq_down) rq_activate(i);
    g_rq_down = -1;
}
void eng_reallyquit_key(int key) {
    if (!g_rq_open) return;
    switch (key) {
    case GFX_KEY_LEFT: case GFX_KEY_RIGHT: case GFX_KEY_UP: case GFX_KEY_DOWN: g_rq_sel = !g_rq_sel; break;
    case GFX_KEY_CROSS: case GFX_KEY_SPACE: case GFX_KEY_ENTER: rq_activate(g_rq_sel); break;
    case GFX_KEY_CIRCLE: case GFX_KEY_ESCAPE: case GFX_KEY_BACKSPACE: rq_activate(1); break;
    default: break;
    }
}
void eng_reallyquit_draw(struct Painter *pt) {
    if (!g_rq_open) return;
    pt->fill(pt, 0, 0, 800, 600, (Rgba){0, 0, 0, 140});
    const Image *w = eng_image("IMAGE_MM_REALLY_QUIT_WEEPY", NULL, NULL);
    if (w) pt->blit(pt, "IMAGE_MM_REALLY_QUIT_WEEPY", w, 0, 0, w->w, w->h, 407 - w->w / 2, 40, NULL);
    draw_nine(pt, "IMAGE_DIALOG", 200, 300, 432, 210);
    opt_blit_centred(pt, "IMAGE_MM_REALLY_QUIT_BANNER", 407, 345);
    bm_text(pt, "FONT_MEDIUM", "Quit? Can you really say no to such an adorable face?", 412, 415, (Rgba){26, 18, 8, 255});
    static const char *const lab[2] = {"Quit", "Play!"};
    for (int i = 0; i < 2; i++) {
        int bx, by, bw, bh; rq_button_rect(i, &bx, &by, &bw, &bh);
        int over = i == g_rq_sel || (g_mx >= bx && g_mx < bx + bw && g_my >= by && g_my < by + bh);
        draw_button3(pt, "IMAGE_DIALOG_BUTTON", g_rq_down == i ? 2 : over ? 1 : 0, bx, by, bw);
        bm_text(pt, "FONT_LARGE_OUTLINE", lab[i], bx + bw / 2, by + bh / 2, (Rgba){255, 255, 255, 255});   /* white: the glyphs carry their own colours */
    }
}
