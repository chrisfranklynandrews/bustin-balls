/*
 * Core tests. Built twice: GCC on PC (`make pc-test`) and SDCC run under
 * ucsim_z80 (`make z80-test`). Golden values in the shared groups are the
 * cross-platform determinism contract: both builds must produce exactly
 * these numbers.
 */
#include "testfw.h"
#include "tests.h"

World test_world[2];
Run   test_run[3];
Meta  test_meta[2];

int main(void)
{
    /* group names are printed so a slow or stuck Z80 run shows where it is */
    tf_puts("core\n");     test_core();
    tf_puts("bignum\n");   test_bignum();
    tf_puts("sim\n");      test_sim();
    tf_puts("economy\n");  test_economy();
    tf_puts("prestige\n"); test_prestige();
    tf_puts("save\n");     test_save();
#ifdef BB_PC_TESTS
    test_bignum_fuzz_pc();
#endif
    tf_exit(tf_finish());
    return 0;
}
