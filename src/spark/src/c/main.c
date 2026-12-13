/*
 * main.c - Spark front-end, step 1: the shared core on Spark, headless.
 *
 * Runs the game's canonical boot path (world_init, meta_init,
 * meta_start_run), a seeded 1000-tick simulation and econ_collect, then
 * a save pack -> unpack -> repack round trip, and parks in the VBlank
 * loop. No display yet (graphics come in step 2): results are published
 * in the g_bb_* globals below, which appear in the .noi symbol file
 * beside the .spk, so Spark.Sre's debugger / headless runs can read
 * them. The checks are asserted against the PC/Z80 goldens:
 *
 *   g_bb_check_rng_1     core_checksum(1, 1000)     == 0x3930 (golden)
 *   g_bb_check_rng_2     core_checksum(12345, 5000) == 0xA9C0 (golden)
 *   g_bb_world_checksum  == 0x9AFD, g_bb_econ_checksum == 0xFAF1
 *                          (test_boot_golden in tests/test_sim.c; same
 *                          sequence there, so a wrong-but-stable bank
 *                          on Spark cannot pass silently)
 *   g_bb_save_valid == 1, g_bb_save_unpack_ok == 1 (repack identical),
 *   g_bb_save_econ_match / g_bb_save_meta_match == 1
 *   g_bb_mul_failures / g_bb_div_failures == 0 (sdcc32.s vectors)
 *   g_bb_done == 1 once all of the above has run
 */
#include <string.h>

#include <spark/frame.h>

#include "core.h"
#include "economy.h"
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
uint8_t  g_bb_done; /* 1 once the seeded run below has finished */

static World   s_world;
static Meta    s_meta;
static Run     s_run;
static World   s_world2;
static Meta    s_meta2;
static Run     s_run2;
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

void main(void)
{
    uint16_t i;
    uint16_t seq;
    uint16_t hash1, hash2;
    uint8_t flags;

    /* RAM is power-on garbage: zero _DATA (every global and core
     * static), then seed what zeroing does not already cover here. */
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
    memset(&s_world, 0, sizeof s_world);
    memset(&s_meta, 0, sizeof s_meta);
    memset(&s_run, 0, sizeof s_run);
    memset(&s_world2, 0, sizeof s_world2);
    memset(&s_meta2, 0, sizeof s_meta2);
    memset(&s_run2, 0, sizeof s_run2);
    memset(s_save_buf, 0, sizeof s_save_buf);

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

    /* The game's own boot path, seeded: a new run at stage 1. */
    world_init(&s_world, 1u);
    meta_init(&s_meta);
    meta_start_run(&s_meta, &s_run, &s_world);

    /* Seeded simulation: fixed-bank world_step, 1000 ticks, then fold
     * the kills into the run's cash (econ_collect) before checksumming,
     * exactly as test_boot_golden does on PC and Z80. */
    for (i = 0u; i < 1000u; i++)
        world_step(&s_world);
    econ_collect(&s_run, &s_world);

    g_bb_world_checksum = world_checksum(&s_world);
    g_bb_econ_checksum = econ_checksum(&s_run);
    g_bb_world_golden_ok = (g_bb_world_checksum == 0x9AFDu) ? 1u : 0u;
    g_bb_econ_golden_ok = (g_bb_econ_checksum == 0xFAF1u) ? 1u : 0u;

    /* Save round trip: pack, validate, unpack into fresh state, repack
     * and compare bytes (via hash) plus the meta/econ checksums. */
    save_pack(s_save_buf, 1u, &s_meta, &s_run, &s_world, 0u);
    seq = 0u;
    g_bb_save_valid = save_valid(s_save_buf, &seq) ? 1u : 0u;
    g_bb_save_seq = seq;
    hash1 = buf_hash(s_save_buf, SAVE_SLOT_SIZE);

    world_init(&s_world2, 9u); /* as in tests/test_save.c: unpack needs a seeded world */
    flags = save_unpack(s_save_buf, &s_meta2, &s_run2, &s_world2);
    g_bb_save_econ_match = (econ_checksum(&s_run2) == g_bb_econ_checksum) ? 1u : 0u;
    g_bb_save_meta_match = (meta_checksum(&s_meta2) == meta_checksum(&s_meta)) ? 1u : 0u;
    (void)flags; /* a between-runs save would set SAVE_BETWEEN_RUNS; this is not one */

    save_pack(s_save_buf, 1u, &s_meta2, &s_run2, &s_world2, 0u);
    hash2 = buf_hash(s_save_buf, SAVE_SLOT_SIZE);
    seq = 0u;
    g_bb_save_unpack_ok = (hash1 == hash2 && save_valid(s_save_buf, &seq) && seq == 1u) ? 1u : 0u;

    g_bb_done = 1u;

    while (1)
        spark_wait_vblank();
}
