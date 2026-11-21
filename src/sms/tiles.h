/*
 * tiles.h - generates every background and sprite tile at boot (brick art,
 * ball sprites, panel icons, grey font). Runs once, so it lives in a code
 * bank (Makefile SMS_BANK2_SRC); the per-frame tile lookups are in gfx.c.
 */
#ifndef BB_SMS_TILES_H
#define BB_SMS_TILES_H

#include "bb_types.h"

/* Uploads all tiles and both palettes (VRAM layout in gfx.h). */
void tiles_init(void) BB_BANKED;

#endif
