"""Generate the 10^(2^k) table used by src/core/bignum.c.

Canonical BigNum form: value < 2^32 -> (value, 0); otherwise the mantissa
is truncated to 32 bits with the top bit set and value ~= m * 2^e.
Run: python tools/gen_pow10.py
"""

for k in range(15):
    v = 10 ** (2 ** k)
    if v < 2 ** 32:
        m, e = v, 0
    else:
        e = v.bit_length() - 32
        m = v >> e
    print(f"    {{ 0x{m:08X}uL, {e}u }}, /* 10^{2 ** k} */")
