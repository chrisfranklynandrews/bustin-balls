/*
 * levels.h - brick layouts. For Phase 2 just a procedural test layout;
 * a real level format and editor come in Phase 9.
 * Layouts keep the bottom rows empty: balls spawn at the bottom centre.
 */
#ifndef BB_LEVELS_H
#define BB_LEVELS_H

#include "field.h"

/* Clears the field and builds test layout `variant` (0..). */
void level_load_test(Field *f, uint8_t variant);

#endif
