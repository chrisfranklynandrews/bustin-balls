/*
 * tiles.h - generates every background and sprite tile at boot (brick art,
 * ball sprites, panel icons, grey font). Runs once, so it lives in a code
 * bank (Makefile SMS_BANK2_SRC); the per-frame tile lookups are in gfx.c.
 */
#ifndef BB_SMS_TILES_H
#define BB_SMS_TILES_H

#include "bb_types.h"

/* Uploads all tiles and both palettes (VRAM layout in gfx.h). Shows the
   loading screen first (title and a progress bar, with the display on) and
   leaves it up: the rest of the boot runs behind it. */
void tiles_init(void) BB_BANKED;
/* Ends the loading screen: display off and the screen cleared, for the
   game's first full draw (which turns the display back on). */
void tiles_loading_end(void) BB_BANKED;

#endif
