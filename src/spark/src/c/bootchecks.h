/*
 * bootchecks.h - the step-1 boot self-checks (see main.c), moved to bank 2:
 * they run once at boot and are a third of the front-end's code, so they
 * should not sit in the fixed bank.
 */
#ifndef BB_SPARK_BOOTCHECKS_H
#define BB_SPARK_BOOTCHECKS_H

#include "bb_types.h"

/* Results published for headless checks (.noi); defined in main.c. */
extern uint32_t g_bb_mul_test; /* bb_mullong(0x12345678, 0x9ABCDEF0) == 0x242D2080 */
extern uint32_t g_bb_div_test; /* _divulong(0x12345678, 0x2B)       == 0x006C6144 */
extern uint8_t  g_bb_mul_failures;
extern uint8_t  g_bb_div_failures;
extern uint16_t g_bb_check_rng_1;
extern uint16_t g_bb_check_rng_2;
extern uint16_t g_bb_world_checksum;
extern uint16_t g_bb_econ_checksum;
extern uint16_t g_bb_save_seq;
extern uint8_t  g_bb_world_golden_ok;
extern uint8_t  g_bb_econ_golden_ok;
extern uint8_t  g_bb_save_valid;
extern uint8_t  g_bb_save_unpack_ok;
extern uint8_t  g_bb_save_econ_match;
extern uint8_t  g_bb_save_meta_match;
extern uint8_t  g_bb_done; /* 1 only when every boot check above passed */

void boot_checks(void) __banked;

#endif
