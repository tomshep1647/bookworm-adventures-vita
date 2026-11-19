/* gridcurtest.c - the D-pad cursor's movement rules (src/engine/gridcur.c) on a 4x4 board. No game data needed. Exit status = number of failed checks.
 * Boards are written row by row, '#' = a tile on the board, '.' = an empty cell (its tile is in the word row). Cells: 0 1 2 3 / 4 5 6 7 / 8 9 10 11 / 12 13 14 15. */
#include "gridcur.h"
#include <stdio.h>
#include <string.h>

static int pass, fail;
static unsigned char occ[16];
static void board(const char *rows) { int n = 0; for (const char *p = rows; *p && n < 16; p++) if (*p == '#' || *p == '.') occ[n++] = *p == '#'; }
static void eq(int got, int want, const char *what) { if (got == want) pass++; else { fail++; printf("FAIL %s: got %d, want %d\n", what, got, want); } }
static int mv(int cur, int dir) { return gridcur_move(occ, 4, 4, cur, dir); }
static int near(int from, int dir) { return gridcur_nearest(occ, 4, 4, from, dir); }

int main(void) {
    board("#### #### #### ####");
    eq(mv(0, GC_RIGHT), 1, "full board: right moves one cell");
    eq(mv(0, GC_DOWN), 4, "full board: down moves one cell");
    eq(mv(3, GC_RIGHT), 3, "full board: right at the right edge stays (no wrap)");
    eq(mv(0, GC_UP), 0, "full board: up at the top edge stays");
    eq(mv(15, GC_LEFT), 14, "full board: left");
    eq(mv(15, GC_UP), 11, "full board: up");

    board("#..# #### #### ####");
    eq(mv(0, GC_RIGHT), 3, "gaps in the row are skipped");
    eq(mv(3, GC_LEFT), 0, "gaps in the row are skipped, leftwards");
    board("#### .... .... ####");
    eq(mv(1, GC_DOWN), 13, "two empty rows are skipped");
    eq(mv(13, GC_UP), 1, "two empty rows are skipped, upwards");
    board("##.# #.## #### ####");
    eq(mv(1, GC_DOWN), 9, "a gap in the column is skipped");

    /* nothing further along the row: the nearest column on that side, the tile closest to the cursor's row in it */
    board("#... .... ..#. .#..");
    eq(mv(0, GC_RIGHT), 13, "row empty to the right: column 1 is nearer than column 2, even with its tile 3 rows away");
    board("#... #... ##.. .#..");
    eq(mv(4, GC_RIGHT), 9, "row empty to the right: in column 1 the tile one row away beats the one two rows away");
    board(".#.. #... .#.. ....");
    eq(mv(4, GC_RIGHT), 1, "equal distance up and down: the upper tile (reading order)");
    board("#.#. .... .#.. ....");
    eq(mv(9, GC_UP), 0, "row above, equal distance left and right: the left tile");
    board("#... .... .... ...#");
    eq(mv(0, GC_DOWN), 15, "column empty below: the rows below by distance, the nearest tile in the first row that has one");
    eq(mv(15, GC_UP), 0, "and back up");

    board("#... #... #... #...");
    eq(mv(4, GC_RIGHT), 4, "nothing to the right at all: stays");
    eq(mv(4, GC_LEFT), 4, "nothing to the left (edge): stays");
    board(".... .#.. .... ....");
    eq(mv(5, GC_LEFT), 5, "last tile: left stays");
    eq(mv(5, GC_RIGHT), 5, "last tile: right stays");
    eq(mv(5, GC_UP), 5, "last tile: up stays");
    eq(mv(5, GC_DOWN), 5, "last tile: down stays");
    eq(near(5, GC_NONE), 5, "nearest from an occupied cell is the cell itself");

    /* the cursor's tile was selected: jump to the nearest, preferring the last direction moved, then reading order */
    board("#### #.## #### ####");
    eq(near(5, GC_RIGHT), 6, "tile under the cursor selected after moving right: the next one to the right");
    eq(near(5, GC_LEFT), 4, "after moving left: the one to the left");
    eq(near(5, GC_DOWN), 9, "after moving down: the one below");
    eq(near(5, GC_UP), 1, "after moving up: the one above");
    eq(near(5, GC_NONE), 1, "no direction yet: reading order among the four at distance 1 (the one above)");
    board("#.#. .... #.#. ....");
    eq(near(5, GC_RIGHT), 2, "only diagonals: the right-hand ones first, then reading order (2 before 10)");
    board(".... ..#. .... .#..");
    eq(near(5, GC_LEFT), 6, "a straight neighbour beats a further tile in the last direction");
    board("#... .... .... ....");
    eq(near(15, GC_DOWN), 0, "the only tile anywhere");

    board(".... .... .... ....");
    eq(near(5, GC_RIGHT), -1, "empty board: no cell (the cursor hides)");
    eq(mv(5, GC_RIGHT), 5, "empty board: a move leaves the position alone");
    board(".... .... .... ..#.");
    eq(near(5, GC_RIGHT), 14, "a tile comes back to an empty board: the cursor reappears on it");

    /* T2: focus on Scramble, Attack and Menu below the grid */
    {
        int col = -1;
        board("#### #### #### ####");
        eq(gridcur_focus_move(occ, 4, 4, 13, GC_DOWN, &col, GC_EN_ALL), GC_FOCUS_ATTACK, "focus: down from the bottom row goes to Attack");
        eq(col, 1, "focus: and remembers the column it left from");
        eq(gridcur_focus_move(occ, 4, 4, 9, GC_DOWN, &col, GC_EN_ALL), 13, "focus: down from a middle row stays in the grid");
        eq(gridcur_focus_move(occ, 4, 4, 12, GC_LEFT, &col, GC_EN_ALL), 12, "focus: left at the grid's edge stays in the grid (no jump to Scramble)");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_LEFT, &col, GC_EN_ALL), GC_FOCUS_SCRAMBLE, "focus: left from Attack: Scramble");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_SCRAMBLE, GC_LEFT, &col, GC_EN_ALL), GC_FOCUS_SCRAMBLE, "focus: left from Scramble stays (no wrap)");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_SCRAMBLE, GC_RIGHT, &col, GC_EN_ALL), GC_FOCUS_ATTACK, "focus: right from Scramble: Attack");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_RIGHT, &col, GC_EN_ALL), GC_FOCUS_MENU, "focus: right from Attack: Menu");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_MENU, GC_RIGHT, &col, GC_EN_ALL), GC_FOCUS_MENU, "focus: right from Menu stays (no wrap)");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_MENU, GC_LEFT, &col, GC_EN_ALL), GC_FOCUS_ATTACK, "focus: left from Menu: Attack");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_DOWN, &col, GC_EN_ALL), GC_FOCUS_ATTACK, "focus: down on a button stays");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_UP, &col, GC_EN_ALL), 13, "focus: up from Attack: back to the bottom tile of the column it left");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_SCRAMBLE, GC_UP, &col, GC_EN_ALL), 12, "focus: up from Scramble: the bottom-left tile");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_MENU, GC_UP, &col, GC_EN_ALL), 15, "focus: up from Menu: the bottom-right tile");
        board("#### #.## #### ##.#");
        col = 2;
        eq(gridcur_focus_move(occ, 4, 4, 13, GC_DOWN, &col, GC_EN_ALL), GC_FOCUS_ATTACK, "focus: down from the bottom row with a gap beside: Attack");
        eq(gridcur_focus_move(occ, 4, 4, 9, GC_DOWN, &col, GC_EN_ALL), 13, "focus: down over a tile below stays in the grid");
        col = 2;
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_UP, &col, GC_EN_ALL), 13, "focus: up from Attack when the column's bottom cell is empty: nearest tile, left one on a tie");
        board("#### #.## #.## #.##");
        eq(gridcur_focus_move(occ, 4, 4, 1, GC_DOWN, &col, GC_EN_ALL), 4, "focus: down with the column empty below but tiles in the rows below: the grid rule first (nearest in the next row)");
        board("#... .... .... ....");
        col = 3;
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_UP, &col, GC_EN_ALL), 0, "focus: up from Attack: the only tile on the board, however far");
        eq(gridcur_focus_move(occ, 4, 4, 0, GC_DOWN, &col, GC_EN_ALL), GC_FOCUS_ATTACK, "focus: down from a lone tile in the top row: Attack");
        board(".... .... .... ....");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_MENU, GC_UP, &col, GC_EN_ALL), GC_FOCUS_MENU, "focus: up with no tiles on the board stays on the button");

        /* grey buttons are skipped (the owner's choice) */
        const int MENU_ONLY = GC_EN_MENU, NO_SCR = GC_EN_ATTACK | GC_EN_MENU, NO_ATK = GC_EN_SCRAMBLE | GC_EN_MENU;
        board("#### #### #### ####");
        eq(gridcur_focus_move(occ, 4, 4, 13, GC_DOWN, &col, MENU_ONLY), GC_FOCUS_MENU, "grey: Attack and Scramble grey: down from the bottom row goes to Menu");
        eq(gridcur_focus_move(occ, 4, 4, 12, GC_DOWN, &col, MENU_ONLY), GC_FOCUS_MENU, "grey: even from the left half, Menu is the only one");
        eq(gridcur_focus_move(occ, 4, 4, 12, GC_DOWN, &col, NO_ATK), GC_FOCUS_SCRAMBLE, "grey: Attack grey: down from the left half goes to Scramble");
        eq(gridcur_focus_move(occ, 4, 4, 14, GC_DOWN, &col, NO_ATK), GC_FOCUS_MENU, "grey: Attack grey: down from the right half goes to Menu");
        eq(gridcur_focus_move(occ, 4, 4, 13, GC_DOWN, &col, 0), 13, "grey: no button enabled: down stays on the tile");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_ATTACK, GC_LEFT, &col, NO_SCR), GC_FOCUS_ATTACK, "grey: left from Attack with Scramble grey stays");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_MENU, GC_LEFT, &col, MENU_ONLY), GC_FOCUS_MENU, "grey: left from Menu with both others grey stays");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_MENU, GC_LEFT, &col, NO_ATK), GC_FOCUS_SCRAMBLE, "grey: left from Menu jumps over a grey Attack to Scramble");
        eq(gridcur_focus_move(occ, 4, 4, GC_FOCUS_SCRAMBLE, GC_RIGHT, &col, NO_ATK), GC_FOCUS_MENU, "grey: right from Scramble jumps over a grey Attack to Menu");
        eq(gridcur_focus_enabled(GC_FOCUS_ATTACK, NO_ATK), 0, "grey: gridcur_focus_enabled(Attack) with Attack grey");
        eq(gridcur_focus_enabled(5, 0), 1, "grey: a cell always counts as enabled");
    }

    printf("gridcurtest: %d passed, %d failed\n", pass, fail);
    return fail;
}
