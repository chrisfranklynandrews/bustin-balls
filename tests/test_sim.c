/* Field + ball simulation tests - run on PC and Z80. */
#include "testfw.h"
#include "tests.h"
#include "world.h"
#include "levels.h"
#include "field_build.h"
#include "economy.h"
#include "level_data.h"
/* The Spark front-end's pure tile lookups (no Spark headers needed). */
#include "../src/spark/src/c/gfx_tiles.h"

#define w (test_world[0])  /* too big for the Z80 stack */

static void test_field_layout(void)
{
    Field *f = &w.field;

    field_clear(f);
    CHECK(field_add_brick(f, 4, 2, BRICK_LARGE, 0));
    CHECK_EQ16(f->cells[2][4], 0);
    CHECK_EQ16(f->cells[3][5], 0);                 /* all four cells point at brick 0 */
    CHECK(!field_add_brick(f, 5, 3, BRICK_SMALL, 0));   /* overlap */
    CHECK(!field_add_brick(f, GRID_W - 1u, 0, BRICK_RECT, 0)); /* off the right edge */
    CHECK(field_add_brick(f, 6, 2, BRICK_RECT, BI_CASH));
    CHECK_EQ16(f->cells[2][7], 1);
    CHECK_EQ16(f->cells[3][6], BRICK_NONE);
    CHECK_EQ16(f->alive, 2);
}

static void test_field_hits(void)
{
    Field *f = &w.field;
    uint8_t idx, n = 0;
    uint16_t k[BRICK_SIZES], ck[BRICK_SIZES], d;

    field_clear(f);
    (void)field_add_brick(f, 4, 2, BRICK_LARGE, BI_CASH);
    /* a field being built is redrawn whole, so its bricks aren't queued */
    CHECK(f->redraw_all);
    while (field_take_dirty(f, &idx)) n++;
    CHECK_EQ16(n, 0);
    field_dirty_reset(f);                           /* the full redraw is done */
    (void)field_add_brick(f, 10, 2, BRICK_SMALL, 0);
    while (field_take_dirty(f, &idx)) n++;
    CHECK_EQ16(n, 1);                               /* later additions are queued */
    field_clear(f);
    (void)field_add_brick(f, 4, 2, BRICK_LARGE, BI_CASH);
    field_dirty_reset(f);

    CHECK(!field_hit(f, 0, 0x4000u));
    CHECK_EQ16(f->bricks[0].hp, 0xBFFFu);
    CHECK(field_take_dirty(f, &idx));               /* damage state 3 -> 2 */
    CHECK(!field_hit(f, 0, 0x4000u));
    CHECK(!field_hit(f, 0, 0x4000u));
    CHECK_EQ16(f->bricks[0].hp, 0x3FFFu);
    CHECK(field_hit(f, 0, 0x4000u));                /* 4th hit destroys it */
    CHECK_EQ16(f->alive, 0);
    CHECK_EQ16(f->cells[3][5], BRICK_NONE);
    field_collect_kills(f, k, ck, &d);
    CHECK_EQ16(k[BRICK_LARGE], 1);
    CHECK_EQ16(ck[BRICK_LARGE], 1);
    CHECK_EQ16(d, 0);
    CHECK_EQ16(f->kills[BRICK_LARGE], 0);           /* collected = reset */
}

/* Regression: an overflowing dirty queue must not leave bricks flagged forever
   (seen on SMS as destroyed bricks staying on screen at 256 balls). */
static void test_dirty_overflow(void)
{
    Field *f = &w.field;
    uint8_t x, idx, n = 0;

    field_clear(f);
    for (x = 0; x < 20u; x++) (void)field_add_brick(f, x, 0, BRICK_SMALL, 0);
    for (x = 0; x < 20u; x++) (void)field_add_brick(f, x, 1, BRICK_SMALL, 0);
    CHECK(f->redraw_all);                    /* 40 bricks > DIRTY_MAX */
    field_dirty_reset(f);
    CHECK(!f->redraw_all);
    CHECK(!field_take_dirty(f, &idx));

    /* every brick can be queued again after the reset */
    for (x = 0; x < 20u; x++) (void)field_hit(f, x, HP_FULL);
    while (field_take_dirty(f, &idx)) n++;
    CHECK_EQ16(n, 20);
    CHECK(!f->redraw_all);
}

static void test_hp_units(void)
{
    BigNum dmg, hp;

    bn_from_u32(&dmg, 1u); bn_from_u32(&hp, 4u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 16384u);
    bn_from_u32(&dmg, 3u); bn_from_u32(&hp, 7u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 28086u);    /* floor(3 * 65536 / 7) */
    bn_from_u32(&dmg, 10u); bn_from_u32(&hp, 3u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), HP_FULL);   /* one-hit kill */
    bn_from_u32(&dmg, 1u); bn_from_u32(&hp, 1000000000uL);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 1u);        /* minimum progress */
    bn_pow10(&dmg, 40u); bn_pow10(&hp, 41u);
    CHECK_EQ16(hp_units_per_hit(&dmg, &hp), 6553u);     /* 1/10 at any scale */
}

static Ball *one_ball(int16_t x, int16_t y, int16_t vx, int16_t vy, uint8_t type)
{
    Ball *b;
    world_clear_balls(&w);
    (void)world_add_ball(&w, type);
    b = &w.balls[0];
    b->x = x; b->y = y; b->vx = vx; b->vy = vy;
    return b;
}

static void test_ball_walls(void)
{
    Ball *b;

    world_init(&w, 7u);
    b = one_ball(FIELD_W_UNITS - 100, 1000, 50, 0, BALL_BASIC);
    world_step(&w);
    CHECK(b->vx < 0);                       /* bounced off the right wall */
    CHECK_EQ16(b->x, FIELD_W_UNITS - 100);  /* and didn't move into it */

    b = one_ball(1000, 70, 0, -20, BALL_BASIC);
    world_step(&w);
    CHECK(b->vy > 0);                       /* bounced off the top */
}

static void test_ball_brick(void)
{
    Ball *b;
    const int16_t row5 = 5 * CELL_UNITS + CELL_UNITS / 2;

    world_init(&w, 7u);
    world_set_damage(&w, BALL_BASIC, BRICK_SMALL, 1000u);
    world_set_damage(&w, BALL_POISON, BRICK_SMALL, 1000u);
    (void)field_add_brick(&w.field, 10, 5, BRICK_SMALL, 0);

    b = one_ball(9 * CELL_UNITS + CELL_UNITS / 2, row5, 100, 0, BALL_BASIC);
    world_step(&w);
    CHECK(b->vx < 0);
    CHECK_EQ16(w.field.bricks[0].hp, HP_FULL - 1000u);
    CHECK_EQ32(w.hits, 1u);

    /* a poison ball poisons it; later hits do 1.5x */
    b = one_ball(9 * CELL_UNITS + CELL_UNITS / 2, row5, 100, 0, BALL_POISON);
    world_step(&w);
    CHECK((w.field.bricks[0].info & BI_POISONED) != 0u);
    CHECK_EQ16(w.field.bricks[0].hp, HP_FULL - 2000u);
    b = one_ball(9 * CELL_UNITS + CELL_UNITS / 2, row5, 100, 0, BALL_BASIC);
    world_step(&w);
    CHECK_EQ16(w.field.bricks[0].hp, HP_FULL - 3500u);
}

/* Full seeded run: 8 balls of all types on the test layout, reloading when cleared. */
static void test_sim_crosscheck(void)
{
    uint16_t i;
    uint8_t t, s, stages = 0;
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };

    world_init(&w, 99u);
    level_load_test(&w.field, 0);
    for (t = 0; t < BALL_TYPES; t++) {
        for (s = 0; s < BRICK_SIZES; s++) {
            uint16_t u = dmg_basic[s];
            if (t == BALL_HEAVY) u = (uint16_t)(u * 3u);
            world_set_damage(&w, t, s, u);
        }
        (void)world_add_ball(&w, t);
        (void)world_add_ball(&w, t);
    }
    for (i = 0; i < 1500u; i++) {
        world_step(&w);
        if (w.field.alive == 0u) {
            level_load_test(&w.field, (uint8_t)(++stages));
            world_new_stage(&w);
        }
    }
    CHECK_EQ16(world_checksum(&w), 0xD382);
    CHECK_EQ32(w.hits, 263u);
    CHECK_EQ16(stages, 0);
}

static uint8_t pool_count(uint8_t type)
{
    uint8_t i, n = 0;
    for (i = 0; i < w.nballs; i++) if (w.balls[i].type == type) n++;
    return n;
}

static void test_pool_allocation(void)
{
    uint8_t i;

    world_init(&w, 3u);

    /* under the cap: everything is real */
    for (i = 0; i < 10u; i++) (void)world_add_ball(&w, BALL_BASIC);
    CHECK_EQ16(w.nballs, 10);
    CHECK_EQ16(w.agg_mult[BALL_BASIC], 0);

    /* 100 basic: pool full (12), each real ball stands for 100/12 balls */
    world_set_owned(&w, BALL_BASIC, 100u);
    CHECK_EQ16(w.nballs, 12);
    CHECK_EQ16(w.sim[BALL_BASIC], 12);
    CHECK_EQ16(w.agg_mult[BALL_BASIC], (88u * AGG_GAIN) / 12u);  /* 88 hidden / 12 real, x gain */

    /* every owned type gets at least one real ball; the rest by largest remainder:
       100/3/1 over 12 slots -> 10/1/1 */
    world_set_owned(&w, BALL_HEAVY, 3u);
    world_set_owned(&w, BALL_POISON, 1u);
    CHECK_EQ16(w.sim[BALL_BASIC], 10);
    CHECK_EQ16(w.sim[BALL_HEAVY], 1);
    CHECK_EQ16(w.sim[BALL_POISON], 1);
    CHECK_EQ16(pool_count(BALL_BASIC), 10);
    CHECK_EQ16(pool_count(BALL_HEAVY), 1);
    CHECK_EQ16(pool_count(BALL_POISON), 1);
    CHECK_EQ16(w.agg_mult[BALL_HEAVY], 2u * AGG_GAIN);         /* 2 hidden / 1 real, x gain */
    CHECK_EQ16(w.agg_mult[BALL_POISON], 0);

    /* owning fewer again removes real balls */
    world_set_owned(&w, BALL_BASIC, 2u);
    CHECK_EQ16(w.nballs, 6);
    CHECK_EQ16(pool_count(BALL_BASIC), 2);

    /* total owned is capped */
    world_set_owned(&w, BALL_SEEKING, 1000u);
    CHECK_EQ16(w.owned[BALL_SEEKING], OWNED_MAX - 6u);
    CHECK(!world_add_ball(&w, BALL_BASIC));
}

/* Seeded run with hidden balls: 100 owned over the real-ball pool. */
static void test_aggregate_crosscheck(void)
{
    uint16_t i;
    uint8_t t, s, stages = 0;
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };
    static const uint16_t owned[BALL_TYPES] = { 60u, 20u, 10u, 10u };

    world_init(&w, 42u);
    level_load_test(&w.field, 0);
    for (t = 0; t < BALL_TYPES; t++) {
        for (s = 0; s < BRICK_SIZES; s++) world_set_damage(&w, t, s, dmg_basic[s]);
        world_set_owned(&w, t, owned[t]);
    }
    for (i = 0; i < 1000u; i++) {
        world_step(&w);
        if (w.field.alive == 0u) { level_load_test(&w.field, (uint8_t)(++stages)); world_new_stage(&w); }
    }
    CHECK_EQ16(world_checksum(&w), 0xDED2);
    CHECK_EQ32(w.hits, 161u);
    CHECK_EQ32(w.agg_hits, 1566u);
    CHECK_EQ16(stages, 3);
}

/* Hidden-hit traces (display only): the same seeded run, taking the traces
   every tick like the SMS does. Each is an empty cell inside the field with
   room for a neighbour in its direction; all of them go into a checksum. */
static void test_trace_crosscheck(void)
{
    uint16_t i, ck = 0, n = 0;
    uint8_t t, s, k, stages = 0, bad = 0;
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };
    static const uint16_t owned[BALL_TYPES] = { 60u, 20u, 10u, 10u };

    world_init(&w, 42u);
    level_load_test(&w.field, 0);
    for (t = 0; t < BALL_TYPES; t++) {
        for (s = 0; s < BRICK_SIZES; s++) world_set_damage(&w, t, s, dmg_basic[s]);
        world_set_owned(&w, t, owned[t]);
    }
    for (i = 0; i < 1000u; i++) {
        world_step(&w);
        for (k = 0; k < w.ntrace; k++) {
            uint16_t tr = w.trace[k], c = TRACE_CELL(tr);
            uint8_t x = (uint8_t)(c % GRID_W), y = (uint8_t)(c / GRID_W), d = TRACE_DIR(tr);
            if (c >= GRID_W * GRID_H || d > 3u || w.field.cells[y][x] != BRICK_NONE) bad++;
            if ((d == 0u && x == GRID_W - 1u) || (d == 1u && x == 0u)
                    || (d == 2u && y == GRID_H - 1u) || (d == 3u && y == 0u)) bad++;
            ck = (uint16_t)((uint16_t)(ck << 1) | (uint16_t)(ck >> 15));
            ck ^= tr;
            n++;
        }
        w.ntrace = 0;
        if (w.field.alive == 0u) { level_load_test(&w.field, (uint8_t)(++stages)); world_new_stage(&w); }
    }
    CHECK_EQ16(bad, 0);
    CHECK_EQ16(n, 236u);
    CHECK_EQ16(ck, 0x8E76);
    CHECK_EQ16(world_checksum(&w), 0xDED2);   /* traces don't change the run */
    CHECK_EQ32(w.agg_hits, 1566u);
}

/* One Seeking ball, one small brick: it aims on its first tick and hits it
   in about the straight-line time (6,165 units at 80 per tick = 78 ticks). */
static void test_seek(void)
{
    Ball *b;
    uint8_t s;
    uint16_t i;

    world_init(&w, 7u);
    CHECK(field_add_brick(&w.field, 20u, 2u, BRICK_SMALL, 0u));
    for (s = 0; s < BRICK_SIZES; s++) world_set_damage(&w, BALL_SEEKING, s, HP_FULL);
    CHECK(world_add_ball(&w, BALL_SEEKING));
    b = &w.balls[0];
    b->x = (int16_t)(4 * CELL_UNITS + CELL_UNITS / 2);
    b->y = (int16_t)(20 * CELL_UNITS + CELL_UNITS / 2);
    b->vx = -80;                                       /* heading away from it */
    b->vy = 40;

    world_step(&w);                                    /* tick 0: re-aim */
    CHECK_EQ16(b->tgt, 0);
    CHECK_EQ16(b->ang, 4);                             /* dy/dx = 1.125 -> 48.4 deg -> 47 */
    CHECK(b->vx > 0);
    CHECK(b->vy < 0);
    for (i = 1; i < 100u && w.field.alive; i++) world_step(&w);
    CHECK_EQ16(w.field.alive, 0);
    CHECK(i > 60u);                                    /* it travelled there, no shortcut */
}

/* Regressions from review: a Seeking ball must not be turned back into the
   wall it just bounced off, and a ball reaching past a wall from a cell away
   must hit a brick in the edge column first. */
static void test_seek_wall(void)
{
    Ball *b;
    uint8_t s;

    /* target in column 0, between the wall and the ball's centre (x 150) */
    world_init(&w, 7u);
    CHECK(field_add_brick(&w.field, 0u, 14u, BRICK_SMALL, 0u));
    CHECK(world_add_ball(&w, BALL_SEEKING));
    b = &w.balls[0];
    b->x = 150;
    b->y = (int16_t)(10 * CELL_UNITS + CELL_UNITS / 2);
    b->vx = -100;
    b->vy = 40;
    w.tick = 1u;                                       /* no periodic re-aim this tick */
    world_step(&w);
    CHECK_EQ16(b->tgt, 0);                             /* it did re-aim... */
    CHECK(b->vx > 0);                                  /* ...but kept the bounce */

    /* fast ball one cell from the left wall, brick in column 0 on its row */
    world_init(&w, 7u);
    CHECK(field_add_brick(&w.field, 0u, 10u, BRICK_SMALL, 0u));
    for (s = 0; s < BRICK_SIZES; s++) world_set_damage(&w, BALL_BASIC, s, HP_FULL);
    CHECK(world_add_ball(&w, BALL_BASIC));
    b = &w.balls[0];
    b->x = 260;                                        /* column 1 */
    b->y = (int16_t)(10 * CELL_UNITS + CELL_UNITS / 2);
    b->vx = -231;                                      /* edge 260 - 231 - 64 < 0 */
    b->vy = 1;
    world_step(&w);
    CHECK_EQ16(w.field.alive, 0);
    CHECK(b->vx > 0);
}

/* Stages 2..301 with a pool of n layouts: every stage picks from the pool,
   never the layout of the stage before, and each cycle of n stages uses
   every layout once. *hash digests the order. */
static bool order_ok(uint8_t n, uint16_t *hash)
{
    static bool seen[255];
    uint8_t i, lv, prev = LEVEL_FIRST, used = 0;
    uint16_t stage, h = 0;
    bool ok = level_pick(1u, n) == LEVEL_FIRST;

    for (i = 0; i < n; i++) seen[i] = false;
    for (stage = 2u; stage < 302u; stage++) {
        lv = level_pick(stage, n);
        ok = ok && lv < n && (n == 1u || lv != prev);
        if (lv < n && !seen[lv]) { seen[lv] = true; used++; }
        if ((uint16_t)(stage - 2u) % n == (uint16_t)(n - 1u)) {   /* end of a cycle: all used */
            ok = ok && used == n;
            for (i = 0; i < n; i++) seen[i] = false;
            used = 0;
        }
        prev = lv;
        h = (uint16_t)(h * 31u + lv);
    }
    *hash = h;
    return ok;
}

/* Hand-made levels (the tests/levels/ fixtures on both PC and Z80)
   load as levelc compiled them (its checksum, so adding
   levels needs no new golden) and keep the spawn rows empty; stages go
   through the pool in shuffled cycles with no immediate repeats. The
   shuffle's goldens use fixed pool sizes, independent of the level count. */
static void test_levels(void)
{
    Field *f = &w.field;
    uint8_t i, n = (uint8_t)(level_data_count() + LEVEL_PROCEDURAL);
    uint16_t h = 0;
    bool ok = true;

    CHECK(level_data_count() >= 1u);
    for (i = 0; i < level_data_count(); i++) {
        uint8_t y, x, k;
        level_data_build(f, i);
        ok = ok && f->alive > 0u && f->alive == f->count;
        for (y = (uint8_t)(GRID_H - LEVEL_FREE_ROWS); y < GRID_H; y++)
            for (x = 0; x < GRID_W; x++) ok = ok && f->cells[y][x] == BRICK_NONE;
        for (k = 0; k < f->count; k++) {
            h = LEVEL_SUM_STEP(h, f->bricks[k].x);
            h = LEVEL_SUM_STEP(h, f->bricks[k].y);
            h = LEVEL_SUM_STEP(h, f->bricks[k].info);
        }
    }
    CHECK(ok);
    CHECK_EQ16(h, level_data_sum());

    CHECK_EQ16(level_for_stage(1u), LEVEL_FIRST);
    CHECK_EQ16(level_for_stage(40u), level_pick(40u, n));
    CHECK(order_ok(n, &h));
    CHECK(order_ok(1u, &h));
    CHECK(order_ok(2u, &h));
    CHECK(order_ok(5u, &h));
    CHECK_EQ16(h, 0x3980);                               /* golden: 5 layouts */
    CHECK(order_ok(14u, &h));
    CHECK_EQ16(h, 0xD20A);                               /* golden: 14 layouts */
    CHECK(order_ok(255u, &h));
}

/* The field's per-lane cell counts match its cells, and alive matches the
   bricks marked alive (the hidden-hit ray and seek loops rely on both). */
static bool field_consistent(const Field *f)
{
    uint8_t x, y, i, alive = 0;
    uint8_t col[GRID_W];

    for (x = 0; x < GRID_W; x++) col[x] = 0;
    for (y = 0; y < GRID_H; y++) {
        uint8_t row = 0;
        for (x = 0; x < GRID_W; x++)
            if (f->cells[y][x] != BRICK_NONE) { row++; col[x]++; }
        if (row != f->row_cells[y]) return false;
    }
    for (x = 0; x < GRID_W; x++) if (col[x] != f->col_cells[x]) return false;
    for (i = 0; i < f->count; i++) if (f->bricks[i].info & BI_ALIVE) alive++;
    return alive == f->alive;
}

/* Every hand-made level is played to the end with all ball types (seeking
   and poison included) and hidden hits, and the field stays consistent.
   Content-independent: no goldens, so adding levels never breaks it. */
static void test_levels_play(void)
{
    uint8_t lv, t, s;
    uint16_t i;
    bool cleared = true, ok = true;

    for (lv = 0; lv < level_data_count(); lv++) {
        world_init(&w, (uint16_t)(lv + 1u));
        level_data_build(&w.field, lv);
        world_new_stage(&w);
        world_set_owned(&w, BALL_BASIC, 26u);
        world_set_owned(&w, BALL_POISON, 2u);
        world_set_owned(&w, BALL_SEEKING, 3u);
        for (t = 0; t < BALL_TYPES; t++)
            for (s = 0; s < BRICK_SIZES; s++) world_set_damage(&w, t, s, 20000u);
        for (i = 0; i < 6000u && w.field.alive; i++) {
            world_step(&w);
            if ((i & 63u) == 0u) ok = ok && field_consistent(&w.field);
        }
        ok = ok && field_consistent(&w.field);
        if (w.field.alive) cleared = false;
    }
    CHECK(ok);
    CHECK(cleared);
}

/* Spark == SMS tile lookups for every size/state/outline/cell: the Spark
 * front-end's gfx_tiles.h must agree with the SMS layout in src/sms/gfx.h
 * (brick base 96, flash 208, debris 215, diamond 229; index =
 * base + (outline*4 + state)*7 + part, diamond = 229 + outline*4 + state).
 * Expected values are computed from that layout here, independently. */
static void test_spark_tile_lookups(void)
{
    Brick b;
    uint8_t si, state, outline, cx, cy, frame, size, bw, bh, part, info;

    for (si = 0u; si < BRICK_SIZES; si++) {
        size = si;
        bw = brick_w(size);
        bh = brick_h(size);
        for (state = 0u; state < 4u; state++) {
            for (outline = 0u; outline < 4u; outline++) {
                info = (uint8_t)(size | BI_ALIVE);
                if (outline & 1u) info = (uint8_t)(info | BI_POISONED);
                if (outline & 2u) info = (uint8_t)(info | BI_CASH);
                b.hp = (uint16_t)((uint16_t)state << 14);
                b.x = 0u;
                b.y = 0u;
                b.info = info;
                for (cy = 0u; cy < bh; cy++) {
                    for (cx = 0u; cx < bw; cx++) {
                        uint16_t want;
                        if (size == BRICK_LARGE) part = (uint8_t)(cy * 2u + cx);
                        else if (size == BRICK_RECT) part = (uint8_t)(4u + cx);
                        else part = 6u;
                        want = (uint16_t)(96u + (uint16_t)((outline * 4u + state) * 7u + part));
                        CHECK_EQ16(spark_gfx_brick_tile(&b, cx, cy), want);
                        CHECK_EQ16(spark_gfx_flash_tile(&b, cx, cy), (uint16_t)(208u + part));
                        for (frame = 0u; frame < 2u; frame++)
                            CHECK_EQ16(spark_gfx_debris_tile(&b, cx, cy, frame),
                                       (uint16_t)(215u + (uint16_t)frame * 7u + part));
                    }
                }
                /* Diamond: a small brick with a gem, one tile per state. */
                if (size == BRICK_SMALL) {
                    b.info = (uint8_t)(info | BI_DIAMOND);
                    CHECK_EQ16(spark_gfx_brick_tile(&b, 0u, 0u),
                               (uint16_t)(229u + outline * 4u + state));
                }
            }
        }
    }
}

/* The seeded boot sequence the Spark step-1 front-end runs (src/spark):
 * world_init(1) -> meta_init -> meta_start_run -> 1000 world_step ticks ->
 * econ_collect. Golden checksums pin it on PC and Z80, and the Spark build
 * asserts the same values, so a wrong-but-stable bank on Spark (right
 * stage 1 layout comes from real level data there, fixture data here -
 * stage 1 is the same either way) cannot pass silently. */
static void test_boot_golden(void)
{
    Run *r = &test_run[0];
    Meta *m = &test_meta[0];
    uint16_t i;

    world_init(&w, 1u);
    meta_init(m);
    meta_start_run(m, r, &w);
    for (i = 0u; i < 1000u; i++)
        world_step(&w);
    econ_collect(r, &w);
    CHECK_EQ16(world_checksum(&w), 0x9AFDu);
    CHECK_EQ16(econ_checksum(r), 0xFAF1u);
}

void test_sim(void)
{
    test_levels();
    test_levels_play();
    test_seek();
    test_seek_wall();
    test_pool_allocation();
    test_aggregate_crosscheck();
    test_trace_crosscheck();
    test_field_layout();
    test_field_hits();
    test_dirty_overflow();
    test_hp_units();
    test_ball_walls();
    test_ball_brick();
    test_sim_crosscheck();
    test_boot_golden();
    test_spark_tile_lookups();
}
