/*
 * autoplay.h - a simple greedy player: repeatedly buy the cheapest thing it
 * can afford (any ball type, any upgrade). Used by the balancing bot on PC
 * and by the cross-check tests; could become an in-game "auto-buy" later.
 */
#ifndef BB_AUTOPLAY_H
#define BB_AUTOPLAY_H

#include "economy.h"

/* Makes up to max_buys purchases. Returns how many it made. */
uint8_t autoplay_step(Run *r, World *w, uint8_t max_buys);

#endif
