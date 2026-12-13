/*
 * main.c - Spark front-end, step 1: the shared core on Spark, headless.
 *
 * Runs the game's canonical boot path (world_init, meta_init,
 * meta_start_run) and a seeded 1000-tick simulation, then parks in the
 * VBlank loop. No display yet (graphics come in step 2): the results are
 * published in the g_bb_* globals below, which appear in the .noi symbol
 * file beside the .spk, so Spark.Sre's debugger / headless runs can read
 * them. Checks:
 *
 *   g_bb_check_rng_1  core_checksum(1, 1000)       == 0x3930 (golden)
 *   g_bb_check_rng_2  core_checksum(12345, 5000)   == 0xA9C0 (golden)
 *   g_bb_save_valid   save_pack -> save_valid round trip (bank 1 code)
 *
 * g_bb_world_checksum / g_bb_econ_checksum have no golden (the sim tests
 * use fixture levels; this build links the real ones): they only have to
 * be identical on every run - that is what proves the banked calls
 * (world_setup in bank 2, economy/levels in bank 0, prestige/save in
 * bank 1, all reached from the fixed bank) land in the right banks.
 */
#include <string.h>

#include <spark/frame.h>

#include "core.h"
#include "economy.h"
#include "prestige.h"
#include "save.h"
#include "world.h"

/* sdcc32.s replacements for SDCC's _HOME helpers (see that file). */
extern int32_t _mullong(int32_t a, int32_t b);
extern uint32_t _divulong(uint32_t a, uint32_t b);

uint32_t g_bb_mul_test; /* _mullong(0x12345678, 0x9ABCDEF0) == 0x242D2080 */
uint32_t g_bb_div_test; /* _divulong(0x12345678, 0x2B)       == 0x006C6144 */

uint16_t g_bb_check_rng_1;
uint16_t g_bb_check_rng_2;
uint16_t g_bb_world_checksum;
uint16_t g_bb_econ_checksum;
uint16_t g_bb_save_seq;
uint8_t  g_bb_save_valid;
uint8_t  g_bb_done; /* 1 once the seeded run below has finished */

static World   s_world;
static Meta    s_meta;
static Run     s_run;
static uint8_t s_save_buf[SAVE_SLOT_SIZE];

void main(void)
{
    uint16_t i;
    uint16_t seq;

    /* crt0 does not clear RAM on Spark (or SMS): seed every global. */
    g_bb_check_rng_1 = 0u;
    g_bb_check_rng_2 = 0u;
    g_bb_world_checksum = 0u;
    g_bb_econ_checksum = 0u;
    g_bb_save_seq = 0u;
    g_bb_save_valid = 0u;
    g_bb_done = 0u;
    memset(&s_world, 0, sizeof s_world);
    memset(&s_meta, 0, sizeof s_meta);
    memset(&s_run, 0, sizeof s_run);
    memset(s_save_buf, 0, sizeof s_save_buf);

    /* The fixed-bank 32-bit helpers themselves (sdcc32.s). */
    g_bb_mul_test = (uint32_t)_mullong((int32_t)0x12345678, (int32_t)0x9ABCDEF0);
    g_bb_div_test = _divulong(0x12345678u, 43u);

    /* Golden checksums (tests/test_core.c): toolchain, C11, seeded RNG. */
    g_bb_check_rng_1 = core_checksum(1u, 1000u);
    g_bb_check_rng_2 = core_checksum(12345u, 5000u);

    /* The game's own boot path, seeded: a new run at stage 1. */
    world_init(&s_world, 1u);
    meta_init(&s_meta);
    meta_start_run(&s_meta, &s_run, &s_world);

    /* Seeded simulation: fixed-bank world_step, 1000 ticks. */
    for (i = 0u; i < 1000u; i++)
        world_step(&s_world);

    g_bb_world_checksum = world_checksum(&s_world);
    g_bb_econ_checksum = econ_checksum(&s_run);

    /* Banked save pack/validate round trip (the bytes are the game's). */
    save_pack(s_save_buf, 1u, &s_meta, &s_run, &s_world, 0u);
    seq = 0u;
    g_bb_save_valid = save_valid(s_save_buf, &seq) ? 1u : 0u;
    g_bb_save_seq = seq;

    g_bb_done = 1u;

    while (1)
        spark_wait_vblank();
}
