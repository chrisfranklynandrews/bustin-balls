/* Field + ball simulation tests - run on PC and Z80. */
#include "testfw.h"
#include "tests.h"
#include "world.h"
#include "levels.h"

static World w; /* too big for the Z80 stack */

static void test_field_layout(void)
{
    Field *f = &w.field;

    field_clear(f);
    CHECK(field_add_brick(f, 4, 2, BRICK_LARGE, 0));
    CHECK_EQ16(f->cells[2][4], 0);
    CHECK_EQ16(f->cells[3][5], 0);                 /* all four cells point at brick 0 */
    CHECK(!field_add_brick(f, 5, 3, BRICK_SMALL, 0));   /* overlap */
    CHECK(!field_add_brick(f, GRID_W - 1u, 0, BRICK_RECT, 0)); /* off the right edge */
    CHECK(field_add_brick(f, 6, 2, BRICK_RECT, BI_CASH));
    CHECK_EQ16(f->cells[2][7], 1);
    CHECK_EQ16(f->cells[3][6], BRICK_NONE);
    CHECK_EQ16(f->alive, 2);
}

static void test_field_hits(void)
{
    Field *f = &w.field;
    uint8_t idx, n = 0;
    uint16_t k[BRICK_SIZES], ck[BRICK_SIZES], d;

    field_clear(f);
    (void)field_add_brick(f, 4, 2, BRICK_LARGE, BI_CASH);
    while (field_take_dirty(f, &idx)) n++;
    CHECK_EQ16(n, 1);

    CHECK(!field_hit(f, 0, 0x4000u));
    CHECK_EQ16(f->bricks[0].hp, 0xBFFFu);
    CHECK(field_take_dirty(f, &idx));               /* damage state 3 -> 2 */
    CHECK(!field_hit(f, 0, 0x4000u));
    CHECK(!field_hit(f, 0, 0x4000u));
    CHECK_EQ16(f->bricks[0].hp, 0x3FFFu);
    CHECK(field_hit(f, 0, 0x4000u));                /* 4th hit destroys it */
    CHECK_EQ16(f->alive, 0);
    CHECK_EQ16(f->cells[3][5], BRICK_NONE);
    field_collect_kills(f, k, ck, &d);
    CHECK_EQ16(k[BRICK_LARGE], 1);
    CHECK_EQ16(ck[BRICK_LARGE], 1);
    CHECK_EQ16(d, 0);
    CHECK_EQ16(f->kills[BRICK_LARGE], 0);           /* collected = reset */
}

static void test_hp_units(void)
{
    BigNum dmg, hp;

    bn_from_u32(&dmg, 1u); bn_from_u32(&hp, 4u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 16384u);
    bn_from_u32(&dmg, 3u); bn_from_u32(&hp, 7u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 28086u);    /* floor(3 * 65536 / 7) */
    bn_from_u32(&dmg, 10u); bn_from_u32(&hp, 3u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), HP_FULL);   /* one-hit kill */
    bn_from_u32(&dmg, 1u); bn_from_u32(&hp, 1000000000uL);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 1u);        /* minimum progress */
    bn_pow10(&dmg, 40u); bn_pow10(&hp, 41u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 6553u);     /* 1/10 at any scale */
}

static Ball *one_ball(int16_t x, int16_t y, int16_t vx, int16_t vy, uint8_t type)
{
    Ball *b;
    w.nballs = 0;
    (void)world_add_ball(&w, type);
    b = &w.balls[0];
    b->x = x; b->y = y; b->vx = vx; b->vy = vy;
    return b;
}

static void test_ball_walls(void)
{
    Ball *b;

    world_init(&w, 7u);
    b = one_ball(FIELD_W_UNITS - 100, 1000, 50, 0, BALL_BASIC);
    world_step(&w);
    CHECK(b->vx < 0);                       /* bounced off the right wall */
    CHECK_EQ16(b->x, FIELD_W_UNITS - 100);  /* and didn't move into it */

    b = one_ball(1000, 70, 0, -20, BALL_BASIC);
    world_step(&w);
    CHECK(b->vy > 0);                       /* bounced off the top */
}

static void test_ball_brick(void)
{
    Ball *b;
    const int16_t row5 = 5 * CELL_UNITS + CELL_UNITS / 2;

    world_init(&w, 7u);
    world_set_damage(&w, BALL_BASIC, BRICK_SMALL, 1000u);
    world_set_damage(&w, BALL_POISON, BRICK_SMALL, 1000u);
    (void)field_add_brick(&w.field, 10, 5, BRICK_SMALL, 0);

    b = one_ball(9 * CELL_UNITS + CELL_UNITS / 2, row5, 100, 0, BALL_BASIC);
    world_step(&w);
    CHECK(b->vx < 0);
    CHECK_EQ16(w.field.bricks[0].hp, HP_FULL - 1000u);
    CHECK_EQ32(w.hits, 1u);

    /* a poison ball poisons it; later hits do 1.5x */
    b = one_ball(9 * CELL_UNITS + CELL_UNITS / 2, row5, 100, 0, BALL_POISON);
    world_step(&w);
    CHECK((w.field.bricks[0].info & BI_POISONED) != 0u);
    CHECK_EQ16(w.field.bricks[0].hp, HP_FULL - 2000u);
    b = one_ball(9 * CELL_UNITS + CELL_UNITS / 2, row5, 100, 0, BALL_BASIC);
    world_step(&w);
    CHECK_EQ16(w.field.bricks[0].hp, HP_FULL - 3500u);
}

/* Full seeded run: 8 balls of all types on the test layout, reloading when cleared. */
static void test_sim_crosscheck(void)
{
    uint16_t i;
    uint8_t t, s, stages = 0;
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };

    world_init(&w, 99u);
    level_load_test(&w.field, 0);
    for (t = 0; t < BALL_TYPES; t++) {
        for (s = 0; s < BRICK_SIZES; s++) {
            uint16_t u = dmg_basic[s];
            if (t == BALL_HEAVY) u = (uint16_t)(u * 3u);
            world_set_damage(&w, t, s, u);
        }
        (void)world_add_ball(&w, t);
        (void)world_add_ball(&w, t);
    }
    for (i = 0; i < 1500u; i++) {
        world_step(&w);
        if (w.field.alive == 0u) {
            level_load_test(&w.field, (uint8_t)(++stages));
        }
    }
    CHECK_EQ16(world_checksum(&w), 0xE4DE);
    CHECK_EQ32(w.hits, 262u);
    CHECK_EQ16(stages, 0);
}

void test_sim(void)
{
    test_field_layout();
    test_field_hits();
    test_hp_units();
    test_ball_walls();
    test_ball_brick();
    test_sim_crosscheck();
}
