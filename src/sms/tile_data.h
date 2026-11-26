/*
 * tile_data.h - the game's tiles, drawn at build time by tools/tilec.c into
 * tile_data.c (ROM bank 3; design.md section 7 "Loading screen").
 */
#ifndef BB_SMS_TILE_DATA_H
#define BB_SMS_TILE_DATA_H

#include "bb_types.h"

/* Uploads the brick, flash, debris and diamond tiles (96..244) and the ball
   sprites and HUD icons (256..267). Safe with the display on. */
void tile_data_load(void) BB_BANKED;

#endif
