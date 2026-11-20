#include "core.h"
#include "rng.h"

uint16_t core_checksum(uint16_t seed, uint16_t steps)
{
    Rng r;
    uint16_t sum = 0;
    uint16_t i;

    rng_seed(&r, seed);
    for (i = 0; i < steps; i++) {
        /* rotate-left-by-1 then mix: order-sensitive, so any divergence shows */
        sum = (uint16_t)((uint16_t)(sum << 1) | (uint16_t)(sum >> 15));
        sum ^= rng_next(&r);
    }
    return sum;
}

void core_fmt_hex16(char *out, uint16_t v)
{
    static const char digits[] = "0123456789ABCDEF";
    uint8_t i;

    for (i = 0; i < 4u; i++) {
        out[3u - i] = digits[v & 0xFu];
        v = (uint16_t)(v >> 4);
    }
    out[4] = '\0';
}
