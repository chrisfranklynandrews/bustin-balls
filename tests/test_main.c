/*
 * Core tests. Built twice: GCC on PC (`make pc-test`) and SDCC run under
 * ucsim_z80 (`make z80-test`). Golden values in the shared groups are the
 * cross-platform determinism contract: both builds must produce exactly
 * these numbers.
 *
 * On Z80 the groups are split into two programs (TEST_PART 1 and 2), each
 * with the whole core: one program with every test no longer fits in 64KB
 * alongside its data. The PC build runs everything (TEST_PART 0).
 */
#include "testfw.h"
#include "tests.h"

#ifndef TEST_PART
#define TEST_PART 0
#endif

World test_world[2];
Run   test_run[3];
Meta  test_meta[2];

int main(void)
{
    /* group names are printed so a slow or stuck Z80 run shows where it is */
#if TEST_PART != 2
    tf_puts("core\n");     test_core();
    tf_puts("bignum\n");   test_bignum();
    tf_puts("sim\n");      test_sim();
#endif
#if TEST_PART != 1
    tf_puts("economy\n");  test_economy();
    tf_puts("prestige\n"); test_prestige();
    tf_puts("save\n");     test_save();
#endif
#ifdef BB_PC_TESTS
    test_bignum_fuzz_pc();
#endif
    tf_exit(tf_finish());
    return 0;
}
