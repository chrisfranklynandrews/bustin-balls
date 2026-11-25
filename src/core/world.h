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

/* Default base speeds (units per tick). Provisional, to be tuned. */
extern const uint8_t ball_base_speed[BALL_TYPES];

void world_step(World *w);

/* Everything else (setup, purchases, the checksum) is banked on SMS. */
#include "world_setup.h"

#endif
