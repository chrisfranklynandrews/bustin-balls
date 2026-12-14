/*
 * main.c - Spark front-end.
 *
 * Boot: zero _DATA (crt0 does not clear RAM), bring the video hardware
 * up (hidden sprites, black gradient - never undefined video state),
 * run the step-1 self-checks (32-bit helper vectors, RNG goldens, the
 * seeded boot-sequence golden, a save pack/unpack/repack round trip on
 * the scratch state), then load the options and Spark save (or start a
 * new game, seed 1, a fresh run at stage 1 - the same boot the SMS
 * front-end does for a new save), draw the panel, and open the menu on
 * HELP as on SMS (or reopen the prestige shop for a between-runs save).
 *
 * Loop: spark_wait_vblank() -> VRAM work for this frame (menu rows, or
 * panel rows + field dirty bricks + ball sprites; prestige flash) ->
 * CPU work (input edges, panel/menu logic, simulation). VRAM writes
 * land only in VBlank, so all drawing precedes the frame's compute;
 * the display trails the sim by one frame, which nothing can see.
 * Simulation: 50 ticks/s on the 60 Hz frame (5 in 6), econ_collect
 * 5x/s, stage advance on clear; paused between runs (in the prestige
 * shop) as on SMS.
 *
 * Published for headless checks (see .noi symbols): the boot checks
 * (g_bb_check_rng_1 == 0x3930, g_bb_check_rng_2 == 0xA9C0,
 * g_bb_world/econ_golden_ok == 1, save flags == 1, helper failure
 * counters == 0, g_bb_done == 1 only if all of those passed) and the
 * live game: g_bb_stage, g_bb_alive, g_bb_ticks, g_bb_nballs,
 * g_bb_owned_total, g_bb_panel_type/act, g_bb_menu_open/page/between.
 */
#include <string.h>

#include <spark/frame.h>
#include <spark/input.h>

#include "core.h"
#include "economy.h"
#include "game.h"
#include "gfx.h"
#include "menu.h"
#include "panel.h"
#include "prestige.h"
#include "save.h"
#include "savegame.h"
#include "sound.h"
#include "flash.h"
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
uint8_t  g_bb_done; /* 1 only when every boot check above passed */

/* Live game state, published each frame for headless checks. */
uint16_t g_bb_stage;
uint8_t  g_bb_alive;
uint8_t  g_bb_nballs;
uint32_t g_bb_ticks;
uint16_t g_bb_owned_total;
uint16_t g_bb_cash_hi; /* whole units of run.cash, saturated (diagnostics) */
uint8_t  g_bb_panel_type;
uint8_t  g_bb_panel_act;
uint8_t  g_bb_menu_open;
uint8_t  g_bb_menu_page;
uint8_t  g_bb_menu_between;
uint16_t g_bb_meta_pp;
uint16_t g_bb_meta_prestiges;
uint8_t  g_bb_meta_stars;

World w;
Run   run;
Meta  meta;

/* Timed autosave (design.md section 6): at the first stage clear after
   30 s, where the new stage hides the hitch, or after 2 minutes anyway
   when stuck on one stage. Spark is fixed at 60 Hz. */
#define AUTOSAVE_MIN_FRAMES (30u * 60u)
#define AUTOSAVE_MAX_FRAMES (120u * 60u)

uint16_t game_owned_total(void)
{
    uint16_t n = 0;
    uint8_t t;
    for (t = 0u; t < BALL_TYPES; t++) n = (uint16_t)(n + w.owned[t]);
    return n;
}

const char *const bb_type_name[BALL_TYPES] = { "BAS", "HVY", "PSN", "SEK" };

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

/*
 * Simulation for one frame: SIM_HZ ticks per second at 60 frames per
 * second (5 ticks in 6 frames, as on NTSC SMS). econ_collect runs 5x a
 * second; a cleared stage advances immediately (the new layout then
 * sweeps in over the next frames).
 */
static uint8_t s_acc;
static uint32_t s_sim_ticks;
static uint8_t s_collect_phase;
static bool s_stage_cleared;             /* this frame: for the autosave */
static uint16_t s_save_timer;

static bool simulate(void)
{
    bool ticked = false;

    s_acc = (uint8_t)(s_acc + SIM_HZ);
    while (s_acc >= 60u) {
        s_acc = (uint8_t)(s_acc - 60u);
        world_step(&w);
        ticked = true;
        s_sim_ticks++;
        /* Every 10 ticks (5x a second). A counter, not % 10 on a
         * uint32_t: that would pull __modulong from _HOME (sdcc32.s). */
        s_collect_phase = (uint8_t)(s_collect_phase + 1u);
        if (s_collect_phase >= 10u) {
            s_collect_phase = 0u;
            econ_collect(&run, &w);
            meta_bank(&meta, &run);
        }
    }
    if (w.field.alive == 0u) {
        econ_next_stage(&run, &w);
        s_stage_cleared = true;
    }
    return ticked;
}

void main(void)
{
    uint16_t prev_keys = 0u;
    uint8_t loaded;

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
    g_bb_owned_total = 0u;
    g_bb_panel_type = 0u;
    g_bb_panel_act = 0u;
    g_bb_menu_open = 0u;
    g_bb_menu_page = 0u;
    g_bb_menu_between = 0u;
    g_bb_meta_pp = 0u;
    g_bb_meta_prestiges = 0u;
    g_bb_meta_stars = 0u;
    /* Explicit option defaults: Spark crt0 copies no non-zero initialised
       data, so mutable file-scope state has no non-zero initialisers. */
    sound_enabled = true;
    sound_volume = SOUND_HIGH;
    flash_on = true;
    flash_active = false;
    s_acc = 0u;
    s_sim_ticks = 0u;
    s_collect_phase = 0u;
    s_stage_cleared = false;
    s_save_timer = 0u;
    memset(&w, 0, sizeof w);
    memset(&meta, 0, sizeof meta);
    memset(&run, 0, sizeof run);

    /* Video up first (black screen, sprites hidden) while the checks run
       their ~26 frames of compute. Then the options and save load, as on
       SMS: a valid save restores meta/run/world, otherwise a new game
       starts at stage 1. */
    gfx_init();
    boot_checks();
    options_load();

    world_init(&w, 1u);
    meta_init(&meta);
    loaded = savegame_load();
    if (loaded == SG_NONE) meta_start_run(&meta, &run, &w);
    gfx_request_redraw(&w);
    panel_init();
    if (loaded == SG_BETWEEN) menu_open_between();
    else menu_open_help();

    for (;;) {
        uint16_t keys, pressed, held;
        bool menu_was_open, ticked = false;

        spark_wait_vblank();
        if (flash_active) flash_frame();
        /* VBlank part, port-write work first: the panel's text writes are
           lost if VBlank ends early, while the DMA work after them (menu
           rows, field rows, sprites) just completes at the next VBlank.
           The menu window covers columns 0-22 only, so the panel shows
           beside it; the field and balls draw only when it is closed. */
        panel_draw();
        menu_draw();
        if (!menu_is_open()) {
            gfx_draw_dirty(&w);
            gfx_draw_balls(&w);
        }

        /* Input edges against our own last read (as on SMS: the latched
           read, not a VBlank-to-VBlank pressed latch). */
        keys = spark_input_read(0u);
        pressed = (uint16_t)(keys & (uint16_t)~prev_keys);
        held = (uint16_t)(keys & prev_keys);
        prev_keys = keys;

        menu_was_open = menu_is_open();
        if (pressed & BTN_START) {
            if (menu_is_open()) menu_close();
            else menu_open();
        } else if (menu_is_open()) {
            menu_input(pressed);
        } else {
            panel_input(pressed, held);
        }
        if (menu_is_open()) {
            menu_cpu();
            panel_update(false); /* the HUD keeps live beside the menu */
        } else {
            panel_frame();
            panel_update(false);
        }
        if (!menu_between_runs())
            ticked = simulate();

        /* Timed autosave as on SMS: the first stage clear after 30 s, or
           the 2-minute fallback on a frame with no simulation tick. The
           menu keeps the timer reset and closing it saves, so a frame that
           touched the menu never also takes an autosave. */
        if (menu_is_open() || menu_was_open) {
            s_save_timer = 0u;
        } else {
            if (s_save_timer < AUTOSAVE_MAX_FRAMES)
                s_save_timer = (uint16_t)(s_save_timer + 1u);
            if ((s_stage_cleared && s_save_timer >= AUTOSAVE_MIN_FRAMES) ||
                    (s_save_timer >= AUTOSAVE_MAX_FRAMES && !ticked)) {
                s_save_timer = 0u;
                savegame_write(false);
            }
        }
        if (s_stage_cleared) sound_play(SFX_STAGE);
        s_stage_cleared = false;
        savegame_frame(!ticked);

        g_bb_stage = run.stage;
        g_bb_alive = w.field.alive;
        g_bb_nballs = w.nballs;
        g_bb_ticks = s_sim_ticks;
        g_bb_owned_total = game_owned_total();
        /* Whole cash units (the economy keeps 16 fraction bits); bn_to_u32
           saturates, so the >> 16 already fits 16 bits. */
        g_bb_cash_hi = (uint16_t)(bn_to_u32(&run.cash) >> 16);
        g_bb_panel_type = panel_sel_type();
        g_bb_panel_act = panel_sel_act();
        g_bb_menu_open = menu_is_open() ? 1u : 0u;
        g_bb_menu_page = menu_page();
        g_bb_menu_between = menu_between_runs() ? 1u : 0u;
        {
            uint32_t pp = bn_to_u32(&meta.pp) >> 16;
            uint16_t stars = 0u;
            uint8_t t;
            for (t = 0u; t < BALL_TYPES; t++) stars = (uint16_t)(stars + meta.stars[t]);
            g_bb_meta_pp = (uint16_t)pp;
            g_bb_meta_prestiges = meta.prestiges;
            g_bb_meta_stars = stars > 255u ? 255u : (uint8_t)stars;
        }
    }
}
