/*
 * gradient.h - the backdrop gradient (gfx.c): a subtle vertical ramp
 * behind everything, showing through colour-0-transparent pixels (cracks,
 * empty cells, the margins). It is generated at boot into gradient memory
 * in 16-line segments (Spark bank 2, see gradient.c), so it costs no
 * fixed-bank ROM table.
 */
#ifndef BB_SPARK_GRADIENT_H
#define BB_SPARK_GRADIENT_H

#include "bb_types.h"

/* Load the ramp (one entry per screen line) and enable it. Boot only. */
void gradient_init(void) __banked;

#endif
