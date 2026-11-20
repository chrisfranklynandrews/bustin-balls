/*
 * PC-only BigNum fuzz test against exact 128-bit integer arithmetic.
 * Checks the invariants the shared golden tests can't cover exhaustively:
 *   - results are canonical,
 *   - truncation never overestimates and errs by at most a few units in the
 *     last place,
 *   - comparison agrees with exact comparison,
 *   - display digits are the exact truncated leading digits.
 */
#include <stdio.h>
#include "testfw.h"
#include "tests.h"
#include "bignum.h"

__extension__ typedef unsigned __int128 u128;

static uint64_t fz_state = 0x9E3779B97F4A7C15uLL;

static uint64_t fz_next(void)
{
    /* xorshift64* */
    fz_state ^= fz_state >> 12;
    fz_state ^= fz_state << 25;
    fz_state ^= fz_state >> 27;
    return fz_state * 0x2545F4914F6CDD1DuLL;
}

/* Random value with a random bit length, so small and large values both get covered. */
static uint64_t fz_value(void)
{
    uint32_t bits = (uint32_t)(fz_next() % 64u) + 1u;
    uint64_t v = fz_next();
    return bits >= 64u ? v : (v & ((1uLL << bits) - 1u));
}

static void bn_from_u64(BigNum *r, uint64_t v)
{
    BigNum hi, lo;
    bn_from_u32(&hi, (uint32_t)(v >> 32));
    bn_shl(&hi, &hi, 32u);
    bn_from_u32(&lo, (uint32_t)v);
    bn_add(r, &hi, &lo);
}

static u128 to_u128(const BigNum *a)
{
    return (u128)a->m << a->e; /* fuzz values stay well below 2^128 */
}

static bool canonical(const BigNum *a)
{
    return a->e == 0u || (a->m & 0x80000000uL) != 0u;
}

/* exact - got must be in [0, max_ulps * 2^e] */
static bool close_below(const BigNum *got, u128 exact, uint32_t max_ulps)
{
    u128 g = to_u128(got);
    return g <= exact && exact - g <= ((u128)max_ulps << got->e);
}

static uint16_t ref_digits(u128 v, uint16_t *exp10)
{
    char s[48];
    int n = 0, i;
    uint16_t mant = 0;
    do { s[n++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
    for (i = 0; i < 4 && i < n; i++) mant = (uint16_t)(mant * 10u + (uint16_t)(s[n - 1 - i] - '0'));
    *exp10 = (uint16_t)(n - 1);
    return mant;
}

static uint32_t fails;

static void report(const char *what, uint64_t a, uint64_t b)
{
    if (fails++ < 10u) {
        printf("FAIL fuzz %s: a=%llu b=%llu\n", what, (unsigned long long)a, (unsigned long long)b);
    }
}

void test_bignum_fuzz_pc(void)
{
    uint32_t i;
    const uint32_t N = 200000u;

    fails = 0;
    for (i = 0; i < N; i++) {
        uint64_t a = fz_value(), b = fz_value();
        BigNum A, B, R;
        u128 exact;
        int8_t c;

        bn_from_u64(&A, a);
        bn_from_u64(&B, b);
        if (!canonical(&A) || !close_below(&A, a, 1u)) report("from_u64", a, b);

        /* add: two truncations (operand alignment, result) -> <= 2 ulp */
        bn_add(&R, &A, &B);
        exact = (u128)to_u128(&A) + to_u128(&B);
        if (!canonical(&R) || !close_below(&R, exact, 2u)) report("add", a, b);

        /* sub: aligning b truncates it, so the result may be high by < 1 ulp of a */
        bn_sub(&R, &A, &B);
        {
            u128 ea = to_u128(&A), eb = to_u128(&B);
            u128 g = to_u128(&R);
            if (ea <= eb) {
                if (!bn_is_zero(&R)) report("sub-sat", a, b);
            } else if (!canonical(&R) || g < ea - eb || g - (ea - eb) > ((u128)1 << A.e)) {
                report("sub", a, b);
            }
        }

        /* mul: exact 64-bit product, one truncation -> < 1 ulp */
        bn_mul(&R, &A, &B);
        exact = to_u128(&A) * to_u128(&B);
        if (A.e + B.e < 64u && (!canonical(&R) || !close_below(&R, exact, 1u))) report("mul", a, b);

        /* cmp agrees with exact comparison of the stored values */
        c = bn_cmp(&A, &B);
        {
            u128 ea = to_u128(&A), eb = to_u128(&B);
            int8_t want = ea < eb ? -1 : (ea > eb ? 1 : 0);
            if (c != want) report("cmp", a, b);
        }

        /* display digits == exact truncated leading digits (values here are < 2^128) */
        if (to_u128(&A) >= 1000u) {
            uint16_t m, e, rm, re;
            bn_to_sci(&A, &m, &e);
            rm = ref_digits(to_u128(&A), &re);
            if (m != rm || e != re) report("to_sci", a, b);
        }
        if (exact >= 1000u && A.e + B.e < 64u) {
            uint16_t m, e, rm, re;
            bn_to_sci(&R, &m, &e);
            rm = ref_digits(to_u128(&R), &re);
            if (m != rm || e != re) report("to_sci(mul)", a, b);
        }
    }
    printf("bignum fuzz: %u iterations, %u failures\n", (unsigned)N, (unsigned)fails);
    CHECK(fails == 0u);
}
