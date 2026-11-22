/* Save game tests - run on PC and Z80 (the byte format is cross-platform). */
#include "testfw.h"
#include "tests.h"
#include "autoplay.h"
#include "save.h"

#define w  (test_world[0])
#define w2 (test_world[1])
#define r  (test_run[0])
#define r2 (test_run[1])
#define r3 (test_run[2])
#define tm (test_meta[0])
#define tm2 (test_meta[1])
static uint8_t slot[SAVE_SLOTS][SAVE_SLOT_SIZE];

static void give(BigNum *pool, uint32_t whole)
{
    BigNum v;
    econ_fixed(&v, whole);
    bn_add(pool, pool, &v);
}

/* A run with some of everything: prestige state, a bot-played run, a sale. */
static void make_game(void)
{
    uint16_t tick;

    world_init(&w, 3u);
    meta_init(&tm);
    give(&tm.pp, 1234u);
    give(&tm.diamonds, 56u);
    tm.level[0] = 3u;
    tm.level[PU_COUNT - 1u] = 1u;
    tm.stars[BALL_HEAVY] = 2u;
    tm.unlocked = (uint8_t)((1u << BALL_BASIC) | (1u << BALL_HEAVY));
    tm.prestiges = 7u;
    tm.best_stage = 88u;
    meta_refresh(&tm);
    meta_start_run(&tm, &r, &w);
    for (tick = 1; tick <= 1500u; tick++) {
        world_step(&w);
        if (tick % 10u == 0u) { econ_collect(&r, &w); meta_bank(&tm, &r); }
        if (w.field.alive == 0u) econ_next_stage(&r, &w);
        if (tick % SIM_HZ == 0u) (void)autoplay_step(&r, &w, 32u);
    }
    (void)econ_sell_ball(&r, &w, BALL_BASIC);
}

static bool same_bn(const BigNum *a, const BigNum *b)
{
    return a->m == b->m && a->e == b->e;
}

/* Every value a load takes from the cache == recomputed from scratch. */
static bool cache_matches_recompute(void)
{
    uint8_t t, k;
    bool same = true;

    r3 = r2;
    econ_refresh(&r3, &w2);
    for (t = 0; t < BRICK_SIZES; t++)
        same = same && same_bn(&r2.hp[t], &r3.hp[t]) && same_bn(&r2.reward[t], &r3.reward[t])
                    && same_bn(&r2.reward_paid[t], &r3.reward_paid[t]);
    same = same && same_bn(&r2.pp_gain, &r3.pp_gain);
    for (t = 0; t < BALL_TYPES; t++) {
        same = same && same_bn(&r2.ball_price[t], &r3.ball_price[t])
                    && same_bn(&r2.last_paid[t], &r3.last_paid[t])
                    && same_bn(&r2.power[t], &r3.power[t]);
        for (k = 0; k < UPG_KINDS; k++) same = same && same_bn(&r2.upg_price[t][k], &r3.upg_price[t][k]);
        for (k = 0; k <= (uint8_t)(r2.bought[t] >> PRICE_CKPT_SHIFT); k++)
            same = same && same_bn(&r2.price_ckpt[t][k], &r3.price_ckpt[t][k]);
    }
    return same;
}

static void test_round_trip(void)
{
    uint8_t t;
    bool same = true;

    make_game();
    save_pack(slot[0], 5u, &tm, &r, &w, 0u);

    world_init(&w2, 9u);                    /* different seed: nothing carried over */
    CHECK_EQ16(save_unpack(slot[0], &tm2, &r2, &w2), 0u);
    CHECK_EQ16(meta_checksum(&tm2), meta_checksum(&tm));
    CHECK_EQ16(econ_checksum(&r2), econ_checksum(&r));     /* includes recomputed prices */
    CHECK_EQ16(r2.stage, r.stage);
    CHECK_EQ16(r2.mods.start_stage, r.mods.start_stage);
    for (t = 0; t < BALL_TYPES; t++) same = same && w2.owned[t] == w.owned[t];
    CHECK(same);
    CHECK_EQ16(w2.nballs, w.nballs);
    CHECK_EQ16(w2.field.alive, w2.field.count);            /* the stage starts fresh */
    CHECK(cache_matches_recompute());
    {   /* the prestige caches came back as saved */
        uint8_t i;
        bool ok = same_bn(&tm2.dmg_mult, &tm.dmg_mult) && same_bn(&tm2.cash_mult, &tm.cash_mult);
        for (i = 0; i < PU_COUNT; i++) ok = ok && same_bn(&tm2.up_price[i], &tm.up_price[i]);
        for (i = 0; i < BALL_TYPES; i++)
            ok = ok && same_bn(&tm2.star_price[i], &tm.star_price[i]) && same_bn(&tm2.star_mult[i], &tm.star_mult[i]);
        CHECK(ok);
    }

    /* golden: the packed bytes' checksum, so PC and Z80 write identical saves */
    CHECK_EQ16((uint16_t)(slot[0][SAVE_SLOT_SIZE - 2u] | (slot[0][SAVE_SLOT_SIZE - 1u] << 8)), 0xD42F);
}

static void test_slots(void)
{
    uint16_t seq = 0, i;

    make_game();
    for (i = 0; i < SAVE_SLOT_SIZE; i++) { slot[0][i] = 0x00u; slot[1][i] = 0xFFu; }
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), SAVE_SLOTS);     /* blank SRAM */

    save_pack(slot[0], 1u, &tm, &r, &w, 0u);
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 0u);
    CHECK_EQ16(seq, 1u);
    save_pack(slot[1], 2u, &tm, &r, &w, 0u);
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 1u);
    CHECK_EQ16(seq, 2u);

    slot[1][20] ^= 0x10u;                                           /* corrupt the newest */
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 0u);
    slot[0][SAVE_SLOT_SIZE - 1u] ^= 0x01u;                          /* and the other */
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), SAVE_SLOTS);

    save_pack(slot[0], 0xFFFFu, &tm, &r, &w, 0u);                    /* wrap-around */
    save_pack(slot[1], 0x0000u, &tm, &r, &w, 0u);
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 1u);

    save_pack(slot[1], 3u, &tm, &r, &w, 0u);
    slot[1][2] = SAVE_VERSION + 1u;                                 /* other version */
    CHECK(!save_valid(slot[1], &seq));
}

static void test_between_runs(void)
{
    make_game();
    (void)meta_end_run(&tm, &r, &w);
    save_pack(slot[0], 9u, &tm, &r, &w, SAVE_BETWEEN_RUNS);
    world_init(&w2, 9u);
    CHECK_EQ16(save_unpack(slot[0], &tm2, &r2, &w2), SAVE_BETWEEN_RUNS);
    CHECK_EQ16(meta_checksum(&tm2), meta_checksum(&tm));
    CHECK(bn_is_zero(&r2.cash));                             /* a fresh run from Meta */
}

void test_save(void)
{
    test_round_trip();
    test_slots();
    test_between_runs();
}
