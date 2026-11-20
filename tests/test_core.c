#include "testfw.h"
#include "tests.h"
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
    CHECK_STR(buf, "BEEF");
}

void test_core(void)
{
    test_rng();
    test_checksum_golden();
    test_fmt_hex16();
}
