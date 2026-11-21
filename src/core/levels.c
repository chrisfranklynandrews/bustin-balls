#include "levels.h"

void level_load_test(Field *f, uint8_t variant)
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
