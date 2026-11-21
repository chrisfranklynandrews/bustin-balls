#include "world.h"

const uint8_t ball_base_speed[BALL_TYPES] = {
    64u,  /* Basic:   0.25 cell/tick = 12.5 cells/s (100 px/s on SMS) */
    40u,  /* Heavy:   slower */
    64u,  /* Poison */
    52u,  /* Seeking */
};

/* cos/sin * 128 for 25, 31, 37, 43, 47, 53, 59, 65 degrees */
static const uint8_t ang_cos[BALL_ANGLES] = { 116u, 110u, 102u, 94u, 87u, 77u, 66u, 54u };
static const uint8_t ang_sin[BALL_ANGLES] = { 54u, 66u, 77u, 87u, 94u, 102u, 110u, 116u };

/* Poisoned bricks take 1.5x damage (placeholder factor). */
#define POISON_BONUS(u) ((uint16_t)((u) >> 1))

static int16_t comp(uint8_t speed, uint8_t c)
{
    /* speed * c / 128; max 255 * 116 / 128 = 231 */
    return (int16_t)(((uint16_t)speed * c) >> 7);
}

static void set_velocity(World *w, Ball *b, bool neg_x, bool neg_y)
{
    uint8_t s = w->speed[b->type];
    int16_t vx = comp(s, ang_cos[b->ang]);
    int16_t vy = comp(s, ang_sin[b->ang]);

    if (vx == 0) vx = 1;
    if (vy == 0) vy = 1;
    b->vx = neg_x ? (int16_t)-vx : vx;
    b->vy = neg_y ? (int16_t)-vy : vy;
}

void world_init(World *w, uint16_t seed)
{
    uint8_t t, s;

    field_clear(&w->field);
    w->nballs = 0;
    rng_seed(&w->rng, seed);
    for (t = 0; t < BALL_TYPES; t++) {
        w->speed[t] = ball_base_speed[t];
        for (s = 0; s < BRICK_SIZES; s++) w->dmg[t][s] = 1u;
    }
    w->tick = 0;
    w->hits = 0;
}

bool world_add_ball(World *w, uint8_t type)
{
    Ball *b;
    uint16_t r;

    if (w->nballs >= MAX_BALLS) return false;
    b = &w->balls[w->nballs++];
    r = rng_next(&w->rng);
    b->type = type;
    b->ang = (uint8_t)(r & (BALL_ANGLES - 1u));
    b->x = (int16_t)(FIELD_W_UNITS / 2);
    b->y = (int16_t)(FIELD_H_UNITS - CELL_UNITS / 2);
    set_velocity(w, b, (r & 0x100u) != 0u, true);   /* always upward */
    return true;
}

void world_set_speed(World *w, uint8_t type, uint8_t speed)
{
    uint8_t i;

    w->speed[type] = speed;
    for (i = 0; i < w->nballs; i++) {
        Ball *b = &w->balls[i];
        if (b->type == type) set_velocity(w, b, b->vx < 0, b->vy < 0);
    }
}

void world_set_damage(World *w, uint8_t type, uint8_t size, uint16_t units)
{
    w->dmg[type][size] = units ? units : 1u;
}

/* A ball of `b->type` hits brick `idx`. */
static void hit(World *w, const Ball *b, uint8_t idx)
{
    Field *f = &w->field;
    Brick *br = &f->bricks[idx];
    uint16_t u = w->dmg[b->type][br->info & BI_SIZE_MASK];

    if (br->info & BI_POISONED) {
        uint16_t bonus = POISON_BONUS(u);
        u = (uint16_t)(u > (uint16_t)(HP_FULL - bonus) ? HP_FULL : u + bonus);
    }
    w->hits++;
    if (!field_hit(f, idx, u) && b->type == BALL_POISON) field_poison(f, idx);
}

/* Wall bounce extras: occasional angle nudge (breaks repeating loops) and seeking. */
static void wall_bounce(World *w, Ball *b)
{
    uint16_t r = rng_next(&w->rng);

    if ((r & 3u) == 0u) {
        if ((r & 4u) && b->ang + 1u < BALL_ANGLES) b->ang++;
        else if (!(r & 4u) && b->ang > 0u) b->ang--;
        set_velocity(w, b, b->vx < 0, b->vy < 0);
    }
    if (b->type == BALL_SEEKING && w->field.alive) {
        /* aim at a random live brick: pick a start index, scan to the next live one */
        Field *f = &w->field;
        uint8_t i = (uint8_t)((uint8_t)(r >> 8) % f->count);
        uint8_t n;
        for (n = 0; n < f->count; n++) {
            const Brick *t = &f->bricks[i];
            if (t->info & BI_ALIVE) {
                int16_t tx = (int16_t)(t->x * CELL_UNITS + CELL_UNITS / 2);
                int16_t ty = (int16_t)(t->y * CELL_UNITS + CELL_UNITS / 2);
                if ((tx < b->x) != (b->vx < 0)) b->vx = (int16_t)-b->vx;
                if ((ty < b->y) != (b->vy < 0)) b->vy = (int16_t)-b->vy;
                break;
            }
            if (++i >= f->count) i = 0;
        }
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
        b->vx = (int16_t)-b->vx;
        wall_bounce(w, b);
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
        b->vy = (int16_t)-b->vy;
        wall_bounce(w, b);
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

    for (i = 0; i < w->nballs; i++) step_ball(w, &w->balls[i]);
    w->tick++;
}

static uint16_t mix(uint16_t h, uint16_t v)
{
    return (uint16_t)(((uint16_t)(h << 1) | (uint16_t)(h >> 15)) ^ v);
}

uint16_t world_checksum(const World *w)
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
    }
    for (i = 0; i < f->count; i++) {
        h = mix(h, f->bricks[i].hp);
        h = mix(h, f->bricks[i].info & (uint8_t)~BI_DIRTY);
    }
    h = mix(h, f->alive);
    h = mix(h, (uint16_t)w->hits);
    return h;
}
