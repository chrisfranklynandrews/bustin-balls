/*
 * world_setup.c - the parts of the simulation that run when something
 * changes rather than every tick: starting a world or a stage, buying,
 * selling and rebalancing balls, speed and damage, the checksum. Split from
 * world.c so it can live in a ROM bank on SMS (bank 3; design.md section 7
 * "ROM layout"); world_step and its helpers stay in bank 0.
 */
#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 2 (see src/spark/Makefile). */
#pragma codeseg BANK2
#pragma constseg BANK2
#endif
#include "world.h"
#include "world_int.h"
#include "field_build.h"

void world_clear_balls(World *w) BB_BANKED
{
    uint8_t t;

    w->nballs = 0;
    for (t = 0; t < BALL_TYPES; t++) {
        w->owned[t] = 0;
        w->sim[t] = 0;
        w->agg_mult[t] = 0;
        w->agg_credit[t] = 0;
        w->agg_brick[t] = BRICK_NONE;
        w->agg_from[t] = TRACE_NONE;
    }
    w->ntrace = 0;
}

void world_init(World *w, uint16_t seed) BB_BANKED
{
    uint8_t t, s;

    field_clear(&w->field);
    world_clear_balls(w);
    w->pool_cap = MAX_BALLS;
    rng_seed(&w->rng, seed);
    for (t = 0; t < BALL_TYPES; t++) {
        w->speed[t] = ball_base_speed[t];
        for (s = 0; s < BRICK_SIZES; s++) w->dmg[t][s] = 1u;
    }
    w->tick = 0;
    w->hits = 0;
    w->agg_hits = 0;
    w->agg_missed = 0;
}

/*
 * Appends one real ball of `type` to the pool (caller checks capacity).
 * Spawns at a random x along the bottom row, heading up: balls bought
 * together (x10, x20) must not travel as one clump.
 */
static void pool_add(World *w, uint8_t type)
{
    Ball *b = &w->balls[w->nballs++];
    uint16_t r = rng_next(&w->rng);
    uint16_t rx = rng_next(&w->rng);

    b->type = type;
    b->tgt = BRICK_NONE;
    b->ang = (uint8_t)(r & (BALL_ANGLES - 1u));
    b->x = (int16_t)(BALL_R + (int16_t)(rx % (uint16_t)(FIELD_W_UNITS - 2 * BALL_R)));
    b->y = (int16_t)(FIELD_H_UNITS - CELL_UNITS / 2);
    world_set_velocity(w, b, (r & 0x100u) != 0u, true);   /* always upward */
}

/* True if any corner of the ball's 2R x 2R box is inside a brick. */
static bool overlaps_brick(const World *w, const Ball *b)
{
    const Field *f = &w->field;
    uint8_t x0 = (uint8_t)((uint16_t)(b->x - BALL_R) >> 8);
    uint8_t x1 = (uint8_t)((uint16_t)(b->x + BALL_R - 1) >> 8);
    uint8_t y0 = (uint8_t)((uint16_t)(b->y - BALL_R) >> 8);
    uint8_t y1 = (uint8_t)((uint16_t)(b->y + BALL_R - 1) >> 8);

    return f->cells[y0][x0] != BRICK_NONE || f->cells[y0][x1] != BRICK_NONE
        || f->cells[y1][x0] != BRICK_NONE || f->cells[y1][x1] != BRICK_NONE;
}

void world_new_stage(World *w) BB_BANKED
{
    uint8_t i;

    for (i = 0; i < BALL_TYPES; i++) w->agg_brick[i] = BRICK_NONE;  /* indices are reused */
    w->ntrace = 0;                      /* traces point at the old layout's cells */
    for (i = 0; i < w->nballs; i++) {
        Ball *b = &w->balls[i];
        b->tgt = BRICK_NONE;                    /* brick indices are reused */
        if (overlaps_brick(w, b)) {
            b->x = (int16_t)(BALL_R + (int16_t)(rng_next(&w->rng) % (uint16_t)(FIELD_W_UNITS - 2 * BALL_R)));
            b->y = (int16_t)(FIELD_H_UNITS - CELL_UNITS / 2);
            if (b->vy > 0) b->vy = (int16_t)-b->vy;   /* head up, away from the floor */
        }
    }
}

/* Removes the last pool ball of `type` (swap with the last ball). */
static void pool_remove(World *w, uint8_t type)
{
    uint8_t i = w->nballs;

    while (i > 0u) {
        i--;
        if (w->balls[i].type == type) {
            w->balls[i] = w->balls[--w->nballs];
            return;
        }
    }
}

/* Works out sim[] from owned[] and pool_cap, then adds/removes real balls to match. */
static void rebalance(World *w)
{
    uint16_t total = 0, rem[BALL_TYPES];
    uint8_t target[BALL_TYPES], have[BALL_TYPES];
    uint8_t t, i, cap = w->pool_cap, used = 0, k = 0;

    for (t = 0; t < BALL_TYPES; t++) {
        total = (uint16_t)(total + w->owned[t]);
        if (w->owned[t]) k++;
    }

    if (total <= cap) {
        for (t = 0; t < BALL_TYPES; t++) target[t] = (uint8_t)w->owned[t];
    } else {
        /* one each for every owned type, the rest by largest remainder */
        uint8_t r = (uint8_t)(cap - k);
        for (t = 0; t < BALL_TYPES; t++) {
            uint16_t share = (uint16_t)(w->owned[t] * r);
            target[t] = w->owned[t] ? (uint8_t)(1u + share / total) : 0u;
            rem[t] = w->owned[t] ? (uint16_t)(share % total) : 0u;
            used = (uint8_t)(used + target[t]);
        }
        while (used < cap) {
            uint8_t best = 0xFFu;
            for (t = 0; t < BALL_TYPES; t++) {
                if (target[t] < w->owned[t] && (best == 0xFFu || rem[t] > rem[best])) best = t;
            }
            if (best == 0xFFu) break;
            target[best]++;
            rem[best] = 0;
            used++;
        }
    }

    /* remove surplus first so there's room to add */
    for (t = 0; t < BALL_TYPES; t++) have[t] = 0;
    for (i = 0; i < w->nballs; i++) have[w->balls[i].type]++;
    for (t = 0; t < BALL_TYPES; t++)
        while (have[t] > target[t]) { pool_remove(w, t); have[t]--; }
    for (t = 0; t < BALL_TYPES; t++)
        while (have[t] < target[t]) { pool_add(w, t); have[t]++; }

    for (t = 0; t < BALL_TYPES; t++) {
        uint16_t hidden = (uint16_t)(w->owned[t] - target[t]);
        w->sim[t] = target[t];
        if (target[t] == 0u) {
            w->agg_mult[t] = 0;
        } else {
            /* hidden / real * AGG_GAIN, in 8.8. Rare path: 32-bit maths is fine. */
            uint32_t m = ((uint32_t)hidden * AGG_GAIN) / target[t];
            w->agg_mult[t] = m > 0xFFFFu ? 0xFFFFu : (uint16_t)m;
        }
    }
}

bool world_add_ball(World *w, uint8_t type) BB_BANKED
{
    uint16_t total = 0;
    uint8_t t;

    for (t = 0; t < BALL_TYPES; t++) total = (uint16_t)(total + w->owned[t]);
    if (total >= OWNED_MAX) return false;
    w->owned[type]++;
    rebalance(w);
    return true;
}

void world_set_owned(World *w, uint8_t type, uint16_t count) BB_BANKED
{
    uint16_t others = 0;
    uint8_t t;

    for (t = 0; t < BALL_TYPES; t++)
        if (t != type) others = (uint16_t)(others + w->owned[t]);
    if (count > OWNED_MAX - others) count = (uint16_t)(OWNED_MAX - others);
    w->owned[type] = count;
    rebalance(w);
}

void world_set_pool_cap(World *w, uint8_t cap) BB_BANKED
{
    if (cap == 0u) cap = 1u;
#if MAX_BALLS < 255
    if (cap > MAX_BALLS) cap = MAX_BALLS;
#endif
    w->pool_cap = cap;
    rebalance(w);
}

void world_set_speed(World *w, uint8_t type, uint8_t speed) BB_BANKED
{
    uint8_t i;

    w->speed[type] = speed;
    for (i = 0; i < w->nballs; i++) {
        Ball *b = &w->balls[i];
        if (b->type == type) world_set_velocity(w, b, b->vx < 0, b->vy < 0);
    }
}

void world_set_damage(World *w, uint8_t type, uint8_t size, uint16_t units) BB_BANKED
{
    w->dmg[type][size] = units ? units : 1u;
}

static uint16_t mix(uint16_t h, uint16_t v)
{
    return (uint16_t)(((uint16_t)(h << 1) | (uint16_t)(h >> 15)) ^ v);
}

uint16_t world_checksum(const World *w) BB_BANKED
{
    const Field *f = &w->field;
    uint16_t h = 0;
    uint8_t i;

    for (i = 0; i < w->nballs; i++) {
        const Ball *b = &w->balls[i];
        h = mix(h, (uint16_t)b->x);
        h = mix(h, (uint16_t)b->y);
        h = mix(h, (uint16_t)b->vx);
        h = mix(h, (uint16_t)b->vy);
        h = mix(h, b->ang);
        h = mix(h, b->tgt);
    }
    for (i = 0; i < f->count; i++) {
        h = mix(h, f->bricks[i].hp);
        h = mix(h, f->bricks[i].info & (uint8_t)~BI_DIRTY);
    }
    h = mix(h, f->alive);
    h = mix(h, (uint16_t)w->hits);
    return h;
}
