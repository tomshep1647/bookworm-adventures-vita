/* gridcur.c - see gridcur.h */
#include "gridcur.h"

static void dir_vec(int dir, int *dx, int *dy) {
    *dx = dir == GC_RIGHT ? 1 : dir == GC_LEFT ? -1 : 0;
    *dy = dir == GC_DOWN ? 1 : dir == GC_UP ? -1 : 0;
}

int gridcur_move(const unsigned char *occ, int w, int h, int cur, int dir) {
    if (cur < 0 || cur >= w * h) return cur;
    int cx = cur % w, cy = cur / w, dx, dy;
    dir_vec(dir, &dx, &dy);
    if (!dx && !dy) return cur;
    /* 1. along the row (or column) */
    for (int x = cx + dx, y = cy + dy; x >= 0 && x < w && y >= 0 && y < h; x += dx, y += dy)
        if (occ[y * w + x]) return y * w + x;
    /* 2. the columns (or rows) on that side, nearest first; in each, the tile closest to the cursor's row (column), the upper (left) one on a tie */
    if (dx) {
        for (int x = cx + dx; x >= 0 && x < w; x += dx)
            for (int d = 1; d < h; d++) {
                if (cy - d >= 0 && occ[(cy - d) * w + x]) return (cy - d) * w + x;
                if (cy + d < h && occ[(cy + d) * w + x]) return (cy + d) * w + x;
            }
    } else {
        for (int y = cy + dy; y >= 0 && y < h; y += dy)
            for (int d = 1; d < w; d++) {
                if (cx - d >= 0 && occ[y * w + cx - d]) return y * w + cx - d;
                if (cx + d < w && occ[y * w + cx + d]) return y * w + cx + d;
            }
    }
    return cur;     /* 3. nothing on that side */
}

int gridcur_nearest(const unsigned char *occ, int w, int h, int from, int lastdir) {
    if (from < 0 || from >= w * h) from = 0;
    int fx = from % w, fy = from / w, dx, dy, best = -1, bd = 0, bp = 0;
    dir_vec(lastdir, &dx, &dy);
    for (int i = 0; i < w * h; i++) {              /* reading order: the first of equals is kept */
        if (!occ[i]) continue;
        int ex = i % w - fx, ey = i / w - fy, d = ex * ex + ey * ey, p = ex * dx + ey * dy;
        if (best < 0 || d < bd || (d == bd && p > bp)) { best = i; bd = d; bp = p; }
    }
    return best;
}

int gridcur_focus_enabled(int focus, int en) {
    if (focus >= 0) return 1;
    return (en & (focus == GC_FOCUS_SCRAMBLE ? GC_EN_SCRAMBLE : focus == GC_FOCUS_ATTACK ? GC_EN_ATTACK : focus == GC_FOCUS_MENU ? GC_EN_MENU : 0)) != 0;
}

int gridcur_focus_move(const unsigned char *occ, int w, int h, int focus, int dir, int *grid_col, int en) {
    static const int order[3] = {GC_FOCUS_SCRAMBLE, GC_FOCUS_ATTACK, GC_FOCUS_MENU};
    if (focus >= 0) {
        int m = gridcur_move(occ, w, h, focus, dir);
        if (dir != GC_DOWN || m != focus) return m;
        int left = focus % w < w / 2;
        int pick = gridcur_focus_enabled(GC_FOCUS_ATTACK, en) ? GC_FOCUS_ATTACK
                 : gridcur_focus_enabled(left ? GC_FOCUS_SCRAMBLE : GC_FOCUS_MENU, en) ? (left ? GC_FOCUS_SCRAMBLE : GC_FOCUS_MENU)
                 : gridcur_focus_enabled(left ? GC_FOCUS_MENU : GC_FOCUS_SCRAMBLE, en) ? (left ? GC_FOCUS_MENU : GC_FOCUS_SCRAMBLE) : focus;
        if (pick != focus && grid_col) *grid_col = focus % w;
        return pick;
    }
    int k = focus == GC_FOCUS_SCRAMBLE ? 0 : focus == GC_FOCUS_ATTACK ? 1 : focus == GC_FOCUS_MENU ? 2 : -1;
    if (k < 0) return focus;
    if (dir == GC_LEFT || dir == GC_RIGHT) {
        int step = dir == GC_LEFT ? -1 : 1;
        for (int j = k + step; j >= 0 && j < 3; j += step) if (gridcur_focus_enabled(order[j], en)) return order[j];
        return focus;
    }
    if (dir != GC_UP) return focus;
    int col = focus == GC_FOCUS_SCRAMBLE ? 0 : focus == GC_FOCUS_MENU ? w - 1 : grid_col ? *grid_col : w / 2;
    if (col < 0) col = 0;
    if (col >= w) col = w - 1;
    int best = -1, bd = 0;
    for (int i = 0; i < w * h; i++) {
        if (!occ[i]) continue;
        int ex = i % w - col, ey = i / w - h, d = ex * ex + ey * ey;
        if (best < 0 || d < bd) { best = i; bd = d; }
    }
    return best < 0 ? focus : best;
}
