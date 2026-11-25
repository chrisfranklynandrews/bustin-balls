/*
 * title.c - the loading-screen image, see title.h.
 */
#include "SMSlib.h"
#include "title.h"
#include "gfx.h"

/* The image must leave room below it for the loading screen's text and bar
   (tiles.c). imgc checks that its tiles fit TILE_TITLE_BASE..END (the
   Makefile passes the numbers). */
typedef char title_rows_fit[(title_image_H <= TITLE_MAX_ROWS) ? 1 : -1];

void title_show(uint8_t y) BB_BANKED
{
    if (title_image_tiles_size)
        SMS_loadTiles(title_image_tiles, TILE_TITLE_BASE, title_image_tiles_size);
    SMS_loadTileMapArea((32u - title_image_W) / 2u, y, title_image_map, title_image_W, title_image_H);
    SMS_loadSpritePalette(title_image_palette);
}
