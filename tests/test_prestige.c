/* Prestige / meta progression tests - run on PC and Z80. */
#include "testfw.h"
#include "tests.h"
#include "autoplay.h"

#define w (test_world[0])
#define r (test_run[0])
#define tm (test_meta[0])

static void give(BigNum *pool, uint32_t whole)
{
    BigNum v;
    econ_fixed(&v, whole);
    bn_add(pool, pool, &v);
}

static void check_fmt(const BigNum *a, const char *want, uint16_t line)
{
    char s[BN_FMT_LEN];
    econ_format(s, a);
    tf_check_str(s, want, "value", __FILE__, line);
}
#define CHECK_FMT(a, s) check_fmt((a), (s), (uint16_t)__LINE__)

static bool same_bn(const BigNum *a, const BigNum *b)
{
    return a->m == b->m && a->e == b->e;
}

/* The prestige caches, stepped on each purchase == meta_refresh from 0. */
static bool meta_cache_ok(const Meta *a)
{
    Meta *b = &test_meta[1];
    uint8_t i;
    bool same;

    *b = *a;
    meta_refresh(b);
    same = same_bn(&a->dmg_mult, &b->dmg_mult) && same_bn(&a->cash_mult, &b->cash_mult);
    for (i = 0; i < PU_COUNT; i++) same = same && same_bn(&a->up_price[i], &b->up_price[i]);
    for (i = 0; i < BALL_TYPES; i++)
        same = same && same_bn(&a->star_price[i], &b->star_price[i])
                    && same_bn(&a->star_mult[i], &b->star_mult[i]);
    return same;
}

static void test_points(void)
{
    BigNum p;

    prestige_points(24u, &p);
    CHECK(bn_is_zero(&p));
    prestige_points(25u, &p);
    CHECK_FMT(&p, "1");
    prestige_points(35u, &p);                    /* 1.1^10 = 2.59 */
    CHECK_FMT(&p, "2");
    prestige_points(100u, &p);                   /* (4506/4096)^75: Q4.12 x1.1 is 1.100098 */
    CHECK_FMT(&p, "1280");
}

static void test_fresh_save(void)
{
    world_init(&w, 1u);
    meta_init(&tm);
    meta_start_run(&tm, &r, &w);
    CHECK_EQ16(r.mods.ball_cap, BALL_CAP_START);
    CHECK_EQ16(r.mods.unlocked, 1u << BALL_BASIC);
    CHECK_EQ16(r.stage, 1);
    CHECK_EQ16(w.owned[BALL_BASIC], 1);

    /* locked types can't be bought, whatever the cash */
    give(&r.cash, 1000000uL);
    CHECK(!econ_buy_ball(&r, &w, BALL_HEAVY));
    CHECK(!econ_buy_upgrade(&r, &w, BALL_HEAVY, UPG_POWER));

    /* the cap holds */
    (void)econ_buy_ball_n(&r, &w, BALL_BASIC, 255u);
    CHECK_EQ16(w.owned[BALL_BASIC], BALL_CAP_START);
}

static void test_shops(void)
{
    BigNum price;

    world_init(&w, 1u);
    meta_init(&tm);

    /* prestige shop: damage x1.25 */
    CHECK(!meta_buy_upgrade(&tm, PU_DAMAGE));     /* no PP yet */
    give(&tm.pp, 10u);
    CHECK(meta_buy_upgrade(&tm, PU_DAMAGE));
    CHECK_FMT(&tm.pp, "9");
    meta_upgrade_price(&tm, PU_DAMAGE, &price);
    CHECK_FMT(&price, "1");                      /* 1 x 1.6 = 1.6 */
    CHECK(meta_buy_upgrade(&tm, PU_CAPACITY));    /* 3 PP */
    CHECK(meta_buy_upgrade(&tm, PU_HEADSTART));   /* 5 PP (of the 6 left) */
    meta_start_run(&tm, &r, &w);
    CHECK_FMT(&r.power[BALL_BASIC], "5");        /* 4 x 1.25 */
    CHECK_EQ16(r.mods.ball_cap, BALL_CAP_START + BALL_CAP_STEP);
    CHECK_EQ16(r.stage, 6);                      /* head start: 1 + 5 */

    /* diamond shop: unlocks, then stars */
    give(&tm.diamonds, 30u);
    CHECK(!meta_buy_star(&tm, BALL_HEAVY));       /* locked */
    CHECK(meta_buy_unlock(&tm, BALL_HEAVY));      /* 25 */
    CHECK(!meta_buy_unlock(&tm, BALL_HEAVY));     /* already */
    CHECK(!meta_buy_star(&tm, BALL_HEAVY));       /* 25 needed, 5 left */
    CHECK_FMT(&tm.diamonds, "5");
    meta_reapply(&tm, &r, &w);
    CHECK((r.mods.unlocked >> BALL_HEAVY) & 1u);
    CHECK_EQ16(r.stage, 6);                      /* re-applying keeps the run going */
}

static void test_prestige_flow(void)
{
    BigNum before;

    world_init(&w, 1u);
    meta_init(&tm);
    meta_start_run(&tm, &r, &w);
    CHECK(!meta_can_prestige(&r));
    while (r.stage < 30u) {
        BigNum p;
        econ_next_stage(&r, &w);
        prestige_points(r.stage, &p);
        if (!same_bn(&r.pp_gain, &p)) break;     /* stepped == from scratch */
    }
    CHECK_EQ16(r.stage, 30u);
    CHECK(meta_can_prestige(&r));
    r.diamonds = 7;
    before = tm.pp;
    meta_prestige(&tm, &r, &w);
    CHECK(bn_cmp(&tm.pp, &before) > 0);
    CHECK_FMT(&tm.pp, "1");                       /* 1.1^5 = 1.61 */
    CHECK_FMT(&tm.diamonds, "7");                 /* banked */
    CHECK_EQ16(tm.prestiges, 1);
    CHECK_EQ16(tm.best_stage, 30);
    CHECK_EQ16(r.stage, 1);                      /* new run */
    CHECK(bn_is_zero(&r.cash));
}

/* Two runs with a prestige between: PC and Z80 must agree exactly. */
static void test_prestige_crosscheck(void)
{
    uint16_t tick;
    uint8_t run;

    world_init(&w, 5u);
    meta_init(&tm);
    give(&tm.diamonds, 100u);                     /* exercise unlocks and stars */
    meta_start_run(&tm, &r, &w);
    for (run = 0; run < 2u; run++) {
        for (tick = 1; tick <= 600u; tick++) {
            world_step(&w);
            if (tick % 10u == 0u) { econ_collect(&r, &w); meta_bank(&tm, &r); }
            if (w.field.alive == 0u) econ_next_stage(&r, &w);
            if (tick % SIM_HZ == 0u) (void)autoplay_step(&r, &w, 32u);
        }
        while (!meta_can_prestige(&r)) econ_next_stage(&r, &w);
        CHECK(meta_end_run(&tm, &r, &w));
        (void)autoplay_meta(&tm);
        meta_start_run(&tm, &r, &w);
    }
    CHECK(meta_cache_ok(&tm));                    /* after the bot's purchases */
    CHECK_EQ16(meta_checksum(&tm), 0x1801);
    CHECK_EQ16(econ_checksum(&r), 0xFAFE);
}

void test_prestige(void)
{
    test_points();
    test_fresh_save();
    test_shops();
    test_prestige_flow();
    test_prestige_crosscheck();
}
