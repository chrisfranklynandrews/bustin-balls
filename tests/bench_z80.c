/*
 * Z80 micro-benchmarks, run under ucsim by tools/z80bench.sh.
 * Built once per operation (-DOP=n) and per loop count (-DN=0 / -DN=100);
 * the script divides the tick difference by N.
 * Inputs are volatile so the compiler can't fold the work away.
 */
#include "bb_types.h"
#include "bignum.h"
#include "rng.h"
#include "world.h"
#include "levels.h"
#include "seek.h"
#include "save.h"
#include "field_build.h"
#include "level_data.h"

__sfr __at 0xff sif;

static World world;
#if OP >= 20 && OP <= 28
static Run brun;
static Meta bmeta;
static uint8_t bslot[SAVE_SLOT_SIZE];
#endif

volatile uint32_t v_u32a = 123456789uL, v_u32b = 987654uL;
volatile uint16_t v_u16a = 40000u, v_u16b = 1234u;
volatile uint32_t sink32;
volatile uint16_t sink16;

int main(void)
{
    BigNum a, b, big, small, r;
    Rng g;
    char s[BN_FMT_LEN];
    uint16_t i;

    /* setup (included in both N=0 and N=100 runs, so it cancels out) */
    bn_from_u32(&a, v_u32a);
    bn_shl(&a, &a, 50u);                 /* ~1.4e23, normalised */
    bn_from_u32(&b, v_u32b);
    bn_shl(&b, &b, 60u);                 /* ~1.1e24, different exponent */
    bn_pow10(&big, 75u);
    bn_from_u32(&small, 123456uL);
#if OP >= 35 && OP <= 39
    BigNum p17, exact;
    uint16_t sci_m = 0, sci_e = 0;
    bn_pow10(&p17, 17u);                 /* what bn_to_sci divides a by */
    bn_from_u32(&exact, 12345678uL);
    (void)p17; (void)exact; (void)sci_m; (void)sci_e;
#endif
    rng_seed(&g, 1u);
    (void)s;
#if OP == 16
    world_init(&world, 5u);
#ifndef NOLEVEL
    level_load_test(&world.field, 0);
#endif
    for (i = 0; i < MAX_BALLS; i++) {
        (void)world_add_ball(&world, (uint8_t)(i & 3u));
        world_set_damage(&world, (uint8_t)(i & 3u), (uint8_t)(i % 3u), 1u); /* bricks survive */
    }
    for (i = 0; i < 200u; i++) world_step(&world);   /* spread the balls out first */
#endif
#if OP == 18 || OP == 19
    world_init(&world, 5u);
    level_load_test(&world.field, 0);
    (void)world_add_ball(&world, BALL_SEEKING);
    world.balls[0].tgt = BRICK_NONE;
    world_seek(&world, &world.balls[0]);              /* pick a target */
#endif
#if OP == 20 || OP == 22 || OP == 25 || (OP >= 26 && OP <= 28)
    /* a late-game save: 250 balls bought, upgrade levels in the 30s-60s */
    world_init(&world, 5u);
    meta_init(&bmeta);
    bmeta.unlocked = 0x0Fu;
    meta_start_run(&bmeta, &brun, &world);
    brun.stage = (OP >= 26) ? 90u : 150u;
    brun.bought[0] = 100u; brun.bought[1] = 60u; brun.bought[2] = 50u; brun.bought[3] = 40u;
    for (i = 0; i < BALL_TYPES; i++) {
        world_set_owned(&world, (uint8_t)i, brun.bought[i]);
        brun.level[i][0] = 14u;
        brun.level[i][1] = 60u;
    }
    econ_refresh(&brun, &world);         /* real cached values for that state */
    save_pack(bslot, 1u, &bmeta, &brun, &world, 0u);
#endif
#if OP == 23
    meta_init(&bmeta);
    bmeta.level[PU_DAMAGE] = 100u;
    bmeta.level[PU_CASH] = 100u;
    for (i = 0; i < BALL_TYPES; i++) bmeta.stars[i] = 50u;
    meta_refresh(&bmeta);
#endif
#if OP == 17
    /* full real pool plus hidden balls up to 255 owned (the SMS worst case) */
    world_init(&world, 5u);
    level_load_test(&world.field, 0);
    world_set_owned(&world, BALL_BASIC, 255u);
    for (i = 0; i < BRICK_SIZES; i++) world_set_damage(&world, BALL_BASIC, (uint8_t)i, 1u);
    for (i = 0; i < 200u; i++) world_step(&world);
#endif

    for (i = 0; i < N; i++) {
#if OP == 0
        /* empty loop */
#elif OP == 1
        sink16 = rng_next(&g);
#elif OP == 2
        sink16 = (uint16_t)(v_u16a - v_u16b);
#elif OP == 3
        sink32 = v_u32a + v_u32b;
#elif OP == 4
        sink32 = v_u32a * v_u32b;
#elif OP == 5
        sink32 = (uint32_t)v_u16a * v_u16b;
#elif OP == 6
        bn_add(&r, &a, &a);
#elif OP == 7
        bn_add(&r, &a, &b);
#elif OP == 8
        bn_sub(&r, &b, &a);
#elif OP == 9
        sink16 = (uint16_t)bn_cmp(&a, &b);
#elif OP == 10
        bn_mul(&r, &a, &b);
#elif OP == 11
        bn_mul_u16(&r, &a, v_u16b);
#elif OP == 12
        bn_shl(&r, &small, 40u);
#elif OP == 13
        bn_pow10(&r, 250u);
#elif OP == 14
        bn_format(s, &big);
#elif OP == 15
        bn_format(s, &small);
#elif OP == 16
        /* one tick with a full real pool (MAX_BALLS) on the test layout */
        world_step(&world);
#elif OP == 17
        /* one tick: full real pool + hidden hits for the rest of 255 */
        world_step(&world);
#elif OP == 18
        /* Seeking re-aim at a live target (the usual case) */
        world_seek(&world, &world.balls[0]);
#elif OP == 20
        /* loading that save: cached prices read back, the stage rebuilt */
        (void)save_unpack(bslot, &bmeta, &brun, &world);
#elif OP == 21
        /* starting a run with a stage-96 head start (closing the shop after a prestige) */
        {
            RunMods mods;
            econ_mods_default(&mods);
            mods.start_stage = 96u;
            econ_new_run(&brun, &world, &mods);
        }
#elif OP == 22
        /* writing that save into RAM (before the copy to SRAM) */
        save_pack(bslot, 2u, &bmeta, &brun, &world, 0u);
#elif OP == 23
        /* prestige modifiers with damage/cash level 100 and 50 stars per type */
        {
            RunMods mods;
            meta_mods(&bmeta, &mods);
        }
#elif OP == 24
        /* slow reference PP at stage 300 (tests and PC bot only; the game caches it) */
        prestige_points(300u, &r);
#elif OP == 25
        /* closing the menu after a prestige purchase, late game */
        meta_reapply(&bmeta, &brun, &world);
#elif OP == 26
        /* a stage clear at stage 90, late game (the SMS stage-change hitch) */
        econ_next_stage(&brun, &world);
#elif OP == 27
        /* its layout load alone */
        level_load_stage(&world.field, 91u);
#elif OP == 28
        /* one damage-per-hit conversion (econ_next_stage does 12) */
        sink16 = hp_units_per_hit(&brun.power[1], &brun.hp_level[2]);
#elif OP == 29
        field_clear(&world.field);
#elif OP == 30
        sink16 = level_pick(91u, 20u);
#elif OP == 31
        level_data_build(&world.field, 4u);      /* a hand-made layout */
#elif OP == 32
        level_load_test(&world.field, 91u);      /* the procedural layout */
#elif OP == 33
        bn_format_hud(s, &a);                    /* ~1.4e23: suffix path */
#elif OP == 34
        bn_format_hud(s, &big);                  /* 1e75: "1.00e75" */
#elif OP == 35
        bn_pow10(&r, 17u);                       /* bn_to_sci's power for a */
#elif OP == 36
        sink32 = bn_div_u32(&a, &p17);           /* and its division */
#elif OP == 37
        bn_format_hud(s, &exact);                /* 12345678, exact (e == 0) */
#elif OP == 38
        bn_to_sci(&exact, &sci_m, &sci_e);       /* 12345678 */
#elif OP == 39
        bn_to_sci(&a, &sci_m, &sci_e);           /* ~1.4e23 */
#elif OP == 19
        /* Seeking re-aim that first picks a new target */
        world.balls[0].tgt = BRICK_NONE;
        world_seek(&world, &world.balls[0]);
#else
#error unknown OP
#endif
    }
    sif = 's';
    return 0;
}
