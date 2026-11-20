/*
 * Core tests. Built twice: GCC on PC (`make pc-test`) and SDCC run under
 * ucsim_z80 (`make z80-test`). Golden values here are the cross-platform
 * determinism contract: both builds must produce exactly these numbers.
 */
#include "testfw.h"
#include "core.h"
#include "rng.h"

static void test_rng(void)
{
    Rng r;
    uint16_t first;
    uint16_t i;
    bool zero_seen = false;

    rng_seed(&r, 1);
    first = rng_next(&r);
    CHECK_EQ16(first, 0x8181);

    /* xorshift never produces 0 from a non-zero state */
    rng_seed(&r, 0);
    for (i = 0; i < 1000u; i++) {
        if (rng_next(&r) == 0u) zero_seen = true;
    }
    CHECK(!zero_seen);
}

static void test_checksum_golden(void)
{
    CHECK_EQ16(core_checksum(1, 1000), 0x3930);
    CHECK_EQ16(core_checksum(12345u, 5000u), 0xA9C0);
}

static void test_fmt_hex16(void)
{
    char buf[5];
    core_fmt_hex16(buf, 0xBEEFu);
    CHECK(buf[0] == 'B' && buf[1] == 'E' && buf[2] == 'E' && buf[3] == 'F' && buf[4] == '\0');
}

int main(void)
{
    test_rng();
    test_checksum_golden();
    test_fmt_hex16();
    tf_exit(tf_finish());
    return 0;
}
