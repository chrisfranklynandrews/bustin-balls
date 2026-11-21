/*
 * bignum.h - unsigned "idle game" numbers: value = m * 2^e.
 *
 * Canonical form (every function returns this, comparisons rely on it):
 *   - value < 2^32  ->  e == 0 and m is the exact integer value.
 *   - value >= 2^32 ->  e >= 1 and m is normalised (top bit set).
 * So everything below ~4.29 billion is exact; above that we keep 32
 * significant bits (~9.6 decimal digits). Max is ~4.302e19737 (BN_MAX).
 *
 * Arithmetic truncates (rounds toward zero), never wraps:
 *   - results above the range saturate to BN_MAX,
 *   - subtraction below zero gives zero.
 *
 * Cost: 32-bit maths is slow on the Z80 (see docs/design.md for measured
 * cycle counts). Use bignums for the economy (currency, prices, stage
 * scaling), not per-hit or per-frame-per-ball work. Batch where possible.
 *
 * All functions take an output pointer first; it may alias any input.
 */
#ifndef BB_BIGNUM_H
#define BB_BIGNUM_H

#include "bb_types.h"

typedef struct {
    uint32_t m;
    uint16_t e;
} BigNum;

/* Longest bn_format() output including the NUL: "9.999e19737" */
#define BN_FMT_LEN 12u

void    bn_zero(BigNum *r) BB_BANKED;
void    bn_max(BigNum *r) BB_BANKED;
void    bn_from_u32(BigNum *r, uint32_t v) BB_BANKED;
bool    bn_is_zero(const BigNum *a) BB_BANKED;
/* Saturates to 0xFFFFFFFF if the value doesn't fit. */
uint32_t bn_to_u32(const BigNum *a) BB_BANKED;

/* -1, 0 or 1 */
int8_t  bn_cmp(const BigNum *a, const BigNum *b) BB_BANKED;

void    bn_add(BigNum *r, const BigNum *a, const BigNum *b) BB_BANKED;
/* Saturating: a - b, or zero if b >= a. */
void    bn_sub(BigNum *r, const BigNum *a, const BigNum *b) BB_BANKED;
void    bn_mul(BigNum *r, const BigNum *a, const BigNum *b) BB_BANKED;
void    bn_mul_u16(BigNum *r, const BigNum *a, uint16_t k) BB_BANKED;
/* r = a * 2^k */
void    bn_shl(BigNum *r, const BigNum *a, uint16_t k) BB_BANKED;
/* r = a / 2^k (truncated) */
void    bn_shr(BigNum *r, const BigNum *a, uint16_t k) BB_BANKED;
/* r = a * q / 4096: multiply by a Q4.12 factor, e.g. growth 1.15 = 4710 */
void    bn_mul_q12(BigNum *r, const BigNum *a, uint16_t q) BB_BANKED;
/* floor(a / b), saturating to 0xFFFFFFFF (also for b == 0). Slow-ish: no per-hit use. */
uint32_t bn_div_u32(const BigNum *a, const BigNum *b) BB_BANKED;
/* r = 10^n (exact for n <= 13, otherwise truncated to 32 significant bits) */
void    bn_pow10(BigNum *r, uint16_t n) BB_BANKED;

/*
 * Scientific form for display: value ~= mant4 * 10^(exp10 - 3), where
 * mant4 is 1000..9999 (the first four significant digits, truncated).
 * Values below 1000 return mant4 = value, exp10 = 0.
 * Exact below 2^32; above that the 4th digit can be off by one only when
 * the value is within ~1e-7 of a digit boundary.
 */
void    bn_to_sci(const BigNum *a, uint16_t *mant4, uint16_t *exp10) BB_BANKED;

/*
 * Writes a NUL-terminated string into out[BN_FMT_LEN]:
 *   below 1,000,000: plain integer ("0", "999999")
 *   otherwise:       "1.234e6" ... "4.302e19737"
 */
void    bn_format(char *out, const BigNum *a) BB_BANKED;

/* Longest bn_format_hud() output including the NUL: "9.99e19737" */
#define BN_HUD_LEN 11u
/*
 * HUD format (design.md §4), NUL-terminated into out[BN_HUD_LEN]:
 *   below 10,000:  plain integer ("0", "9999")
 *   10^4..10^27:   4 significant digits + suffix K M B T q Q s S
 *                  ("12.34K", "1.234M", "999.9S"; at most 6 chars)
 *   from 10^27:    "1.23e27" (at most 8 chars up to e999)
 * Always truncates, like bn_format.
 */
void    bn_format_hud(char *out, const BigNum *a) BB_BANKED;

#endif
