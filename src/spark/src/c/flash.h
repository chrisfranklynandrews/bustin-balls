/*
 * flash.h - the prestige palette flash (port of src/sms/flash.c): the game
 * palettes (gfx.c banks 0, 1, 2 and 5) are brightened step by step in
 * VBlank, so a flash needs no tiles or VRAM. Bank 3 (menu background black)
 * and bank 15 (text) are left alone. flash_on false (OPTIONS) turns it off.
 */
#ifndef BB_SPARK_FLASH_H
#define BB_SPARK_FLASH_H

#include "bb_types.h"

extern bool flash_on;    /* option: screen flashes */
extern bool flash_active; /* a flash is running: call flash_frame in VBlank */

/* The fade to white and back, unless the option is off (Spark bank 0). */
void flash_start(void) __banked;
/* Once per frame while flash_active, right after VBlank. */
void flash_frame(void) __banked;

#endif
