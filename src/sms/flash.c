/*
 * flash.c - the prestige palette flash, see flash.h.
 * Runs only for a few frames at a time, so it lives in a code bank
 * (Makefile SMS_BANK2_SRC); main.c checks flash_active before calling in.
 */
#include "SMSlib.h"
#include "flash.h"

bool flash_on = true;
bool flash_active;
static uint8_t base_pal[32];                /* BG then sprite palette */
static uint8_t flash_buf[16];
static const uint8_t *flash_seq;            /* brightness per frame; 0xFF ends */

/* brightness steps added to every channel, one entry per frame */
static const uint8_t seq_prestige[] = { 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
                                        3, 3, 2, 2, 2, 1, 1, 1, 0, 0xFFu };

void flash_set_palettes(const uint8_t *bg, const uint8_t *spr) BB_BANKED
{
    uint8_t i;
    for (i = 0; i < 16u; i++) { base_pal[i] = bg[i]; base_pal[16u + i] = spr[i]; }
    SMS_loadBGPalette(base_pal);
    SMS_loadSpritePalette(&base_pal[16]);
}

/* One palette brightened by k steps per channel (SMS colour: --bbggrr). */
static void bright(const uint8_t *src, uint8_t k)
{
    uint8_t i, c, out, ch, shift;

    for (i = 0; i < 16u; i++) {
        c = src[i];
        out = 0;
        for (shift = 0; shift < 6u; shift = (uint8_t)(shift + 2u)) {
            ch = (uint8_t)(((c >> shift) & 3u) + k);
            out |= (uint8_t)((ch > 3u ? 3u : ch) << shift);
        }
        flash_buf[i] = out;
    }
}

void flash_start(void) BB_BANKED
{
    if (!flash_on) return;
    flash_seq = seq_prestige;
    flash_active = true;
}

void flash_frame(void) BB_BANKED
{
    uint8_t k;

    if (!flash_seq) { flash_active = false; return; }
    k = *flash_seq++;
    if (k == 0xFFu) k = 0;                  /* done: back to the base */
    bright(base_pal, k);
    SMS_loadBGPalette(flash_buf);
    bright(&base_pal[16], k);
    SMS_loadSpritePalette(flash_buf);
    if (*(flash_seq - 1) == 0xFFu) { flash_seq = NULL; flash_active = false; }
}

