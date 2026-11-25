#include "world.h"
#include "seek.h"
#include "world_int.h"
#include "field_build.h"

const uint8_t ball_base_speed[BALL_TYPES] = {
    96u,  /* Basic:   0.375 cell/tick = 18.75 cells/s (150 px/s on SMS) */
    64u,  /* Heavy:   slower */
    96u,  /* Poison */
    80u,  /* Seeking */
};

/* cos/sin * 128 for 25, 31, 37, 43, 47, 53, 59, 65 degrees */
const uint8_t world_ang_cos[BALL_ANGLES] = { 116u, 110u, 102u, 94u, 87u, 77u, 66u, 54u };
const uint8_t world_ang_sin[BALL_ANGLES] = { 54u, 66u, 77u, 87u, 94u, 102u, 110u, 116u };

/* Poisoned bricks take 1.5x damage (placeholder factor). */
#define POISON_BONUS(u) ((uint16_t)((u) >> 1))

static int16_t comp(uint8_t speed, uint8_t c)
{
    /* speed * c / 128; max 255 * 116 / 128 = 231 */
    return (int16_t)(((uint16_t)speed * c) >> 7);
}

void world_set_velocity(World *w, Ball *b, bool neg_x, bool neg_y)
{
    uint8_t s = w->speed[b->type];
    int16_t vx = comp(s, world_ang_cos[b->ang]);
    int16_t vy = comp(s, world_ang_sin[b->ang]);

    if (vx == 0) vx = 1;
    if (vy == 0) vy = 1;
    b->vx = neg_x ? (int16_t)-vx : vx;
    b->vy = neg_y ? (int16_t)-vy : vy;
}

/* A ball of `type` (real or hidden) hits brick `idx`. */
static void apply_hit(World *w, uint8_t type, uint8_t idx)
{
    Field *f = &w->field;
    Brick *br = &f->bricks[idx];
    uint16_t u = w->dmg[type][br->info & BI_SIZE_MASK];

    if (br->info & BI_POISONED) {
        uint16_t bonus = POISON_BONUS(u);
        u = (uint16_t)(u > (uint16_t)(HP_FULL - bonus) ? HP_FULL : u + bonus);
    }
    if (!field_hit(f, idx, u) && type == BALL_POISON) field_poison(f, idx);
}

/* A real (pool) ball hits a brick: apply it and earn hidden hits for its type. */
static void hit(World *w, const Ball *b, uint8_t idx)
{
    uint16_t c = w->agg_credit[b->type];
    uint16_t m = w->agg_mult[b->type];

    w->hits++;
    apply_hit(w, b->type, idx);
    w->agg_credit[b->type] = (uint16_t)(c > (uint16_t)(0xFFFFu - m) ? 0xFFFFu : c + m);
}

/*
 * Target for hidden hits: cast a ray from a random edge along a random
 * row/column and take the first brick, so hidden balls hit exposed bricks
 * like real ones. BRICK_NONE only when the field is empty.
 *
 * The ray never misses: if the random lane is empty, it moves on to the next
 * lane that has brick cells (row_cells/col_cells). Misses matter - a lost
 * hidden hit slows the stage, which lowers the real balls' hit rate, which
 * earns fewer hidden hits, and the shortfall compounds (Phase 3 calibration).
 *
 * Z80 notes: lanes are picked with multiply-and-shift rather than % (a division
 * routine under SDCC) and the scan walks a pointer instead of 2D indexing.
 */
static uint8_t agg_target(World *w)
{
    const Field *f = &w->field;
    const uint8_t *c;
    uint16_t r;
    uint8_t lane, idx;
    int8_t step;

    if (!f->alive) return BRICK_NONE;
    r = rng_next(&w->rng);
    if (r & 2u) {   /* along a column, from the top or bottom edge */
        lane = (uint8_t)(((uint16_t)(uint8_t)(r >> 8) * GRID_W) >> 8);
        while (!f->col_cells[lane]) if (++lane >= GRID_W) lane = 0;
        c = (r & 1u) ? &f->cells[GRID_H - 1u][lane] : &f->cells[0][lane];
        step = (r & 1u) ? (int8_t)-(int8_t)GRID_W : (int8_t)GRID_W;
    } else {        /* along a row, from the left or right edge */
        lane = (uint8_t)(((uint16_t)(uint8_t)(r >> 8) * GRID_H) >> 8);
        while (!f->row_cells[lane]) if (++lane >= GRID_H) lane = 0;
        c = (r & 1u) ? &f->cells[lane][GRID_W - 1u] : &f->cells[lane][0];
        step = (r & 1u) ? (int8_t)-1 : (int8_t)1;
    }
    /* the lane has a brick cell, so this ends inside the field */
    while ((idx = *c) == BRICK_NONE) c += step;
    return idx;
}

/*
 * Spend earned hidden hits, at most AGG_MAX_PER_TICK per type per tick.
 * Bursts: consecutive hidden hits of a type keep hitting the brick the last
 * ray found until it breaks - same per-hit damage and poison rules, but one
 * ray per brick instead of one per hit (Z80 cost).
 */
static void emit_hidden(World *w)
{
    uint8_t t, n, idx;

    for (t = 0; t < BALL_TYPES; t++) {
        n = (uint8_t)(w->agg_credit[t] >> 8);
        if (n == 0u) continue;
        if (n > AGG_MAX_PER_TICK) n = AGG_MAX_PER_TICK;
        w->agg_credit[t] = (uint16_t)(w->agg_credit[t] - (uint16_t)((uint16_t)n << 8));
        idx = w->agg_brick[t];
        while (n--) {
            if (idx == BRICK_NONE || !(w->field.bricks[idx].info & BI_ALIVE)) {
                idx = agg_target(w);
                if (idx == BRICK_NONE) {
                    w->agg_missed++;
                    continue;
                }
            }
            w->agg_hits++;
            apply_hit(w, t, idx);
        }
        w->agg_brick[t] = idx;
    }
}

/*
 * Wall bounce extras, after the velocity on that axis has been reflected.
 * Seeking balls re-aim first, but keep the reflection on the axis that hit
 * the wall: the ball hasn't moved this step, and a target between it and the
 * wall would otherwise turn it straight back into the wall every tick.
 * Then the occasional angle nudge (all types) breaks repeating loops; a
 * nudged Seeking ball is corrected at its next re-aim.
 */
static void wall_bounce(World *w, Ball *b, bool x_axis)
{
    uint16_t r;

    if (b->type == BALL_SEEKING) {
        bool neg = x_axis ? (b->vx < 0) : (b->vy < 0);
        world_seek(w, b);
        if (x_axis && (b->vx < 0) != neg) b->vx = (int16_t)-b->vx;
        if (!x_axis && (b->vy < 0) != neg) b->vy = (int16_t)-b->vy;
    }
    r = rng_next(&w->rng);
    if ((r & 3u) == 0u) {
        if ((r & 4u) && b->ang + 1u < BALL_ANGLES) b->ang++;
        else if (!(r & 4u) && b->ang > 0u) b->ang--;
        world_set_velocity(w, b, b->vx < 0, b->vy < 0);
    }
}

/*
 * The hot path: ~2,500 Z80 T-states per ball under SDCC (design.md §4).
 * Candidate for a hand-written Z80 version if profiling the real game says so.
 */
static void step_ball(World *w, Ball *b)
{
    Field *f = &w->field;
    int16_t n, edge;
    uint8_t idx;

    /* X axis */
    n = (int16_t)(b->x + b->vx);
    edge = (int16_t)(b->vx > 0 ? n + BALL_R : n - BALL_R);
    if (edge < 0 || edge >= FIELD_W_UNITS) {
        /* a fast ball can reach past the wall from a cell away: the brick
           in the edge column (if any) is in the way first */
        idx = f->cells[(uint8_t)((uint16_t)b->y >> 8)][edge < 0 ? 0u : GRID_W - 1u];
        b->vx = (int16_t)-b->vx;
        if (idx != BRICK_NONE) hit(w, b, idx);
        else wall_bounce(w, b, true);
    } else {
        idx = f->cells[(uint8_t)((uint16_t)b->y >> 8)][(uint8_t)((uint16_t)edge >> 8)];
        if (idx != BRICK_NONE) {
            hit(w, b, idx);
            b->vx = (int16_t)-b->vx;
        } else {
            b->x = n;
        }
    }

    /* Y axis */
    n = (int16_t)(b->y + b->vy);
    edge = (int16_t)(b->vy > 0 ? n + BALL_R : n - BALL_R);
    if (edge < 0 || edge >= FIELD_H_UNITS) {
        idx = f->cells[edge < 0 ? 0u : GRID_H - 1u][(uint8_t)((uint16_t)b->x >> 8)];
        b->vy = (int16_t)-b->vy;
        if (idx != BRICK_NONE) hit(w, b, idx);
        else wall_bounce(w, b, false);
    } else {
        idx = f->cells[(uint8_t)((uint16_t)edge >> 8)][(uint8_t)((uint16_t)b->x >> 8)];
        if (idx != BRICK_NONE) {
            hit(w, b, idx);
            b->vy = (int16_t)-b->vy;
        } else {
            b->y = n;
        }
    }
}

void world_step(World *w)
{
    uint8_t i;

    /* Periodic Seeking re-aim, staggered by pool index: the ball in slot i
       re-aims when (tick + i) % SEEK_PERIOD == 0, so at most one slot is due
       per tick - checked once here rather than per ball. */
    i = (uint8_t)((uint8_t)(0u - (uint8_t)w->tick) & (SEEK_PERIOD - 1u));
    if (i < w->nballs && w->balls[i].type == BALL_SEEKING) world_seek(w, &w->balls[i]);
    for (i = 0; i < w->nballs; i++) step_ball(w, &w->balls[i]);
    emit_hidden(w);
    w->tick++;
}
