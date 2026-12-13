/*
 * field_build.c - building a stage's field (clear, add bricks). Runs only
 * when a stage loads, so it lives in a ROM bank (Makefile SMS_BANK1_SRC);
 * the per-hit field code stays in field.c in bank 0.
 */
#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 0 (see src/spark/Makefile). */
#pragma codeseg BANK0
#pragma constseg BANK0
#endif
#include <string.h>
#include "field_build.h"

void field_clear(Field *f) BB_BANKED
{
    uint8_t i;

    /* memset: the nested loop cost about 60,000 T-states on Z80 */
    memset(f->cells, BRICK_NONE, sizeof f->cells);
    memset(f->row_cells, 0, sizeof f->row_cells);
    memset(f->col_cells, 0, sizeof f->col_cells);
    f->count = 0;
    f->alive = 0;
    f->ndirty = 0;
    f->redraw_all = true;
    for (i = 0; i < BRICK_SIZES; i++) {
        f->kills[i] = 0;
        f->cash_kills[i] = 0;
    }
    f->diamonds = 0;
}

/*
 * Bricks are 1 or 2 cells wide and high, so the cells are addressed from one
 * pointer to the top-left cell (c[0], c[1], c[GRID_W], c[GRID_W + 1]):
 * cells[y + j][x + i] in loops cost several thousand T-states a brick on Z80.
 */
bool field_add_brick(Field *f, uint8_t x, uint8_t y, uint8_t size, uint8_t flags) BB_BANKED
{
    bool wide = (size != BRICK_SMALL), tall = (size == BRICK_LARGE);  /* brick_w/h == 2 */
    uint8_t idx, *c;
    Brick *b;

    if (f->count >= MAX_BRICKS) return false;
    if (x + (wide ? 2u : 1u) > GRID_W || y + (tall ? 2u : 1u) > GRID_H) return false;
    c = &f->cells[y][x];
    if (c[0] != BRICK_NONE || (wide && c[1] != BRICK_NONE)) return false;
    if (tall && (c[GRID_W] != BRICK_NONE || (wide && c[GRID_W + 1u] != BRICK_NONE))) return false;

    idx = f->count++;
    b = &f->bricks[idx];
    b->hp = HP_FULL;
    b->x = x;
    b->y = y;
    b->info = (uint8_t)(BI_ALIVE | (size & BI_SIZE_MASK) | (flags & (BI_CASH | BI_DIAMOND)));
    c[0] = idx;
    if (wide) c[1] = idx;
    if (tall) {
        c[GRID_W] = idx;
        if (wide) c[GRID_W + 1u] = idx;
    }
    f->row_cells[y] = (uint8_t)(f->row_cells[y] + (wide ? 2u : 1u));
    if (tall) f->row_cells[y + 1u] = (uint8_t)(f->row_cells[y + 1u] + (wide ? 2u : 1u));
    f->col_cells[x] = (uint8_t)(f->col_cells[x] + (tall ? 2u : 1u));
    if (wide) f->col_cells[x + 1u] = (uint8_t)(f->col_cells[x + 1u] + (tall ? 2u : 1u));
    f->alive++;
    /* a field being built is redrawn whole (field_clear sets redraw_all):
       queueing each brick as well only filled the dirty list */
    if (!f->redraw_all) field_mark_dirty(f, idx);
    return true;
}
