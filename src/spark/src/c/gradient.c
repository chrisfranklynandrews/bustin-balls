/*
 * gradient.c - the backdrop ramp, generated at boot (ROADMAP item 2).
 *
 * The ramp is a slow dark blue-slate brightening from the top line to the
 * bottom (8-bit channels (5,8,16) -> (24,36,58) at line 239, interpolated
 * over 256 with a shift, so the maths is 16-bit multiplies only). It is
 * filled into a 16-entry stack buffer and loaded 16 lines at a time:
 * spark_gradient_load takes a low-RAM source, so this needs neither a
 * 480-byte ROM table in the nearly-full fixed bank nor a permanent RAM
 * buffer. Only the 240 visible lines are loaded and the scroll stays 0;
 * scrolling would need all 512 entries periodic (see ROADMAP.md item 2).
 *
 * Bank 2 (with the boot checks): runs once at boot, before the title hold
 * ends, so a banked call costs nothing measurable.
 */
#include <stdint.h>

#include <spark/video.h>

#include "gradient.h"

/* Spark bank 2. */
#pragma codeseg BANK2

#define GRAD_TOP_R     5u
#define GRAD_TOP_G     8u
#define GRAD_TOP_B     16u
#define GRAD_DELTA_R   21u /* over 256 lines: line 239 reaches +19 */
#define GRAD_DELTA_G   30u /*                       +28 */
#define GRAD_DELTA_B   46u /*                       +42 */
#define GRAD_SEG_LINES 16u
#define GRAD_LINES     240u
#define GRAD_SEGS      (GRAD_LINES / GRAD_SEG_LINES)

void gradient_init(void) __banked
{
    uint16_t buf[GRAD_SEG_LINES];
    uint16_t seg, i, line;

    for (seg = 0u; seg < GRAD_SEGS; seg++) {
        for (i = 0u; i < GRAD_SEG_LINES; i++) {
            uint16_t r, g, b;
            line = (uint16_t)(seg * GRAD_SEG_LINES + i);
            r = (uint16_t)(GRAD_TOP_R + ((line * GRAD_DELTA_R) >> 8));
            g = (uint16_t)(GRAD_TOP_G + ((line * GRAD_DELTA_G) >> 8));
            b = (uint16_t)(GRAD_TOP_B + ((line * GRAD_DELTA_B) >> 8));
            buf[i] = (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
        }
        spark_gradient_load((uint16_t)(seg * GRAD_SEG_LINES), buf, GRAD_SEG_LINES);
    }
    spark_gradient_scroll(0u); /* register is undefined at power-on; only 240 of 512 entries are loaded */
    spark_gradient_enable();
}
