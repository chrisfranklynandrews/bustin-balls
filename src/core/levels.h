/*
 * levels.h - brick layouts: the stage 1 layout, the hand-made levels
 * (level_data.h, from the levels/ .txt files) and a procedural test layout.
 * Layouts keep the bottom rows empty: balls spawn at the bottom centre.
 */
#ifndef BB_LEVELS_H
#define BB_LEVELS_H

#include "field.h"

/* Clears the field and builds test layout `variant` (0..). */
void level_load_test(Field *f, uint8_t variant) BB_BANKED;

/*
 * Layout for a run stage (1-based). Stage 1 is a small layout so a single
 * starting ball clears it quickly and reliably (luck matters a lot with one
 * ball); later stages go through the hand-made levels and the procedural
 * layout in shuffled cycles (levels.c).
 */
void level_load_stage(Field *f, uint16_t stage) BB_BANKED;

/* Which layout level_load_stage uses: LEVEL_FIRST for stage 1, else an index
   into the pool (hand-made levels first, then the procedural one). */
#define LEVEL_FIRST 0xFFu
/* Procedural layouts in the pool, after the hand-made levels. */
#define LEVEL_PROCEDURAL 1u
uint8_t level_for_stage(uint16_t stage) BB_BANKED;
/* The same choice for a pool of n layouts (n >= 1): tests pin the shuffle
   with fixed n, so adding levels doesn't change their goldens. */
uint8_t level_pick(uint16_t stage, uint8_t n) BB_BANKED;
/* HP and pay scales (Q4.12, level_balance.h) for a stage's layout: the
   hand-made level's, x1 for stage 1 and the procedural layout. */
void level_stage_balance(uint16_t stage, uint16_t *hp, uint16_t *pay) BB_BANKED;

#endif
