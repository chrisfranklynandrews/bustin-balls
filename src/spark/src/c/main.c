/*
 * main.c - Spark front-end.
 *
 * Boot: zero _DATA (crt0 does not clear RAM), bring the video hardware
 * up (hidden sprites, black gradient - never undefined video state),
 * run the step-1 self-checks (32-bit helper vectors, RNG goldens, the
 * seeded boot-sequence golden, a save pack/unpack/repack round trip on
 * the scratch state), then start a new game (seed 1, a fresh run at
 * stage 1 - the same boot the SMS front-end does for a new save).
 *
 * Loop (step 2: field and balls; HUD/shop/menu come in step 3):
 *   spark_wait_vblank()   - VRAM writes only land in VBlank
 *   gfx_draw_dirty()      - sweep/dirty bricks (fx = hit flash, debris)
 *   gfx_draw_balls()      - sprite DMA for the current ball pool
 *   simulate()            - 50 ticks/s on the 60 Hz frame (5 in 6),
 *                           econ_collect 5x/s, stage clear advances
 * Drawing precedes the simulation so every VRAM write is issued inside
 * the VBlank window; the display trails the sim by one frame, which
 * nothing can see. Published for headless checks (see .noi symbols):
 * g_bb_stage / g_bb_alive / g_bb_ticks / g_bb_nballs, plus the boot
 * checks: g_bb_check_rng_1 == 0x3930, g_bb_check_rng_2 == 0xA9C0,
 * g_bb_world_golden_ok / g_bb_econ_golden_ok == 1 (0x9AFD / 0xFAF1,
 * test_boot_golden in tests/test_sim.c), save flags == 1, the 32-bit
 * helper failure counters == 0, and g_bb_done == 1 once boot checks pass.
 */
#include <string.h>

#include <spark/frame.h>

#include "core.h"
#include "economy.h"
#include "gfx.h"
#include "prestige.h"
#include "save.h"
#include "world.h"

/* bsszero.s: zero _DATA before any core code runs (crt0 does not clear
 * RAM; core caches such as level_pick's and bignum's SCI cache rely on
 * zero-initialised statics, which emulator RAM-zeroing would mask). */
extern void bb_zero_data(void);

/* sdcc32.s replacements for SDCC's _HOME helpers (see that file).
 * bb_mullong is __mullong under a name SDCC lets us declare uint32_t
 * (its builtin declaration of _mullong is signed long). */
extern uint32_t bb_mullong(uint32_t a, uint32_t b);
extern uint32_t _divulong(uint32_t a, uint32_t b);

uint32_t g_bb_mul_test; /* bb_mullong(0x12345678, 0x9ABCDEF0) == 0x242D2080 */
uint32_t g_bb_div_test; /* _divulong(0x12345678, 0x2B)       == 0x006C6144 */
uint8_t  g_bb_mul_failures;
uint8_t  g_bb_div_failures;

uint16_t g_bb_check_rng_1;
uint16_t g_bb_check_rng_2;
uint16_t g_bb_world_checksum;
uint16_t g_bb_econ_checksum;
uint16_t g_bb_save_seq;
uint8_t  g_bb_world_golden_ok;
uint8_t  g_bb_econ_golden_ok;
uint8_t  g_bb_save_valid;
uint8_t  g_bb_save_unpack_ok;
uint8_t  g_bb_save_econ_match;
uint8_t  g_bb_save_meta_match;
uint8_t  g_bb_done; /* 1 once the boot checks below have passed */

/* Live game state, published each frame for headless checks. */
uint16_t g_bb_stage;
uint8_t  g_bb_alive;
uint8_t  g_bb_nballs;
uint32_t g_bb_ticks;

static World   s_world;
static Meta    s_meta;
static Run     s_run;
static uint8_t s_save_buf[SAVE_SLOT_SIZE];

struct mulvec { uint32_t a, b, want; };
struct divvec { uint32_t a, b, want; };

static const struct mulvec s_mul_vecs[] = {
    { 0u,          0xFFFFFFFFu, 0u },
    { 1u,          0xFFFFFFFFu, 0xFFFFFFFFu },
    { 0xFFFFFFFFu, 0xFFFFFFFFu, 1u },
    { 0x80000000u, 2u,          0u },
    { 0x12345678u, 0x9ABCDEF0u, 0x242D2080u },
    { 0x00010001u, 0x00010001u, 0x00020001u },
    { 0u,          0u,          0u },
};

static const struct divvec s_div_vecs[] = {
    { 0u,          7u,          0u },
    { 5u,          10u,         0u },
    { 1u,          0x80000000u, 0u },
    { 0x12345678u, 43u,         0x006C6144u },
    { 0xFFFFFFFFu, 1u,          0xFFFFFFFFu },
    { 0xFFFFFFFFu, 0x80000000u, 1u },
    { 0x80000000u, 0x80000000u, 1u },
    { 0xDEADBEEFu, 0x1000u,     0x000DEADBu },
};

/* Order-sensitive byte hash of the packed save (repack must match it). */
static uint16_t buf_hash(const uint8_t *p, uint16_t n)
{
    uint16_t h = 0u;
    uint16_t i;

    for (i = 0u; i < n; i++)
        h = (uint16_t)(((uint16_t)(h << 1) | (uint16_t)(h >> 15)) ^ p[i]);
    return h;
}

/* The step-1 boot checks, on the scratch state (the game start after
 * this re-initialises the same objects). */
static void boot_checks(void)
{
    uint16_t i;
    uint16_t seq;
    uint16_t hash1, hash2, meta_cs;
    uint8_t flags;

    /* The fixed-bank 32-bit helpers themselves (sdcc32.s). */
    g_bb_mul_test = bb_mullong(0x12345678u, 0x9ABCDEF0u);
    g_bb_div_test = _divulong(0x12345678u, 43u);
    for (i = 0u; i < (uint16_t)(sizeof s_mul_vecs / sizeof s_mul_vecs[0]); i++) {
        if (bb_mullong(s_mul_vecs[i].a, s_mul_vecs[i].b) != s_mul_vecs[i].want)
            g_bb_mul_failures = (uint8_t)(g_bb_mul_failures + 1u);
    }
    for (i = 0u; i < (uint16_t)(sizeof s_div_vecs / sizeof s_div_vecs[0]); i++) {
        if (_divulong(s_div_vecs[i].a, s_div_vecs[i].b) != s_div_vecs[i].want)
            g_bb_div_failures = (uint8_t)(g_bb_div_failures + 1u);
    }

    /* Golden checksums (tests/test_core.c): toolchain, C11, seeded RNG. */
    g_bb_check_rng_1 = core_checksum(1u, 1000u);
    g_bb_check_rng_2 = core_checksum(12345u, 5000u);

    /* The seeded boot sequence (test_boot_golden): a new run at stage 1,
     * 1000 ticks, econ_collect - the checksums must match the PC/Z80
     * goldens, which proves the banked calls land in the right banks. */
    world_init(&s_world, 1u);
    meta_init(&s_meta);
    meta_start_run(&s_meta, &s_run, &s_world);
    for (i = 0u; i < 1000u; i++)
        world_step(&s_world);
    econ_collect(&s_run, &s_world);

    g_bb_world_checksum = world_checksum(&s_world);
    g_bb_econ_checksum = econ_checksum(&s_run);
    g_bb_world_golden_ok = (g_bb_world_checksum == 0x9AFDu) ? 1u : 0u;
    g_bb_econ_golden_ok = (g_bb_econ_checksum == 0xFAF1u) ? 1u : 0u;
    meta_cs = meta_checksum(&s_meta);

    /* Save round trip: pack, validate, unpack (into the same objects,
     * whose checksums are recorded above), repack and compare. */
    save_pack(s_save_buf, 1u, &s_meta, &s_run, &s_world, 0u);
    seq = 0u;
    g_bb_save_valid = save_valid(s_save_buf, &seq) ? 1u : 0u;
    g_bb_save_seq = seq;
    hash1 = buf_hash(s_save_buf, SAVE_SLOT_SIZE);

    world_init(&s_world, 9u); /* as in tests/test_save.c: unpack needs a seeded world */
    /* Zero the targets first: unpacking into the objects just packed would
     * let any field it fails to overwrite keep its packed value and pass
     * the comparisons spuriously. */
    memset(&s_meta, 0, sizeof s_meta);
    memset(&s_run, 0, sizeof s_run);
    flags = save_unpack(s_save_buf, &s_meta, &s_run, &s_world);
    g_bb_save_econ_match = (econ_checksum(&s_run) == g_bb_econ_checksum) ? 1u : 0u;
    g_bb_save_meta_match = (meta_checksum(&s_meta) == meta_cs) ? 1u : 0u;
    (void)flags; /* a between-runs save would set SAVE_BETWEEN_RUNS; this is not one */

    save_pack(s_save_buf, 1u, &s_meta, &s_run, &s_world, 0u);
    hash2 = buf_hash(s_save_buf, SAVE_SLOT_SIZE);
    seq = 0u;
    g_bb_save_unpack_ok = (hash1 == hash2 && save_valid(s_save_buf, &seq) && seq == 1u) ? 1u : 0u;

    /* Done means passed: a runner gating on g_bb_done must not treat
     * failed goldens as success. */
    g_bb_done = (g_bb_mul_test == 0x242D2080u && g_bb_div_test == 0x006C6144u &&
                 g_bb_mul_failures == 0u && g_bb_div_failures == 0u &&
                 g_bb_check_rng_1 == 0x3930u && g_bb_check_rng_2 == 0xA9C0u &&
                 g_bb_world_golden_ok && g_bb_econ_golden_ok &&
                 g_bb_save_valid && g_bb_save_unpack_ok &&
                 g_bb_save_econ_match && g_bb_save_meta_match) ? 1u : 0u;
}

/*
 * Simulation for one frame: SIM_HZ ticks per second at 60 frames per
 * second (5 ticks in 6 frames, as on NTSC SMS). econ_collect runs 5x a
 * second; a cleared stage advances immediately (the new layout then
 * sweeps in over the next frames).
 */
static uint8_t s_acc;
static uint32_t s_sim_ticks;
static uint8_t s_collect_phase;

static void simulate(void)
{
    s_acc = (uint8_t)(s_acc + SIM_HZ);
    while (s_acc >= 60u) {
        s_acc = (uint8_t)(s_acc - 60u);
        world_step(&s_world);
        s_sim_ticks++;
        /* Every 10 ticks (5x a second). A counter, not % 10 on a
         * uint32_t: that would pull __modulong from _HOME (sdcc32.s). */
        s_collect_phase = (uint8_t)(s_collect_phase + 1u);
        if (s_collect_phase >= 10u) {
            s_collect_phase = 0u;
            econ_collect(&s_run, &s_world);
            meta_bank(&s_meta, &s_run);
        }
    }
    if (s_world.field.alive == 0u)
        econ_next_stage(&s_run, &s_world);
}

void main(void)
{
    /* RAM is power-on garbage: zero _DATA (every global and core
     * static) before anything reads/write it, then run the checks. */
    bb_zero_data();

    g_bb_mul_test = 0u;
    g_bb_div_test = 0u;
    g_bb_mul_failures = 0u;
    g_bb_div_failures = 0u;
    g_bb_check_rng_1 = 0u;
    g_bb_check_rng_2 = 0u;
    g_bb_world_checksum = 0u;
    g_bb_econ_checksum = 0u;
    g_bb_save_seq = 0u;
    g_bb_world_golden_ok = 0u;
    g_bb_econ_golden_ok = 0u;
    g_bb_save_valid = 0u;
    g_bb_save_unpack_ok = 0u;
    g_bb_save_econ_match = 0u;
    g_bb_save_meta_match = 0u;
    g_bb_done = 0u;
    g_bb_stage = 0u;
    g_bb_alive = 0u;
    g_bb_nballs = 0u;
    g_bb_ticks = 0u;
    s_acc = 0u;
    s_sim_ticks = 0u;
    s_collect_phase = 0u;
    memset(&s_world, 0, sizeof s_world);
    memset(&s_meta, 0, sizeof s_meta);
    memset(&s_run, 0, sizeof s_run);
    memset(s_save_buf, 0, sizeof s_save_buf);

    /* Video up first (black screen, sprites hidden) while the checks run
     * their ~26 frames of compute, then a new game (seed 1, as on SMS
     * for a new save). */
    gfx_init();
    boot_checks();

    world_init(&s_world, 1u);
    meta_init(&s_meta);
    meta_start_run(&s_meta, &s_run, &s_world);
    gfx_request_redraw(&s_world);

    for (;;) {
        spark_wait_vblank();
        gfx_draw_dirty(&s_world);
        gfx_draw_balls(&s_world);
        simulate();

        g_bb_stage = s_run.stage;
        g_bb_alive = s_world.field.alive;
        g_bb_nballs = s_world.nballs;
        g_bb_ticks = s_sim_ticks;
    }
}
