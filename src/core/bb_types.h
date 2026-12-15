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

/*
 * BB_BANKED marks functions of modules that the SMS ROM puts in a switchable
 * code bank (Makefile: SMS_BANK1_SRC, SMS_BANK2_SRC). There, calls go through
 * SDCC's bank-switching trampoline. Empty in every other build. Every public
 * function of a banked module must carry it, in the header and the
 * definition (`make lint` checks the headers).
 *
 * The Spark build defines BB_SPARK_BANKED instead (src/spark/Makefile): the
 * same modules are banked there too, by guarded `#pragma codeseg BANKk` in
 * each banked .c file. Spark's fixed bank is the last one (bank 4 of 5;
 * bank 3 holds the loading-screen title) and plays the role of SMS
 * bank 0; the switchable modules move SMS 1/2/3 -> Spark 0/1/2.
 * `make lint` (tools/check-spark-banks.sh) ties the pragmas to
 * the SMS bank lists in the Makefile.
 */
#if defined(BB_SMS_BANKED) || defined(BB_SPARK_BANKED)
#define BB_BANKED __banked
#else
#define BB_BANKED
#endif

#endif
