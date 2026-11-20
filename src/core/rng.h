/*
 * rng.h - deterministic 16-bit PRNG (xorshift16, period 65535).
 * Same seed gives the same sequence on every platform.
 */
#ifndef BB_RNG_H
#define BB_RNG_H

#include "bb_types.h"

typedef struct {
    uint16_t state;
} Rng;

void     rng_seed(Rng *r, uint16_t seed); /* seed 0 is remapped to a non-zero value */
uint16_t rng_next(Rng *r);

#endif
