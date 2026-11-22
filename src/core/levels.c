#include "levels.h"
#include "field_build.h"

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

void level_load_stage(Field *f, uint16_t stage) BB_BANKED
{
    if (stage <= 1u) level_first(f);
    else level_load_test(f, (uint8_t)stage);
}
