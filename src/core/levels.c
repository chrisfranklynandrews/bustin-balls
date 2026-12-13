#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 0 (see src/spark/Makefile). */
#pragma codeseg BANK0
#pragma constseg BANK0
#endif
#include "levels.h"
#include "field_build.h"
#include "level_data.h"
#include "level_balance.h"
#include "rng.h"

void level_load_test(Field *f, uint8_t variant) BB_BANKED
{
    uint8_t x, n = 0;
    uint8_t shift = (uint8_t)(variant & 1u);

    field_clear(f);

    /* rows 1-2: large bricks */
    for (x = 2; x + 1u < GRID_W - 2u; x = (uint8_t)(x + 2u))
        (void)field_add_brick(f, x, 1, BRICK_LARGE, 0);

    /* rows 4-5: rectangles, second row offset by one cell */
    for (x = 2; x + 1u < GRID_W - 2u; x = (uint8_t)(x + 2u))
        (void)field_add_brick(f, x, 4, BRICK_RECT, 0);
    for (x = (uint8_t)(3u - shift); x + 1u < GRID_W - 2u; x = (uint8_t)(x + 2u))
        (void)field_add_brick(f, x, 5, BRICK_RECT, 0);

    /* rows 7-8: small bricks; every third in row 8 is a cash brick */
    for (x = 4; x < GRID_W - 4u; x++)
        (void)field_add_brick(f, x, 7, BRICK_SMALL, 0);
    for (x = 4; x < GRID_W - 4u; x = (uint8_t)(x + 2u)) {
        (void)field_add_brick(f, x, 8, BRICK_SMALL, (n % 3u == 0u) ? BI_CASH : 0u);
        n++;
    }

    /* one diamond in the middle of row 10 */
    (void)field_add_brick(f, GRID_W / 2u, 10, BRICK_SMALL, BI_DIAMOND);
}

/*
 * Stage 1: few bricks, but spanning the full width in two rows placed low
 * (11 and 8 rows above the bottom edge), close to where balls spawn. With a single ball, width and
 * travel distance are what matter: a compact central block was rarely found
 * (slower than the full layout), and rows near the top cost a long round
 * trip per hit. Measured with the bot: all 8 seeds clear stage 1 in < 1 min.
 */
static void level_first(Field *f)
{
    uint8_t x;

    field_clear(f);
    for (x = 0; x < GRID_W; x = (uint8_t)(x + 2u))
        (void)field_add_brick(f, x, (uint8_t)(GRID_H - 11u), BRICK_LARGE, 0);
    for (x = 0; x < GRID_W; x = (uint8_t)(x + 2u))
        (void)field_add_brick(f, x, (uint8_t)(GRID_H - 8u), BRICK_RECT,
                              x == GRID_W / 2u - 2u ? BI_CASH : 0u);
}

/*
 * Which layout a stage uses (stages 2 on): the pool is the hand-made levels
 * plus LEVEL_PROCEDURAL generated ones. Stages go through the pool in
 * cycles, each cycle in its own seeded shuffle, so a stage always gets the
 * same layout but the order isn't obvious. A cycle never starts with the
 * layout the previous one ended on.
 */

/* Cycle `cycle`'s shuffle of n layouts into order[] (Fisher-Yates, seeded
   by the cycle). */
static void shuffle(uint8_t *order, uint16_t cycle, uint8_t n)
{
    uint8_t i, j, t;
    Rng g;

    rng_seed(&g, (uint16_t)(cycle * 40503u + 0x1234u));
    for (i = 0; i < n; i++) order[i] = i;
    for (i = (uint8_t)(n - 1u); i > 0u; i--) {
        /* 8x8-bit multiply: i + 1 <= 255, so this fits 16 bits (no 32-bit
           multiply on Z80) */
        j = (uint8_t)(((uint16_t)(uint8_t)(rng_next(&g) >> 8) * (uint16_t)(i + 1u)) >> 8);
        t = order[i]; order[i] = order[j]; order[j] = t;
    }
}

/* Entry pos of cycle `cycle`. A cycle that would start with the layout the
   previous one ended on swaps its first two entries. That never moves a
   last entry when n > 2, so the previous cycle's last is its plain shuffle's
   last (no recursion). n <= 2 simply alternates. */
static uint8_t shuffled(uint16_t cycle, uint8_t n, uint8_t pos)
{
    uint8_t order[255], prev_last = 0xFFu, t;

    if (n <= 2u) return pos;                /* 0, 1, 0, 1...: never repeats */
    if (cycle > 0u) {
        shuffle(order, (uint16_t)(cycle - 1u), n);
        prev_last = order[n - 1u];
    }
    shuffle(order, cycle, n);
    if (cycle > 0u && order[0] == prev_last) { t = order[0]; order[0] = order[1]; order[1] = t; }
    return order[pos];
}

uint8_t level_pick(uint16_t stage, uint8_t n) BB_BANKED
{
    /* a stage change asks twice (layout, then its balance): the two
       shuffles cost about 45,000 T-states on Z80, so keep the last answer */
    static uint16_t last_stage = 0;
    static uint8_t last_n = 0, last_pick;
    uint16_t k;

    if (stage <= 1u) return LEVEL_FIRST;
    if (stage == last_stage && n == last_n) return last_pick;
    k = (uint16_t)(stage - 2u);
    last_pick = shuffled((uint16_t)(k / n), n, (uint8_t)(k % n));
    last_stage = stage;
    last_n = n;
    return last_pick;
}

uint8_t level_for_stage(uint16_t stage) BB_BANKED
{
    return level_pick(stage, (uint8_t)(level_data_count() + LEVEL_PROCEDURAL));
}

void level_load_stage(Field *f, uint16_t stage) BB_BANKED
{
    uint8_t count = level_data_count();             /* one banked call */
    uint8_t lv = level_pick(stage, (uint8_t)(count + LEVEL_PROCEDURAL));

    if (lv == LEVEL_FIRST) level_first(f);
    else if (lv < count) level_data_build(f, lv);
    else level_load_test(f, (uint8_t)stage);       /* the procedural layout */
}

void level_stage_balance(uint16_t stage, uint16_t *hp, uint16_t *pay) BB_BANKED
{
    /* LEVEL_FIRST and the procedural index are past the table: x1 */
    level_balance(level_for_stage(stage), hp, pay);
}
