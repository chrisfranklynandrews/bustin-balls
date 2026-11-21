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

/*
 * VRAM tile map (448 tiles below the name table at 0x3800):
 *     0..95   font, white (SMS_autoSetUpTextRenderer); tile 0 is a blank space
 *    96..207  brick tiles
 *   256..259  ball sprites (sprites use tiles 256+)
 *   260..267  HUD ball icons, normal and selected (background tiles 256+)
 *   352..447  font, grey (dimmed text)
 * All text is HUD/menu text and uses palette 1 (the sprite palette), so the
 * bricks keep palette 0 to themselves (design.md section 7).
 */
#define TILE_BLANK       0u
#define TILE_BRICK_BASE  96u
#define TILE_ICON_BASE   260u
#define TILE_FONT_DIM    352u
/* Text renderer offsets: added to each ASCII code to get the tile entry. */
#define TEXT_OFFSET_NORMAL ((signed int)(TILE_USE_SPRITE_PALETTE - 32))
#define TEXT_OFFSET_DIM    ((signed int)(TILE_USE_SPRITE_PALETTE + TILE_FONT_DIM - 32))

void gfx_init(void);
/* Background tile for one cell of a live brick. (cx, cy) is the cell within the brick. */
uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy);
/* Sprite tile index (0-based within the sprite tile half) for a ball type. */
uint8_t gfx_ball_sprite(uint8_t type);
/* Name-table entry (palette 1) for a type's HUD icon, plain or selected. */
uint16_t gfx_icon_tile(uint8_t type, bool selected);
/* Profiler: set BG colour 0 (shows as a band in empty background). */
void gfx_profile_colour(uint8_t sms_colour);

#endif
