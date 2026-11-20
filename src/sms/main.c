/*
 * Master System front-end. Phase 0: boot, run the shared core, show the result.
 * The checksum shown must match `make pc-sim` with the same seed/steps.
 */
#include "SMSlib.h"
#include "core.h"

void main(void)
{
    char hex[5];

    SMS_VRAMmemsetW(0, 0x0000, 16384);
    SMS_autoSetUpTextRenderer();

    SMS_printatXY(10, 8, "GTA6");
    SMS_printatXY(7, 10, "Sega Master System");

    core_fmt_hex16(hex, core_checksum(1, 1000));
    SMS_printatXY(5, 13, "core checksum: 0x");
    SMS_print(hex);
    SMS_printatXY(5, 14, "(seed 1, 1000 steps)");

    for (;;) {
        SMS_waitForVBlank();
    }
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(0, 1, "Chris Franklyn", "Ball Breaker", "Incremental brick breaker");
