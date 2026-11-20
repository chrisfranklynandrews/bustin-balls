/*
 * Z80 test support for the ucsim_z80 simulator.
 * ucsim's "simif" interface is enabled with `-I if=outputs[0xff]`:
 * writing 'p' then a byte prints it; writing 's' stops the simulation.
 * (Same protocol SDCC's own regression tests use.)
 */
#include "testfw.h"

__sfr __at 0xff sif;

void tf_putc(char c)
{
    sif = 'p';
    sif = (uint8_t)c;
}

void tf_exit(uint8_t failed)
{
    (void)failed; /* the Makefile checks the RESULT line instead */
    sif = 's';
    for (;;) { }
}
