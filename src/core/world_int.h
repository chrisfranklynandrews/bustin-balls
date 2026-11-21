/*
 * world_int.h - internal to the core simulation (world.c, seek.c). Platform
 * code includes world.h only.
 */
#ifndef BB_WORLD_INT_H
#define BB_WORLD_INT_H

#include "world.h"

/* cos/sin * 128 of the 8 angles (25..65 degrees). */
extern const uint8_t world_ang_cos[BALL_ANGLES];
extern const uint8_t world_ang_sin[BALL_ANGLES];
/* Sets a ball's velocity from its angle, its type's speed and direction signs. */
void world_set_velocity(World *w, Ball *b, bool neg_x, bool neg_y);

#endif
