/* gridcur.h - D-pad cursor movement over the letter grid (ours; the original had a mouse). Portable C99, no dependencies; rules tested in tests/gridcurtest.c.
 * The cursor only rests on occupied cells (a tile still on the board, not one moved to the word row). occ[i] != 0 marks cell i (row-major, w columns, h rows).
 *
 * Move (a direction press): the nearest occupied cell along the row or column in that direction; if there is none, the rows or columns on that side in order
 *   of distance, and in the nearest one that has a tile, the tile closest to the cursor's row/column (equal distance: the upper or left one, reading order);
 *   if nothing is on that side, the cursor stays.
 * Nearest (the cursor's tile was selected or removed, or the board had no tiles and has some again): the occupied cell at the smallest straight-line
 *   distance; equal distance: the one furthest in the last direction moved, then reading order. -1 if no cell is occupied. */
#ifndef GRIDCUR_H
#define GRIDCUR_H

enum { GC_NONE, GC_LEFT, GC_RIGHT, GC_UP, GC_DOWN };
int gridcur_move(const unsigned char *occ, int w, int h, int cur, int dir);       /* the new cell, or cur */
int gridcur_nearest(const unsigned char *occ, int w, int h, int from, int lastdir); /* from itself if it is occupied; -1 on an empty board */
#endif
