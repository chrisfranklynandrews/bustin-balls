#include "field.h"

uint8_t brick_w(uint8_t size)
{
    return size == BRICK_SMALL ? 1u : 2u;
}

uint8_t brick_h(uint8_t size)
{
    return size == BRICK_LARGE ? 2u : 1u;
}

void field_mark_dirty(Field *f, uint8_t idx)
{
    Brick *b = &f->bricks[idx];

    if (b->info & BI_DIRTY) return;
    if (f->ndirty < DIRTY_MAX) {
        b->info |= BI_DIRTY;            /* flag only what's actually queued */
        f->dirty[f->ndirty++] = idx;
    } else {
        f->redraw_all = true;           /* renderer must refresh everything */
    }
}

void field_dirty_reset(Field *f)
{
    uint8_t i;

    for (i = 0; i < f->ndirty; i++) f->bricks[f->dirty[i]].info &= (uint8_t)~BI_DIRTY;
    f->ndirty = 0;
    f->redraw_all = false;
}

static void destroy(Field *f, uint8_t idx)
{
    Brick *b = &f->bricks[idx];
    uint8_t size = b->info & BI_SIZE_MASK;
    uint8_t w = brick_w(size), h = brick_h(size);
    uint8_t i, j;

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            f->cells[b->y + j][b->x + i] = BRICK_NONE;
    for (j = 0; j < h; j++) f->row_cells[b->y + j] = (uint8_t)(f->row_cells[b->y + j] - w);
    for (i = 0; i < w; i++) f->col_cells[b->x + i] = (uint8_t)(f->col_cells[b->x + i] - h);
    b->hp = 0;
    b->info &= (uint8_t)~BI_ALIVE;
    f->alive--;
    f->kills[size]++;
    if (b->info & BI_CASH) f->cash_kills[size]++;
    if (b->info & BI_DIAMOND) f->diamonds++;
    field_mark_dirty(f, idx);
}

bool field_hit(Field *f, uint8_t idx, uint16_t units)
{
    Brick *b = &f->bricks[idx];
    uint16_t old = b->hp;

    if (units >= old) {
        destroy(f, idx);
        return true;
    }
    b->hp = (uint16_t)(old - units);
    if (BRICK_DAMAGE_STATE(old) != BRICK_DAMAGE_STATE(b->hp)) field_mark_dirty(f, idx);
    return false;
}

void field_poison(Field *f, uint8_t idx)
{
    Brick *b = &f->bricks[idx];

    if (!(b->info & BI_POISONED) && (b->info & BI_ALIVE)) {
        b->info |= BI_POISONED;
        field_mark_dirty(f, idx);
    }
}

bool field_take_dirty(Field *f, uint8_t *idx)
{
    uint8_t i;

    if (f->ndirty == 0u) return false;
    i = f->dirty[--f->ndirty];
    f->bricks[i].info &= (uint8_t)~BI_DIRTY;
    *idx = i;
    return true;
}

void field_collect_kills(Field *f, uint16_t kills[BRICK_SIZES], uint16_t cash_kills[BRICK_SIZES], uint16_t *diamonds)
{
    uint8_t i;

    for (i = 0; i < BRICK_SIZES; i++) {
        kills[i] = f->kills[i];
        cash_kills[i] = f->cash_kills[i];
        f->kills[i] = 0;
        f->cash_kills[i] = 0;
    }
    *diamonds = f->diamonds;
    f->diamonds = 0;
}

