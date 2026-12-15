/*
 * iy_clobber.c - the pattern behind bug 5 in README.md (SDCC 4.6.0 #16555).
 *
 * A loop walking a string while storing through a pointer variable.
 * In src/spark/src/c/panel.c's prow_text the string pointer lived in
 * IY and was never advanced (the destination addressing reused IY to
 * read the pointer variable), so every byte after the first became
 * the high byte of that variable.
 *
 * This cut-down copy compiles correctly; only the full panel.c shows
 * it (as with bug 4). Build: sdcc -mz80 -S iy_clobber.c
 * Workaround in the project: address the destination array directly
 * (PROW macro), as the menu's rb_* helpers do.
 */
#include <stdint.h>

static uint8_t dst[24];
static uint8_t *rowp;

static void walk(const char *s)
{
    uint8_t x = 0u;

    rowp = dst;
    while (*s && x < 12u) {
        rowp[x * 2u] = (uint8_t)*s++;
        rowp[x * 2u + 1u] = 0x0Fu;
        x = (uint8_t)(x + 1u);
    }
}

void go(void)
{
    walk("CASH");
}
