/*
 * seek.h - Seeking ball steering, called by world.c. Internal to the core.
 */
#ifndef BB_SEEK_H
#define BB_SEEK_H

#include "world.h"

/* Keeps or picks the ball's target brick and turns it to the closest angle. */
void world_seek(World *w, Ball *b) BB_BANKED;

#endif
