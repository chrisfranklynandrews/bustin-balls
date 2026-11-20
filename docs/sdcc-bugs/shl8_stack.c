/*
 * SDCC z80 miscompile: `lo <<= 8` on a uint32_t parameter that lives on the
 * stack. Generated code (lo at 8..11(ix)):
 *     ld a,10(ix) / ld 11(ix),a     byte3 = byte2   ok
 *     ld a,9(ix)  / ld 10(ix),a     byte2 = byte1   ok
 *     ld 9(ix),#0x00                byte1 = 0       WRONG: should be byte0
 *     ld 8(ix),#0x00                byte0 = 0       ok
 *
 * Seen with: SDCC 4.5.24 #16497 (MINGW64), -mz80, default options.
 * Expected output:  01234500 0000000A
 * Actual output:    01230000 0000000A
 * Build/run:  sdcc -mz80 shl8_stack.c && ucsim_z80 -I if=outputs[0xff] -G shl8_stack.ihx
 */
#include <stdint.h>

__sfr __at 0xff sif;
static void put(char c) { sif = 'p'; sif = (uint8_t)c; }
static void hex32(uint32_t v) { int8_t i; for (i = 28; i >= 0; i -= 4) put("0123456789ABCDEF"[(v >> i) & 15]); put(' '); }

typedef struct { uint32_t m; uint16_t e; } BigNum;

static void norm(BigNum *r, uint32_t hi, uint32_t lo, uint32_t e)
{
    if (hi == 0u) {
        if (lo == 0u) { r->m = 0; r->e = 0; return; }
        while (e >= 8u && lo < 0x01000000uL) {
            lo <<= 8;
            e -= 8u;
        }
    }
    r->m = lo;
    r->e = (uint16_t)e;
}

int main(void)
{
    BigNum r;
    norm(&r, 0u, 0x12345uL, 18u);
    hex32(r.m);
    hex32(r.e);
    put('\n');
    sif = 's';
    return 0;
}
