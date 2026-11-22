/* Save game tests - run on PC and Z80 (the byte format is cross-platform). */
#include "testfw.h"
#include "tests.h"
#include "autoplay.h"
#include "save.h"

static World w, w2;
static Run r, r2, r3;
static Meta m, m2;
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
    meta_init(&m);
    give(&m.pp, 1234u);
    give(&m.diamonds, 56u);
    m.level[0] = 3u;
    m.level[PU_COUNT - 1u] = 1u;
    m.stars[BALL_HEAVY] = 2u;
    m.unlocked = (uint8_t)((1u << BALL_BASIC) | (1u << BALL_HEAVY));
    m.prestiges = 7u;
    m.best_stage = 88u;
    meta_start_run(&m, &r, &w);
    for (tick = 1; tick <= 1500u; tick++) {
        world_step(&w);
        if (tick % 10u == 0u) { econ_collect(&r, &w); meta_bank(&m, &r); }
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
    save_pack(slot[0], 5u, &m, &r, &w, 0u);

    world_init(&w2, 9u);                    /* different seed: nothing carried over */
    CHECK_EQ16(save_unpack(slot[0], &m2, &r2, &w2), 0u);
    CHECK_EQ16(meta_checksum(&m2), meta_checksum(&m));
    CHECK_EQ16(econ_checksum(&r2), econ_checksum(&r));     /* includes recomputed prices */
    CHECK_EQ16(r2.stage, r.stage);
    CHECK_EQ16(r2.mods.start_stage, r.mods.start_stage);
    for (t = 0; t < BALL_TYPES; t++) same = same && w2.owned[t] == w.owned[t];
    CHECK(same);
    CHECK_EQ16(w2.nballs, w.nballs);
    CHECK_EQ16(w2.field.alive, w2.field.count);            /* the stage starts fresh */
    CHECK(cache_matches_recompute());

    /* golden: the packed bytes' checksum, so PC and Z80 write identical saves */
    CHECK_EQ16((uint16_t)(slot[0][SAVE_SLOT_SIZE - 2u] | (slot[0][SAVE_SLOT_SIZE - 1u] << 8)), 0x472D);
}

static void test_slots(void)
{
    uint16_t seq = 0, i;

    make_game();
    for (i = 0; i < SAVE_SLOT_SIZE; i++) { slot[0][i] = 0x00u; slot[1][i] = 0xFFu; }
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), SAVE_SLOTS);     /* blank SRAM */

    save_pack(slot[0], 1u, &m, &r, &w, 0u);
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 0u);
    CHECK_EQ16(seq, 1u);
    save_pack(slot[1], 2u, &m, &r, &w, 0u);
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 1u);
    CHECK_EQ16(seq, 2u);

    slot[1][20] ^= 0x10u;                                           /* corrupt the newest */
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 0u);
    slot[0][SAVE_SLOT_SIZE - 1u] ^= 0x01u;                          /* and the other */
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), SAVE_SLOTS);

    save_pack(slot[0], 0xFFFFu, &m, &r, &w, 0u);                    /* wrap-around */
    save_pack(slot[1], 0x0000u, &m, &r, &w, 0u);
    CHECK_EQ16(save_newest(slot[0], slot[1], &seq), 1u);

    save_pack(slot[1], 3u, &m, &r, &w, 0u);
    slot[1][2] = SAVE_VERSION + 1u;                                 /* other version */
    CHECK(!save_valid(slot[1], &seq));
}

static void test_between_runs(void)
{
    make_game();
    (void)meta_end_run(&m, &r, &w);
    save_pack(slot[0], 9u, &m, &r, &w, SAVE_BETWEEN_RUNS);
    world_init(&w2, 9u);
    CHECK_EQ16(save_unpack(slot[0], &m2, &r2, &w2), SAVE_BETWEEN_RUNS);
    CHECK_EQ16(meta_checksum(&m2), meta_checksum(&m));
    CHECK(bn_is_zero(&r2.cash));                             /* a fresh run from Meta */
}

void test_save(void)
{
    test_round_trip();
    test_slots();
    test_between_runs();
}
