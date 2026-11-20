/*
 * core.h - shared game core entry points (platform independent).
 */
#ifndef BB_CORE_H
#define BB_CORE_H

#include "bb_types.h"

#define CORE_VERSION_MAJOR 0
#define CORE_VERSION_MINOR 1

/*
 * Determinism probe: runs `steps` iterations of core arithmetic from `seed`
 * and folds the results into a 16-bit checksum. PC and Z80 builds must agree.
 */
uint16_t core_checksum(uint16_t seed, uint16_t steps);

/* Writes `v` as 4 uppercase hex digits plus a NUL terminator (5 bytes). */
void core_fmt_hex16(char *out, uint16_t v);

#endif
