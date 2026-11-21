/*
 * levels.h - brick layouts. For Phase 2 just a procedural test layout;
 * a real level format and editor come in Phase 9.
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
 * ball); later stages use the full test layouts for now.
 */
void level_load_stage(Field *f, uint16_t stage) BB_BANKED;

#endif
