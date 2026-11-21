/*
 * world.h - the simulated ball pool moving through the brick field.
 *
 * One world_step() is one simulation tick (SIM_HZ per second). Balls bounce
 * off all four walls and off bricks; there's no paddle. Collision uses the
 * cell at the ball's leading edge on each axis, moving X then Y.
 */
#ifndef BB_WORLD_H
#define BB_WORLD_H

#include "bb_types.h"
#include "config.h"
#include "field.h"
#include "rng.h"

enum { BALL_BASIC = 0, BALL_HEAVY = 1, BALL_POISON = 2, BALL_SEEKING = 3, BALL_TYPES = 4 };

/* Directions: 8 angles per quadrant, 25..65 degrees; signs live in vx/vy. */
#define BALL_ANGLES 8u

typedef struct {
    int16_t x, y;     /* centre, 8.8 cells */
    int16_t vx, vy;   /* units per tick */
    uint8_t type;
    uint8_t ang;      /* 0..BALL_ANGLES-1 */
    uint8_t tgt;      /* Seeking: brick it's steering for, BRICK_NONE if none */
} Ball;

/*
 * Seeking balls (design.md section 2): steer for a target brick (a random
 * live one, kept until it breaks). On every wall bounce, and every
 * SEEK_PERIOD ticks in flight, the ball turns to whichever of its 8 angles
 * points closest at the target. Power of two.
 */
#define SEEK_PERIOD 64u

/*
 * Owned vs simulated balls (design.md §2):
 *   owned[t]  - balls the player has (the HUD number), total <= OWNED_MAX
 *   sim[t]    - how many of them are real balls in the pool (<= pool_cap)
 * The pool is shared between types: every owned type gets at least one real
 * ball, the rest proportionally. Each real hit by a pool ball of type t also
 * earns agg_mult[t] (8.8 fixed) "hidden" hits, which land on a brick found by
 * a ray from a random edge of the field - so hidden balls hit exposed bricks,
 * and slow down exactly when the real balls do.
 */
#define OWNED_MAX       256u
#define AGG_MAX_PER_TICK  8u   /* hidden hits emitted per type per tick; the rest carry over */
/*
 * Gain on hidden hits (8.8). Hidden hits always find an exposed brick, which
 * removes the bricks real balls would hit next, so real balls earn fewer
 * hidden hits than an all-real swarm would. Measured with `make pc-calib`
 * (design.md §2): without gain the pool delivered 0.67-0.83 of a full sim.
 * On the 24x24 field, 1.4375 gives 0.90-1.06 across 16..255 owned and mixed
 * types (the 32x20 field needed 1.625).
 * Re-run pc-calib after changing ball speeds, layouts or hit rules.
 */
#define AGG_GAIN 368u          /* 1.4375 */

typedef struct {
    Field    field;
    Ball     balls[MAX_BALLS];
    uint8_t  nballs;
    uint8_t  pool_cap;                        /* runtime pool size, <= MAX_BALLS */
    Rng      rng;
    uint8_t  speed[BALL_TYPES];               /* units per tick */
    uint16_t dmg[BALL_TYPES][BRICK_SIZES];    /* HP units per hit (hp_units_per_hit) */
    uint16_t owned[BALL_TYPES];
    uint8_t  sim[BALL_TYPES];
    uint16_t agg_mult[BALL_TYPES];            /* hidden hits per real hit, 8.8 */
    uint16_t agg_credit[BALL_TYPES];          /* pending hidden hits, 8.8 */
    uint8_t  agg_brick[BALL_TYPES];           /* brick the current hidden burst is hitting */
    uint32_t tick;
    uint32_t hits;                            /* hits by real (pool) balls */
    uint32_t agg_hits;                        /* hidden hits */
    uint32_t agg_missed;                      /* hidden hits whose rays found nothing */
} World;

/* Internal to the core (world.c, seek.c): cos/sin * 128 of the 8 angles, and
   setting a ball's velocity from its angle, type speed and direction signs. */
extern const uint8_t ang_cos[BALL_ANGLES];
extern const uint8_t ang_sin[BALL_ANGLES];
void world_set_velocity(World *w, Ball *b, bool neg_x, bool neg_y);

/* Default base speeds (units per tick). Provisional, to be tuned. */
extern const uint8_t ball_base_speed[BALL_TYPES];

void world_init(World *w, uint16_t seed);
/* Buys one ball of `type`: owned++ and the pool is rebalanced. New real balls
   spawn at the bottom centre heading upward. False at OWNED_MAX. */
bool world_add_ball(World *w, uint8_t type);
/* Sets how many balls of `type` are owned (clamped so the total stays <= OWNED_MAX). */
void world_set_owned(World *w, uint8_t type, uint16_t count);
/* Removes every ball, owned and simulated. */
void world_clear_balls(World *w);
/* Changes the pool size (1..MAX_BALLS) and rebalances. */
void world_set_pool_cap(World *w, uint8_t cap);
/* Rescales every ball of that type, keeping directions. speed must be 1..255. */
void world_set_speed(World *w, uint8_t type, uint8_t speed);
void world_set_damage(World *w, uint8_t type, uint8_t size, uint16_t units);
/* Call after loading a new layout into w->field: balls that now overlap a
   brick are moved back to the bottom row (otherwise they'd hit every tick). */
void world_new_stage(World *w);
void world_step(World *w);
/* Order-sensitive digest of balls and bricks, for PC-vs-Z80 cross-checks. */
uint16_t world_checksum(const World *w);

#endif
