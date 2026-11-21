/*
 * gfx.h - SMS graphics for Phase 2: palettes, generated brick tiles, ball sprites.
 * Placeholder art; Phase 7 replaces it.
 */
#ifndef BB_SMS_GFX_H
#define BB_SMS_GFX_H

#include "bb_types.h"
#include "field.h"

/* BG palette entries */
#define PAL_BLACK 0u
#define PAL_WHITE 1u

/* Tiles 0..95 are the font (SMS_autoSetUpTextRenderer); tile 0 is a blank space. */
#define TILE_BLANK       0u
#define TILE_BRICK_BASE  96u

void gfx_init(void);
/* Background tile for one cell of a live brick. (cx, cy) is the cell within the brick. */
uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy);
/* Sprite tile index (0-based within the sprite tile half) for a ball type. */
uint8_t gfx_ball_sprite(uint8_t type);
/* Profiler: set BG colour 0 (shows as a band in empty background). */
void gfx_profile_colour(uint8_t sms_colour);

#endif
