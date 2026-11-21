/*
 * field.h - the brick grid.
 *
 * Bricks sit on a fixed grid. Sizes: large 2x2 (easy), rect 2x1 (medium),
 * small 1x1 (hard). Every cell a brick covers stores its index.
 *
 * HP is a 16-bit fraction of the brick's full HP (HP_FULL). Damage arrives
 * already converted to these units (see hp_units_per_hit), so a hit is a
 * 16-bit subtraction - no big-number maths per hit.
 */
#ifndef BB_FIELD_H
#define BB_FIELD_H

#include "bb_types.h"
#include "config.h"
#include "bignum.h"

#define BRICK_NONE 0xFFu
#define HP_FULL    0xFFFFu

enum { BRICK_LARGE = 0, BRICK_RECT = 1, BRICK_SMALL = 2, BRICK_SIZES = 3 };

/* Brick.info bits */
#define BI_SIZE_MASK 0x03u
#define BI_CASH      0x04u
#define BI_DIAMOND   0x08u
#define BI_POISONED  0x10u
#define BI_DIRTY     0x20u  /* queued for redraw */
#define BI_ALIVE     0x80u

/* Damage state for display: 3 = fresh ... 0 = nearly destroyed. */
#define BRICK_DAMAGE_STATE(hp) ((uint8_t)((hp) >> 14))

#define DIRTY_MAX 32u

typedef struct {
    uint16_t hp;
    uint8_t  x, y;     /* top-left cell */
    uint8_t  info;
} Brick;

typedef struct {
    Brick   bricks[MAX_BRICKS];
    uint8_t cells[GRID_H][GRID_W];
    uint8_t count;              /* bricks allocated this stage */
    uint8_t alive;              /* bricks still standing */
    /* Live brick cells per row / column, so hidden-hit rays only pick lanes
       that contain a brick (world.c agg_hit). */
    uint8_t row_cells[GRID_H];
    uint8_t col_cells[GRID_W];

    /* Bricks whose appearance changed, for the renderer. */
    uint8_t dirty[DIRTY_MAX];
    uint8_t ndirty;
    bool    redraw_all;         /* set when the queue overflowed */

    /* Destruction counters for the economy to collect and reset (batched). */
    uint16_t kills[BRICK_SIZES];
    uint16_t cash_kills[BRICK_SIZES];
    uint16_t diamonds;
} Field;

void    field_clear(Field *f);
/* False if out of bounds, overlapping another brick, or full. */
bool    field_add_brick(Field *f, uint8_t x, uint8_t y, uint8_t size, uint8_t flags);
/* Returns true if the hit destroyed the brick. */
bool    field_hit(Field *f, uint8_t idx, uint16_t units);
void    field_poison(Field *f, uint8_t idx);
/* Pops one dirty brick index; false when the queue is empty. */
bool    field_take_dirty(Field *f, uint8_t *idx);
/*
 * Empties the dirty queue and clears redraw_all. Call when the renderer starts
 * a full refresh (redraw_all was set because the queue overflowed or a new
 * stage was loaded); changes after this call are queued again as normal.
 */
void    field_dirty_reset(Field *f);
void    field_collect_kills(Field *f, uint16_t kills[BRICK_SIZES], uint16_t cash_kills[BRICK_SIZES], uint16_t *diamonds);

uint8_t brick_w(uint8_t size);
uint8_t brick_h(uint8_t size);

/*
 * Converts big-number damage against a brick's full HP into HP units per hit:
 * round(damage / max_hp * 65536), clamped to 1..HP_FULL. 1 unit minimum means
 * every hit makes progress (slightly generous); HP_FULL means one-hit kill.
 * Slow (big-number division): call on stage change / upgrade, not per hit.
 */
uint16_t hp_units_per_hit(const BigNum *damage, const BigNum *max_hp);

#endif
