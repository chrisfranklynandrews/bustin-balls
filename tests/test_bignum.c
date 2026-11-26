/*
 * BigNum golden tests - run on PC and Z80. Expected values were computed
 * independently with Python's exact integers (canonical form, truncated).
 */
#include "testfw.h"
#include "tests.h"
#include "bignum.h"
#include "rng.h"

static BigNum bn(uint32_t v)
{
    BigNum r;
    bn_from_u32(&r, v);
    return r;
}

#define CHECK_BN(x, M, E) do { CHECK_EQ32((x).m, (M)); CHECK_EQ16((x).e, (E)); } while (0)

static void test_basic(void)
{
    BigNum r;

    bn_zero(&r);
    CHECK(bn_is_zero(&r));
    r = bn(123456u);
    CHECK_EQ32(bn_to_u32(&r), 123456uL);
    bn_max(&r);
    CHECK_EQ32(bn_to_u32(&r), 0xFFFFFFFFuL);
}

static void test_add_sub(void)
{
    BigNum a, b, r;

    a = bn(1000u); b = bn(234u);
    bn_add(&r, &a, &b);
    CHECK_BN(r, 1234u, 0u);

    /* crossing 2^32 switches to normalised form */
    a = bn(4000000000uL);
    bn_add(&r, &a, &a);
    CHECK_BN(r, 0xEE6B2800uL, 1u);

    /* and coming back down is exact again */
    bn_sub(&r, &r, &a);
    CHECK_BN(r, 4000000000uL, 0u);

    /* saturating subtraction */
    a = bn(5u); b = bn(7u);
    bn_sub(&r, &a, &b);
    CHECK(bn_is_zero(&r));
    bn_sub(&r, &a, &a);
    CHECK(bn_is_zero(&r));

    /* truncation: 2^40 - 1 loses the 1 (below the 32-bit precision) */
    a = bn(1u);
    bn_shl(&b, &a, 40u);
    CHECK_BN(b, 0x80000000uL, 9u);
    bn_sub(&r, &b, &a);
    CHECK_BN(r, 0x80000000uL, 9u);

    /* aliasing: r = r + r */
    r = bn(21u);
    bn_add(&r, &r, &r);
    CHECK_BN(r, 42u, 0u);

    /* saturation at the top of the range */
    bn_max(&a);
    bn_add(&r, &a, &a);
    CHECK_BN(r, 0xFFFFFFFFuL, 0xFFFFu);
}

static void test_cmp(void)
{
    BigNum a = bn(0xFFFFFFFFuL), b, one = bn(1u);

    bn_shl(&b, &one, 32u); /* 2^32 */
    CHECK(bn_cmp(&a, &b) < 0);
    CHECK(bn_cmp(&b, &a) > 0);
    CHECK(bn_cmp(&a, &a) == 0);
    CHECK(bn_cmp(&one, &a) < 0);
}

static void test_mul(void)
{
    BigNum a, b, r;

    a = bn(65536uL);
    bn_mul(&r, &a, &a);
    CHECK_BN(r, 0x80000000uL, 1u);

    a = bn(0xFFFFFFFFuL);
    bn_mul(&r, &a, &a);
    CHECK_BN(r, 0xFFFFFFFEuL, 32u);

    a = bn(3000000000uL);
    bn_mul(&r, &a, &a);
    CHECK_BN(r, 0xF9CCD8A1uL, 31u);

    a = bn(12345u);
    bn_mul_u16(&r, &a, 65535u);
    CHECK_BN(r, 0x3038CFC7uL, 0u);

    a = bn(123456789uL); b = bn(1000u);
    bn_mul(&r, &a, &b);
    CHECK_BN(r, 0xE5F4C8D0uL, 5u);

    a = bn(0u);
    bn_mul(&r, &a, &b);
    CHECK(bn_is_zero(&r));

    bn_max(&a);
    bn_mul(&r, &a, &a);
    CHECK_BN(r, 0xFFFFFFFFuL, 0xFFFFu);
}

static void test_shr_q12(void)
{
    BigNum a, r, one = bn(1u);

    bn_shl(&a, &one, 40u);
    bn_shr(&r, &a, 8u);                       /* 2^32: normalised */
    CHECK_BN(r, 0x80000000uL, 1u);
    bn_shr(&r, &a, 9u);                       /* 2^31: back to exact */
    CHECK_BN(r, 0x80000000uL, 0u);
    bn_shr(&r, &a, 50u);                      /* below 1 truncates to 0 */
    CHECK(bn_is_zero(&r));
    a = bn(0x12345uL);
    bn_shr(&r, &a, 4u);
    CHECK_BN(r, 0x1234u, 0u);

    a = bn(1000u);
    bn_mul_q12(&r, &a, 4710u);                /* x1.15 (Q4.12) = 1149.9 -> 1149 */
    CHECK_BN(r, 1149u, 0u);
}

static void test_pow10(void)
{
    BigNum r;

    bn_pow10(&r, 0u);
    CHECK_BN(r, 1u, 0u);
    bn_pow10(&r, 9u);
    CHECK_BN(r, 1000000000uL, 0u);
    bn_pow10(&r, 13u);
    CHECK_BN(r, 0x9184E72AuL, 12u);
}

static void test_format(void)
{
    BigNum a, b;
    char s[BN_FMT_LEN];

    a = bn(0u);            bn_format(s, &a); CHECK_STR(s, "0");
    a = bn(999999uL);      bn_format(s, &a); CHECK_STR(s, "999999");
    a = bn(1000000uL);     bn_format(s, &a); CHECK_STR(s, "1.000e6");
    a = bn(1234567uL);     bn_format(s, &a); CHECK_STR(s, "1.234e6");
    a = bn(0xFFFFFFFFuL);  bn_format(s, &a); CHECK_STR(s, "4.294e9");
    a = bn(4000000000uL);
    bn_add(&b, &a, &a);    bn_format(s, &b); CHECK_STR(s, "8.000e9");
    bn_pow10(&a, 13u);     bn_format(s, &a); CHECK_STR(s, "1.000e13");
    /* 10^100 isn't representable; bn_pow10 truncates, so the stored value is
       just below 10^100 and truthfully displays as 9.999e99 */
    bn_pow10(&a, 100u);    bn_format(s, &a); CHECK_STR(s, "9.999e99");
    bn_pow10(&a, 19000u);  bn_format(s, &a); CHECK_STR(s, "1.000e19000");
    bn_max(&a);            bn_format(s, &a); CHECK_STR(s, "4.302e19737");
}

static void test_format_hud(void)
{
    BigNum a, b;
    char s[BN_HUD_LEN];

    a = bn(0u);            bn_format_hud(s, &a); CHECK_STR(s, "0");
    a = bn(9999u);         bn_format_hud(s, &a); CHECK_STR(s, "9999");
    a = bn(10000u);        bn_format_hud(s, &a); CHECK_STR(s, "10.00K");
    a = bn(12345u);        bn_format_hud(s, &a); CHECK_STR(s, "12.34K");
    a = bn(999999uL);      bn_format_hud(s, &a); CHECK_STR(s, "999.9K");
    a = bn(1000000uL);     bn_format_hud(s, &a); CHECK_STR(s, "1.000M");
    a = bn(1234567uL);     bn_format_hud(s, &a); CHECK_STR(s, "1.234M");
    a = bn(0xFFFFFFFFuL);  bn_format_hud(s, &a); CHECK_STR(s, "4.294B");
    a = bn(4000000000uL);
    bn_add(&b, &a, &a);    bn_format_hud(s, &b); CHECK_STR(s, "8.000B");
    bn_pow10(&a, 13u);     bn_format_hud(s, &a); CHECK_STR(s, "10.00T");
    /* bn_pow10 truncates above 10^13, so some powers display just below */
    bn_pow10(&a, 16u);     bn_format_hud(s, &a); CHECK_STR(s, "9.999q");
    bn_pow10(&a, 20u);     bn_format_hud(s, &a); CHECK_STR(s, "99.99Q");
    bn_pow10(&a, 21u);     bn_format_hud(s, &a); CHECK_STR(s, "1.000s");
    bn_pow10(&a, 26u);     bn_format_hud(s, &a); CHECK_STR(s, "100.0S");
    bn_pow10(&a, 27u);     bn_format_hud(s, &a); CHECK_STR(s, "999.9S");
    bn_pow10(&a, 29u);     bn_format_hud(s, &a); CHECK_STR(s, "1.00e29");
    bn_pow10(&a, 100u);    bn_format_hud(s, &a); CHECK_STR(s, "9.99e99");
    bn_max(&a);            bn_format_hud(s, &a); CHECK_STR(s, "4.30e19737");
}

/*
 * Cross-platform check: thousands of pseudo-random operations folded into
 * one checksum. The golden value comes from the PC build; the Z80 build
 * must reproduce it exactly. This catches compiler bugs and integer-width
 * mistakes in code paths the hand-written tests above don't reach.
 */
static uint16_t ck;

static void ck_u16(uint16_t v)
{
    ck = (uint16_t)((uint16_t)(ck << 1) | (uint16_t)(ck >> 15));
    ck ^= v;
}

static void ck_bn(const BigNum *a)
{
    char s[BN_FMT_LEN];
    uint8_t i;

    ck_u16((uint16_t)a->m);
    ck_u16((uint16_t)(a->m >> 16));
    ck_u16(a->e);
    bn_format(s, a);
    for (i = 0; s[i]; i++) ck_u16((uint8_t)s[i]);
}

static void rand_bn(BigNum *r, Rng *g)
{
    uint32_t m = ((uint32_t)rng_next(g) << 16) | rng_next(g);
    uint16_t sel = rng_next(g);

    m >>= sel & 31u;                    /* random magnitude */
    bn_from_u32(r, m);
    bn_shl(r, r, (uint16_t)((sel >> 5) % 80u));  /* half exact, half large */
}

static void test_crosscheck(void)
{
    Rng g;
    BigNum a, b, r;
    uint16_t i;

    ck = 0;
    rng_seed(&g, 2024u);
    /* 400 rounds keeps the Z80 run to a few seconds; the PC fuzz test goes deeper */
    for (i = 0; i < 400u; i++) {
        rand_bn(&a, &g);
        rand_bn(&b, &g);
        bn_add(&r, &a, &b);                  ck_bn(&r);
        bn_sub(&r, &a, &b);                  ck_bn(&r);
        bn_mul(&r, &a, &b);                  ck_bn(&r);
        bn_mul_u16(&r, &a, rng_next(&g));    ck_bn(&r);
        bn_shl(&r, &a, (uint16_t)(rng_next(&g) & 63u)); ck_bn(&r);
        bn_pow10(&r, (uint16_t)(rng_next(&g) % 300u));  ck_bn(&r);
        ck_u16((uint16_t)(uint8_t)bn_cmp(&a, &b));
    }
    CHECK_EQ16(ck, 0x75C5);
}

/* Same for the display path: bn_format_hud, bn_to_sci and bn_div_u32 (Z80
   assembly since Phase 10; the golden came from the C code before it). */
static void test_crosscheck_fmt(void)
{
    Rng g;
    BigNum a, b;
    char s[BN_HUD_LEN];
    uint16_t i, mant, exp10;
    uint32_t q;
    uint8_t j;

    ck = 0;
    rng_seed(&g, 77u);
    for (i = 0; i < 400u; i++) {
        rand_bn(&a, &g);
        rand_bn(&b, &g);
        bn_format_hud(s, &a);
        for (j = 0; s[j]; j++) ck_u16((uint8_t)s[j]);
        bn_to_sci(&b, &mant, &exp10);
        ck_u16(mant);
        ck_u16(exp10);
        q = bn_div_u32(&a, &b);
        ck_u16((uint16_t)q);
        ck_u16((uint16_t)(q >> 16));
    }
    CHECK_EQ16(ck, 0xAB9C);
}

void test_bignum(void)
{
    test_crosscheck();
    test_crosscheck_fmt();
    test_basic();
    test_add_sub();
    test_cmp();
    test_mul();
    test_shr_q12();
    test_pow10();
    test_format();
    test_format_hud();
}
