/*
 * Core tests. Built twice: GCC on PC (`make pc-test`) and SDCC run under
 * ucsim_z80 (`make z80-test`). Golden values in the shared groups are the
 * cross-platform determinism contract: both builds must produce exactly
 * these numbers.
 */
#include "testfw.h"
#include "tests.h"

int main(void)
{
    test_core();
    test_bignum();
    test_sim();
    test_economy();
#ifdef BB_PC_TESTS
    test_bignum_fuzz_pc();
#endif
    tf_exit(tf_finish());
    return 0;
}
