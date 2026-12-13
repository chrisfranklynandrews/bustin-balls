/*
 * flash.c - the prestige palette flash, see flash.h (port of
 * src/sms/flash.c). SMS brightens 2-bit channels by k steps (max 3);
 * here one step is a third of the RGB565 channel range, saturating.
 */
#include <spark/palette.h>

#include "flash.h"
#include "gfx.h"

bool flash_on = true;
bool flash_active;

static uint16_t flash_buf[16];
static const uint8_t *flash_seq; /* brightness per frame; 0xFF ends */

/* brightness steps added to every channel, one entry per frame */
static const uint8_t seq_prestige[] = { 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
                                        3, 3, 2, 2, 2, 1, 1, 1, 0, 0xFFu };

/* One palette brightened by k steps per channel (k = 0..3). */
static void bright(const uint16_t *src, uint8_t k)
{
    uint8_t i;
    uint16_t c, v;

    for (i = 0u; i < 16u; i++) {
        c = src[i];
        v = (uint16_t)(c & 0xF800u);
        if (k) {
            uint16_t r = (uint16_t)((c >> 11) + (uint16_t)((uint16_t)k * 10u));
            if (r > 31u) r = 31u;
            v = (uint16_t)((r << 11) | (v & 0x07E0u));
            {
                uint16_t g = (uint16_t)(((c >> 5) & 0x3Fu) + (uint16_t)((uint16_t)k * 21u));
                if (g > 63u) g = 63u;
                v = (uint16_t)(v | (uint16_t)(g << 5));
            }
            {
                uint16_t b = (uint16_t)((c & 0x1Fu) + (uint16_t)((uint16_t)k * 10u));
                if (b > 31u) b = 31u;
                v = (uint16_t)(v | b);
            }
        }
        flash_buf[i] = v;
    }
}

void flash_start(void)
{
    if (!flash_on) return;
    flash_seq = seq_prestige;
    flash_active = true;
}

void flash_frame(void)
{
    uint8_t k;
    uint8_t bank;

    if (!flash_seq) { flash_active = false; return; }
    k = *flash_seq++;
    if (k == 0xFFu) k = 0; /* done: back to the base */
    for (bank = 0u; bank < 4u; bank++) {
        bright(gfx_palette(bank), k);
        spark_palette_load((uint8_t)(bank * 16u), flash_buf, 16u);
    }
    if (*(flash_seq - 1) == 0xFFu) { flash_seq = NULL; flash_active = false; }
}
