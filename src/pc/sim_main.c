/*
 * ballbreaker-sim - headless PC simulator. For now it just exercises the core.
 * Usage: ballbreaker-sim [seed] [steps]
 */
#include <stdio.h>
#include <stdlib.h>
#include "core.h"

int main(int argc, char **argv)
{
    uint16_t seed  = (uint16_t)(argc > 1 ? strtoul(argv[1], NULL, 0) : 1u);
    uint16_t steps = (uint16_t)(argc > 2 ? strtoul(argv[2], NULL, 0) : 1000u);
    char hex[5];

    core_fmt_hex16(hex, core_checksum(seed, steps));
    printf("Ball Breaker core v%d.%d\n", CORE_VERSION_MAJOR, CORE_VERSION_MINOR);
    printf("seed=%u steps=%u checksum=0x%s\n", (unsigned)seed, (unsigned)steps, hex);
    return 0;
}
