/*
 * flash.c - the prestige palette flash, see flash.h (port of
 * src/sms/flash.c). SMS brightens 2-bit channels by k steps (max 3);
 * here one step is a third of the RGB565 channel range, saturating.
 */
#include <spark/palette.h>

#include "flash.h"
#include "gfx.h"

/* Spark bank 0: the flash runs only during prestige (and only while
 * flash_active), so the per-frame main loop calls it banked. */
#pragma codeseg BANK0
#pragma constseg BANK0

bool flash_on;
bool flash_active;

static uint16_t flash_buf[16];
static const uint8_t *flash_seq; /* brightness per frame; 0xFF ends */

/* brightness steps added to every channel, one entry per frame */
static const uint8_t seq_prestige[] = { 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
                                        3, 3, 2, 2, 2, 1, 1, 1, 0, 0xFFu };

/* One palette brightened by k steps per channel (k = 0..3). k == 0 is the
 * base palette itself (the last sequence step restores it), as in SMS
 * flash.c: a step brightens each 2-bit channel, capped at its maximum. */
static void bright(const uint16_t *src, uint8_t k)
{
    uint8_t i;
    uint16_t c, r, g, b;

    for (i = 0u; i < 16u; i++) {
        c = src[i];
        if (k == 0u) {
            flash_buf[i] = c;
            continue;
        }
        r = (uint16_t)((c >> 11) + (uint16_t)((uint16_t)k * 10u));
        if (r > 31u) r = 31u;
        g = (uint16_t)(((c >> 5) & 0x3Fu) + (uint16_t)((uint16_t)k * 21u));
        if (g > 63u) g = 63u;
        b = (uint16_t)((c & 0x1Fu) + (uint16_t)((uint16_t)k * 10u));
        if (b > 31u) b = 31u;
        flash_buf[i] = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

void flash_start(void) __banked
{
    if (!flash_on) return;
    flash_seq = seq_prestige;
    flash_active = true;
}

/* Banks that make up the visible game. Bank 3 is only the opaque
   menu-background black, an implementation detail of the Spark port;
   brightening it would flash the menu window itself. Bank 15 (text) is
   left alone, as on SMS, where only the two game palettes flashed. */
static const uint8_t flash_banks[] = { 0u, 1u, 2u, GFX_PAL_BANK_ICON };

void flash_frame(void) __banked
{
    uint8_t k;
    uint8_t i;

    if (!flash_on) {
        /* Turned off mid-flash: restore the base palettes at once. */
        for (i = 0u; i < (uint8_t)sizeof flash_banks; i++)
            spark_palette_load((uint8_t)(flash_banks[i] * 16u), gfx_palette(flash_banks[i]), 16u);
        flash_seq = NULL;
        flash_active = false;
        return;
    }
    if (!flash_seq) { flash_active = false; return; }
    k = *flash_seq++;
    if (k == 0xFFu) k = 0; /* done: back to the base */
    for (i = 0u; i < (uint8_t)sizeof flash_banks; i++) {
        bright(gfx_palette(flash_banks[i]), k);
        spark_palette_load((uint8_t)(flash_banks[i] * 16u), flash_buf, 16u);
    }
    if (*(flash_seq - 1) == 0xFFu) { flash_seq = NULL; flash_active = false; }
}
