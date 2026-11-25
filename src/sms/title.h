/*
 * title.h - the loading-screen image (design.md section 7 "Loading screen").
 * The picture is assets/title.png, converted by tools/imgc into
 * title_image.c/.h (make). ROM bank 3, next to its data.
 */
#ifndef BB_SMS_TITLE_H
#define BB_SMS_TITLE_H

#include "bb_types.h"
#include "title_image.h"

/* Loads the image's tiles (TILE_TITLE_BASE up), its colours into palette 1
   (entries 4-15; 0-3 stay black, white and the greys) and draws it centred
   from row y. tiles_loading_end() puts the sprite palette back. */
void title_show(uint8_t y) BB_BANKED;

#endif
