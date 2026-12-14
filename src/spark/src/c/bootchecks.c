/*
 * bootchecks.c - the step-1 boot checks, moved out of main.c into bank 2
 * (Spark bank 2 = SMS bank 3): they run once at boot, before the main
 * loop, so a banked call costs nothing measurable and the fixed bank
 * keeps its room for per-frame code.
 */
#include <string.h>

#include "bootchecks.h"
#include "core.h"
#include "economy.h"
#include "game.h"
#include "prestige.h"
#include "save.h"
#include "savegame.h"
#include "world.h"

/* Spark bank 2. */
#pragma codeseg BANK2
#pragma constseg BANK2

/* sdcc32.s replacements for SDCC's _HOME helpers (see that file). */
extern uint32_t bb_mullong(uint32_t a, uint32_t b);
extern uint32_t _divulong(uint32_t a, uint32_t b);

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
void boot_checks(void) __banked
{
    uint16_t i;
    uint16_t seq;
    uint16_t hash1, hash2, meta_cs;
    uint8_t flags;
    uint8_t *save_buf = savegame_boot_scratch();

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
    world_init(&w, 1u);
    meta_init(&meta);
    meta_start_run(&meta, &run, &w);
    for (i = 0u; i < 1000u; i++)
        world_step(&w);
    econ_collect(&run, &w);

    g_bb_world_checksum = world_checksum(&w);
    g_bb_econ_checksum = econ_checksum(&run);
    g_bb_world_golden_ok = (g_bb_world_checksum == 0x9AFDu) ? 1u : 0u;
    g_bb_econ_golden_ok = (g_bb_econ_checksum == 0xFAF1u) ? 1u : 0u;
    meta_cs = meta_checksum(&meta);

    /* Save round trip: pack, validate, unpack (into the same objects,
     * whose checksums are recorded above), repack and compare. */
    save_pack(save_buf, 1u, &meta, &run, &w, 0u);
    seq = 0u;
    g_bb_save_valid = save_valid(save_buf, &seq) ? 1u : 0u;
    g_bb_save_seq = seq;
    hash1 = buf_hash(save_buf, SAVE_SLOT_SIZE);

    world_init(&w, 9u); /* as in tests/test_save.c: unpack needs a seeded world */
    /* Zero the targets first: unpacking into the objects just packed would
     * let any field it fails to overwrite keep its packed value and pass
     * the comparisons spuriously. */
    memset(&meta, 0, sizeof meta);
    memset(&run, 0, sizeof run);
    flags = save_unpack(save_buf, &meta, &run, &w);
    g_bb_save_econ_match = (econ_checksum(&run) == g_bb_econ_checksum) ? 1u : 0u;
    g_bb_save_meta_match = (meta_checksum(&meta) == meta_cs) ? 1u : 0u;
    (void)flags; /* a between-runs save would set SAVE_BETWEEN_RUNS; this is not one */

    save_pack(save_buf, 1u, &meta, &run, &w, 0u);
    hash2 = buf_hash(save_buf, SAVE_SLOT_SIZE);
    seq = 0u;
    g_bb_save_unpack_ok = (hash1 == hash2 && save_valid(save_buf, &seq) && seq == 1u) ? 1u : 0u;

    /* Done means passed: a runner gating on g_bb_done must not treat
     * failed goldens as success. */
    g_bb_done = (g_bb_mul_test == 0x242D2080u && g_bb_div_test == 0x006C6144u &&
                 g_bb_mul_failures == 0u && g_bb_div_failures == 0u &&
                 g_bb_check_rng_1 == 0x3930u && g_bb_check_rng_2 == 0xA9C0u &&
                 g_bb_world_golden_ok && g_bb_econ_golden_ok &&
                 g_bb_save_valid && g_bb_save_unpack_ok &&
                 g_bb_save_econ_match && g_bb_save_meta_match) ? 1u : 0u;
}
