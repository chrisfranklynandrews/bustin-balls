/* Run economy tests - run on PC and Z80. Numbers follow economy.c's tables. */
#include "testfw.h"
#include "tests.h"
#include "autoplay.h"

static World w;
static Run r, r2;

static void check_cash(const char *want, uint16_t line)
{
    char s[BN_FMT_LEN];
    econ_format(s, &r.cash);
    tf_check_str(s, want, "cash", __FILE__, line);
}
#define CHECK_CASH(s) check_cash((s), (uint16_t)__LINE__)

static void test_new_run(void)
{
    char s[BN_FMT_LEN];

    world_init(&w, 1u);
    econ_new_run(&r, &w, NULL);
    CHECK_EQ16(r.stage, 1);
    CHECK(bn_is_zero(&r.cash));
    CHECK_EQ16(w.owned[BALL_BASIC], 1);             /* the free ball */
    CHECK_EQ16(w.nballs, 1);
    econ_format(s, &r.ball_price[BALL_BASIC]);
    CHECK_STR(s, "10");
    /* Basic power 4 vs stage-1 HP 4/8/16: 1, 2 and 4 hits */
    CHECK_EQ16(w.dmg[BALL_BASIC][BRICK_LARGE], HP_FULL);
    CHECK_EQ16(w.dmg[BALL_BASIC][BRICK_RECT], 32768u);
    CHECK_EQ16(w.dmg[BALL_BASIC][BRICK_SMALL], 16384u);
}

static void test_collect_and_buy(void)
{
    char s[BN_FMT_LEN];

    world_init(&w, 1u);
    econ_new_run(&r, &w, NULL);

    /* 3 large (1 each) + 1 small cash brick (5 x 5) = 28 */
    w.field.kills[BRICK_LARGE] = 3;
    w.field.kills[BRICK_SMALL] = 1;
    w.field.cash_kills[BRICK_SMALL] = 1;
    econ_collect(&r, &w);
    CHECK_CASH("28");
    CHECK_EQ32(r.bricks_destroyed, 4u);

    CHECK(econ_buy_ball(&r, &w, BALL_BASIC));
    CHECK_CASH("18");
    CHECK_EQ16(w.owned[BALL_BASIC], 2);
    econ_format(s, &r.ball_price[BALL_BASIC]);
    CHECK_STR(s, "11");                              /* 10 x 1.2 = 11.999.. shown truncated */

    CHECK(econ_buy_upgrade(&r, &w, BALL_BASIC, UPG_POWER));
    CHECK_CASH("3");
    CHECK_EQ16(r.level[BALL_BASIC][UPG_POWER], 1);
    econ_format(s, &r.power[BALL_BASIC]);
    CHECK_STR(s, "8");
    CHECK_EQ16(w.dmg[BALL_BASIC][BRICK_RECT], HP_FULL);   /* 8 vs 8: one hit now */

    CHECK(!econ_buy_ball(&r, &w, BALL_HEAVY));       /* can't afford 150 */
    CHECK_CASH("3");

    /* bulk buy stops when the money runs out */
    w.field.kills[BRICK_SMALL] = 20;                 /* +100 */
    econ_collect(&r, &w);
    CHECK_EQ16(econ_buy_ball_n(&r, &w, BALL_BASIC, 10u), 5u);   /* 12+14.4+17.3+20.7+24.9 = 89.3 <= 103 */
}

static void test_stage_and_speed(void)
{
    world_init(&w, 1u);
    econ_new_run(&r, &w, NULL);
    econ_next_stage(&r, &w);
    CHECK_EQ16(r.stage, 2);
    /* growth compounds from small values thanks to the fixed-point fraction */
    CHECK(bn_cmp(&r.hp[BRICK_LARGE], &r.power[BALL_BASIC]) > 0);    /* 4.6 > 4 */
    CHECK_EQ16(w.dmg[BALL_BASIC][BRICK_LARGE], 56992u);               /* 4/4.5996 of full HP */

    /* speed: +12.5% of base per level, capped at 255 units per tick */
    CHECK_EQ16(econ_speed_for(BALL_BASIC, 0), 96);
    CHECK_EQ16(econ_speed_for(BALL_BASIC, 8), 192);
    CHECK_EQ16(econ_speed_for(BALL_BASIC, 13), 252);
    CHECK_EQ16(econ_speed_for(BALL_BASIC, 14), 255);
    r.level[BALL_BASIC][UPG_SPEED] = 14;
    CHECK(econ_upgrade_maxed(&r, BALL_BASIC, UPG_SPEED));
    r.level[BALL_BASIC][UPG_SPEED] = 13;
    CHECK(!econ_upgrade_maxed(&r, BALL_BASIC, UPG_SPEED));
}

static bool same_bn(const BigNum *a, const BigNum *b)
{
    return a->m == b->m && a->e == b->e;
}

/* Bot-played run, then: cached prices == recomputed from scratch, and a
   golden checksum that the Z80 must reproduce. */
static void test_economy_crosscheck(void)
{
    uint16_t tick;
    uint8_t t, k, s;
    bool same = true;

    world_init(&w, 1u);
    econ_new_run(&r, &w, NULL);
    for (tick = 1; tick <= 1500u; tick++) {
        world_step(&w);
        if (tick % 10u == 0u) econ_collect(&r, &w);
        if (w.field.alive == 0u) econ_next_stage(&r, &w);
        if (tick % SIM_HZ == 0u) (void)autoplay_step(&r, &w, 32u);
    }

    r2 = r;
    econ_refresh(&r2, &w);
    for (t = 0; t < BALL_TYPES; t++) {
        same = same && same_bn(&r.ball_price[t], &r2.ball_price[t]) && same_bn(&r.power[t], &r2.power[t]);
        for (k = 0; k < UPG_KINDS; k++) same = same && same_bn(&r.upg_price[t][k], &r2.upg_price[t][k]);
    }
    for (s = 0; s < BRICK_SIZES; s++)
        same = same && same_bn(&r.hp[s], &r2.hp[s]) && same_bn(&r.reward[s], &r2.reward[s]);
    CHECK(same);

    CHECK_EQ16(econ_checksum(&r), 0x0268);
    CHECK_EQ16(r.stage, 2);
    CHECK_EQ16(world_checksum(&w), 0x13E6);
}

void test_economy(void)
{
    test_new_run();
    test_collect_and_buy();
    test_stage_and_speed();
    test_economy_crosscheck();
}
