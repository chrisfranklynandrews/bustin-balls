/* Run economy tests - run on PC and Z80. Numbers follow economy.c's tables. */
#include "testfw.h"
#include "tests.h"
#include "autoplay.h"
#include "prestige.h"
#include "stage_table.h"
#include "levels.h"
#include "level_data.h"
#include "level_balance.h"
#include <string.h>

#define w  (test_world[0])
#define r  (test_run[0])
#define r2 (test_run[1])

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

/* Cached ball prices (price, last paid, checkpoints) == from scratch. */
static bool prices_match(void)
{
    uint8_t t;
    bool same = true;

    r2 = r;
    econ_refresh(&r2, &w);
    for (t = 0; t < BALL_TYPES; t++)
        same = same && same_bn(&r.ball_price[t], &r2.ball_price[t])
                    && same_bn(&r.last_paid[t], &r2.last_paid[t]);
    return same;
}

static void test_sell(void)
{
    char s[BN_FMT_LEN];
    BigNum refund;
    uint8_t i;
    bool same = true;

    world_init(&w, 1u);
    econ_new_run(&r, &w, NULL);
    econ_fixed(&r.cash, 100u);

    /* the free ball alone can't be sold: a run always keeps one ball */
    CHECK(!econ_can_sell_ball(&r, &w, BALL_BASIC));
    CHECK(!econ_can_sell_ball(&r, &w, BALL_HEAVY));     /* none owned */

    CHECK_EQ16(econ_buy_ball_n(&r, &w, BALL_BASIC, 3u), 3u);   /* 10 + 12 + 14.4 */
    CHECK_CASH("63");                                  /* 63.6 */
    econ_sell_refund(&r, BALL_BASIC, &refund);
    econ_format(s, &refund);
    CHECK_STR(s, "7");                                 /* half of 14.4 */
    CHECK(econ_sell_ball(&r, &w, BALL_BASIC));
    CHECK_CASH("70");                                  /* 63.6 + 7.2 = 70.8 */
    CHECK_EQ16(w.owned[BALL_BASIC], 3);
    CHECK_EQ16(r.bought[BALL_BASIC], 2);
    econ_format(s, &r.ball_price[BALL_BASIC]);
    CHECK_STR(s, "14");                                /* back to 14.4 */
    CHECK(prices_match());

    CHECK(econ_sell_ball(&r, &w, BALL_BASIC));         /* +6 */
    CHECK(econ_sell_ball(&r, &w, BALL_BASIC));         /* +5 */
    CHECK_CASH("81");                                  /* 70.8 + 6 + 5 = 81.8 (truncated steps) */
    CHECK_EQ16(r.bought[BALL_BASIC], 0);
    CHECK(bn_is_zero(&r.last_paid[BALL_BASIC]));
    CHECK(!econ_sell_ball(&r, &w, BALL_BASIC));        /* the last ball stays */
    CHECK(prices_match());

    /* free balls (starting Basics) go for nothing */
    world_set_owned(&w, BALL_BASIC, 3u);
    CHECK(econ_sell_ball(&r, &w, BALL_BASIC));
    CHECK_CASH("81");
    CHECK_EQ16(w.owned[BALL_BASIC], 2);

    /* across checkpoints: buy 40, sell back to 0, prices match at every step */
    econ_fixed(&r.cash, 1000000u);
    CHECK_EQ16(econ_buy_ball_n(&r, &w, BALL_BASIC, 40u), 40u);
    CHECK_EQ16(econ_buy_ball_n(&r, &w, BALL_HEAVY, 17u), 17u);
    CHECK(prices_match());
    for (i = 0; i < 40u; i++) {
        CHECK(econ_sell_ball(&r, &w, BALL_BASIC));
        if ((i & 3u) == 0u || r.bought[BALL_BASIC] < 3u) same = same && prices_match();
    }
    for (i = 0; i < 17u; i++) CHECK(econ_sell_ball(&r, &w, BALL_HEAVY));
    CHECK(same && prices_match());
    CHECK_EQ16(w.owned[BALL_HEAVY], 0);
    CHECK_EQ16(w.owned[BALL_BASIC], 2);
    CHECK_EQ16(econ_checksum(&r), 0x8F1B);             /* golden: PC == Z80 */
}

/* This stage's HP and pay as the layout's scales make them (level_balance.h). */
static bool level_scaled(const Run *a)
{
    uint16_t hp, pay;
    uint8_t s;
    BigNum v;
    bool ok = true;

    level_stage_balance(a->stage, &hp, &pay);
    for (s = 0; s < BRICK_SIZES; s++) {
        bn_mul_q12(&v, &a->hp[s], hp);
        ok = ok && same_bn(&v, &a->hp_level[s]);
        econ_mul_fixed(&v, &a->reward[s], &a->mods.cash_mult);
        bn_mul_q12(&v, &v, pay);
        ok = ok && same_bn(&v, &a->reward_paid[s]);
    }
    return ok && a->pay_scale == pay;
}

/* Per-level HP and pay scales: x1 for stage 1 and the procedural layout,
   applied on every stage change, rebuilt by econ_refresh_light (what a
   loaded save runs), and a bot-played golden through scaled stages. */
static void test_level_scales(void)
{
    RunMods mods;
    uint16_t stage, hp, pay, tick;
    uint8_t n = (uint8_t)(level_data_count() + LEVEL_PROCEDURAL);
    bool ok = true, scaled = false, procedural = false;

    level_stage_balance(1u, &hp, &pay);
    CHECK(hp == LEVEL_SCALE_ONE && pay == LEVEL_SCALE_ONE);
    for (stage = 2; stage < 2u + n; stage++)
        if (level_for_stage(stage) == level_data_count()) {
            level_stage_balance(stage, &hp, &pay);
            procedural = hp == LEVEL_SCALE_ONE && pay == LEVEL_SCALE_ONE;
        }
    CHECK(procedural);

    world_init(&w, 3u);
    econ_new_run(&r, &w, NULL);
    for (stage = 1; stage < 2u + n; stage++) {
        level_stage_balance(r.stage, &hp, &pay);
        if (hp != LEVEL_SCALE_ONE || pay != LEVEL_SCALE_ONE) scaled = true;
        ok = ok && level_scaled(&r);
        r2 = r;
        memset(r2.hp_level, 0, sizeof r2.hp_level);
        memset(r2.reward_paid, 0, sizeof r2.reward_paid);
        r2.pay_scale = 0;
        econ_refresh_light(&r2, &w);
        ok = ok && level_scaled(&r2);
        econ_next_stage(&r, &w);
    }
    CHECK(ok);
    CHECK(scaled);

    /* golden: the bot plays from stage 2 with 12 balls */
    world_init(&w, 1u);
    econ_mods_default(&mods);
    mods.start_stage = 2;
    mods.start_balls = 12;
    econ_new_run(&r, &w, &mods);
    for (tick = 1; tick <= 3000u; tick++) {
        world_step(&w);
        if (tick % 10u == 0u) econ_collect(&r, &w);
        if (w.field.alive == 0u) econ_next_stage(&r, &w);
        if (tick % SIM_HZ == 0u) (void)autoplay_step(&r, &w, 32u);
    }
    CHECK(r.stage > 3u);
    CHECK(level_scaled(&r));
    CHECK_EQ16(econ_checksum(&r), 0x5FDE);              /* golden: PC == Z80 */
    CHECK_EQ16(world_checksum(&w), 0x2F37);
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
    for (tick = 1; tick <= 2000u; tick++) {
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

    CHECK_EQ16(econ_checksum(&r), 0xD4D6);
    CHECK_EQ16(r.stage, 2);
    CHECK_EQ16(world_checksum(&w), 0xB16F);
}

/* The ROM stage table == stepping stage by stage from stage 1 (else: make
   stage-table), and a run past the table's end steps on from its last entry. */
static void test_stage_table(void)
{
    BigNum hp[BRICK_SIZES], reward[BRICK_SIZES], pp;
    RunMods mods;
    uint8_t s, k;
    bool same = true;

    world_init(&w, 1u);
    econ_new_run(&r, &w, NULL);                   /* stage 1 */
    for (k = 0; k < STAGE_CKPTS; k++) {
        while (r.stage < 1u + (uint16_t)k * STAGE_CKPT_STEP) econ_next_stage(&r, &w);
        stage_table_get(k, hp, reward, &pp);
        same = same && same_bn(&pp, &r.pp_gain);
        for (s = 0; s < BRICK_SIZES; s++)
            same = same && same_bn(&hp[s], &r.hp[s]) && same_bn(&reward[s], &r.reward[s]);
    }
    CHECK(same);

    /* a head start 9 stages past the table's end */
    econ_mods_default(&mods);
    mods.start_stage = (uint16_t)(1u + (STAGE_CKPTS - 1u) * STAGE_CKPT_STEP + 9u);
    econ_new_run(&r, &w, &mods);
    econ_stage_slow(mods.start_stage, hp, reward, &pp);
    same = same && same_bn(&pp, &r.pp_gain);
    for (s = 0; s < BRICK_SIZES; s++)
        same = same && same_bn(&hp[s], &r.hp[s]) && same_bn(&reward[s], &r.reward[s]);
    CHECK(same);
}

/* meta_reapply's light refresh == a r2 recompute with the new modifiers. */
static void test_reapply(void)
{
    uint16_t tick;
    uint8_t s;
    bool same = true;

    world_init(&w, 4u);
    meta_init(&test_meta[0]);
    meta_start_run(&test_meta[0], &r, &w);
    for (tick = 1; tick <= 800u; tick++) {
        world_step(&w);
        if (tick % 10u == 0u) econ_collect(&r, &w);
        if (w.field.alive == 0u) econ_next_stage(&r, &w);
        if (tick % SIM_HZ == 0u) (void)autoplay_step(&r, &w, 32u);
    }
    test_meta[0].level[PU_DAMAGE] = 4u;
    test_meta[0].level[PU_CASH] = 2u;
    test_meta[0].stars[BALL_BASIC] = 3u;
    meta_refresh(&test_meta[0]);
    meta_reapply(&test_meta[0], &r, &w);
    r2 = r;
    econ_refresh(&r2, &w);
    CHECK_EQ16(econ_checksum(&r), econ_checksum(&r2));     /* includes power */
    for (s = 0; s < BRICK_SIZES; s++)
        same = same && same_bn(&r.reward_paid[s], &r2.reward_paid[s]) && same_bn(&r.hp[s], &r2.hp[s]);
    CHECK(same);
}

void test_economy(void)
{
    test_stage_table();
    test_reapply();
    test_new_run();
    test_collect_and_buy();
    test_stage_and_speed();
    test_sell();
    test_economy_crosscheck();
    test_level_scales();
}
