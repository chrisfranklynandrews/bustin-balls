/*
 * SDCC 4.6.0 #16555, -mz80 --nmos-z80: a parameter used inside __critical
 * is read from a register that was never loaded.
 *
 *   sdcc -mz80 --nmos-z80 -S critical_nmos.c      (wrong)
 *   sdcc -mz80 --nmos-z80 --no-peep -S critical_nmos.c   (right)
 *   sdcc -mz80 -S critical_nmos.c                 (right: ld a,i version)
 *
 * sfx arrives in A. The code generator copies it to C (ld c,a) and uses C
 * after "call ___sdcc_critical_enter" (which preserves BC), but the
 * peephole optimiser treats C as dead across the call and turns
 * "ld c,a / ld l,c" into "ld l,a". prio_of[sfx] and req[c] = sfx + 1 then
 * use whatever the caller left in C.
 */
typedef unsigned char uint8_t;
static const uint8_t chan_of[4] = { 0, 3, 1, 1 };
static const uint8_t prio_of[4] = { 1, 1, 2, 3 };
volatile uint8_t req[4];

void play(uint8_t sfx)
{
    uint8_t c = chan_of[sfx];
    __critical {
        uint8_t r = req[c];
        if (r == 0u || prio_of[sfx] >= prio_of[r - 1u]) req[c] = (uint8_t)(sfx + 1u);
    }
}
