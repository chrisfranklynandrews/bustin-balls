#include "rng.h"

void rng_seed(Rng *r, uint16_t seed)
{
    r->state = seed ? seed : (uint16_t)0xACE1u;
}

uint16_t rng_next(Rng *r)
{
    uint16_t x = r->state;
    x ^= (uint16_t)(x << 7);
    x ^= (uint16_t)(x >> 9);
    x ^= (uint16_t)(x << 8);
    r->state = x;
    return x;
}
