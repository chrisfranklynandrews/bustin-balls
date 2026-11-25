/*
 * world_setup.h - world functions that run when something changes, not
 * every tick (world_setup.c, ROM bank 3 on SMS). Included by world.h.
 */
#ifndef BB_WORLD_SETUP_H
#define BB_WORLD_SETUP_H

#include "world.h"

void world_init(World *w, uint16_t seed) BB_BANKED;
/* Buys one ball of `type`: owned++ and the pool is rebalanced. New real balls
   spawn at the bottom centre heading upward. False at OWNED_MAX. */
bool world_add_ball(World *w, uint8_t type) BB_BANKED;
/* Sets how many balls of `type` are owned (clamped so the total stays <= OWNED_MAX). */
void world_set_owned(World *w, uint8_t type, uint16_t count) BB_BANKED;
/* Removes every ball, owned and simulated. */
void world_clear_balls(World *w) BB_BANKED;
/* Changes the pool size (1..MAX_BALLS) and rebalances. */
void world_set_pool_cap(World *w, uint8_t cap) BB_BANKED;
/* Rescales every ball of that type, keeping directions. speed must be 1..255. */
void world_set_speed(World *w, uint8_t type, uint8_t speed) BB_BANKED;
void world_set_damage(World *w, uint8_t type, uint8_t size, uint16_t units) BB_BANKED;
/* Call after loading a new layout into w->field: balls that now overlap a
   brick are moved back to the bottom row (otherwise they'd hit every tick). */
void world_new_stage(World *w) BB_BANKED;
/* Order-sensitive digest of balls and bricks, for PC-vs-Z80 cross-checks. */
uint16_t world_checksum(const World *w) BB_BANKED;

#endif
