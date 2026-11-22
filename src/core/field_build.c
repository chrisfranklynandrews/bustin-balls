/*
 * field_build.c - building a stage's field (clear, add bricks). Runs only
 * when a stage loads, so it lives in a ROM bank (Makefile SMS_BANK1_SRC);
 * the per-hit field code stays in field.c in bank 0.
 */
#include "field_build.h"

void field_clear(Field *f) BB_BANKED
{
    uint8_t x, y, i;

    for (y = 0; y < GRID_H; y++) {
        f->row_cells[y] = 0;
        for (x = 0; x < GRID_W; x++)
            f->cells[y][x] = BRICK_NONE;
    }
    for (x = 0; x < GRID_W; x++) f->col_cells[x] = 0;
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

bool field_add_brick(Field *f, uint8_t x, uint8_t y, uint8_t size, uint8_t flags) BB_BANKED
{
    uint8_t w = brick_w(size), h = brick_h(size);
    uint8_t i, j, idx;
    Brick *b;

    if (f->count >= MAX_BRICKS) return false;
    if ((uint16_t)x + w > GRID_W || (uint16_t)y + h > GRID_H) return false;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (f->cells[y + j][x + i] != BRICK_NONE) return false;

    idx = f->count++;
    b = &f->bricks[idx];
    b->hp = HP_FULL;
    b->x = x;
    b->y = y;
    b->info = (uint8_t)(BI_ALIVE | (size & BI_SIZE_MASK) | (flags & (BI_CASH | BI_DIAMOND)));
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            f->cells[y + j][x + i] = idx;
    for (j = 0; j < h; j++) f->row_cells[y + j] = (uint8_t)(f->row_cells[y + j] + w);
    for (i = 0; i < w; i++) f->col_cells[x + i] = (uint8_t)(f->col_cells[x + i] + h);
    f->alive++;
    field_mark_dirty(f, idx);
    return true;
}
