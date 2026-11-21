/*
 * bb_types.h - fixed-width types for the shared core.
 *
 * Portability rules for everything under src/core (enforced by `make lint`):
 *   - No plain `int`/`long`/`short`: SDCC's int is 16-bit, GCC's is 32-bit.
 *   - No floating point.
 *   - No dynamic allocation.
 *   - Cast results of arithmetic on narrow types back explicitly: on GCC,
 *     uint16_t operands are promoted to 32-bit int before the operation.
 */
#ifndef BB_TYPES_H
#define BB_TYPES_H

#include <stddef.h>   /* NULL: SDCC doesn't get it from anywhere else */
#include <stdint.h>
#include <stdbool.h>

#endif
