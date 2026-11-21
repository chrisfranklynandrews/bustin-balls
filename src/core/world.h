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
} Ball;

typedef struct {
    Field    field;
    Ball     balls[MAX_BALLS];
    uint8_t  nballs;
    Rng      rng;
    uint8_t  speed[BALL_TYPES];               /* units per tick */
    uint16_t dmg[BALL_TYPES][BRICK_SIZES];    /* HP units per hit (hp_units_per_hit) */
    uint32_t tick;
    uint32_t hits;
} World;

/* Default base speeds (units per tick). Provisional, to be tuned. */
extern const uint8_t ball_base_speed[BALL_TYPES];

void world_init(World *w, uint16_t seed);
/* Spawns at the bottom centre heading upward at a random angle. False if the pool is full. */
bool world_add_ball(World *w, uint8_t type);
/* Rescales every ball of that type, keeping directions. speed must be 1..255. */
void world_set_speed(World *w, uint8_t type, uint8_t speed);
void world_set_damage(World *w, uint8_t type, uint8_t size, uint16_t units);
void world_step(World *w);
/* Order-sensitive digest of balls and bricks, for PC-vs-Z80 cross-checks. */
uint16_t world_checksum(const World *w);

#endif
