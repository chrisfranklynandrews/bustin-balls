/*
 * tiles.h - palettes, every background and sprite tile, and the loading
 * screen at boot. The brick, ball and icon tiles are drawn at build time
 * (tools/tilec.c, tile_data.c). Runs once, so it lives in a code bank
 * (Makefile SMS_BANK2_SRC); the per-frame tile lookups are in gfx.c.
 */
#ifndef BB_SMS_TILES_H
#define BB_SMS_TILES_H

#include "bb_types.h"

/* Uploads all tiles and both palettes (VRAM layout in gfx.h). Shows the
   loading screen first (title and a progress bar, with the display on) and
   leaves it up: the rest of the boot runs behind it. */
void tiles_init(void) BB_BANKED;
/* Ends the loading screen once it has been up for min_frames (at most 255;
   needs sound_init's VBlank counter), filling the bar meanwhile; then
   display off and the screen cleared, for the game's first full draw (which
   turns the display back on). */
void tiles_loading_end(uint8_t min_frames) BB_BANKED;

#endif
