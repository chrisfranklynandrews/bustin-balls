/*
 * gfx.h - SMS graphics: VRAM layout and the per-frame tile lookups. The
 * tiles themselves are generated at boot by tiles.c (banked).
 */
#ifndef BB_SMS_GFX_H
#define BB_SMS_GFX_H

#include "bb_types.h"
#include "field.h"

/*
 * VRAM tile map (448 tiles below the name table at 0x3800):
 *     0..95   font, white (SMS_autoSetUpTextRenderer); tile 0 is a blank space
 *    96..207  brick tiles: (outline * 4 + state) * 7 + part
 *   208..214  hit flash, one per part
 *   215..228  break debris: frame * 7 + part
 *   229..244  diamond (small brick with a gem): outline * 4 + state
 *   245..246  loading bar: filled, empty
 *   247..255  free
 *   256..259  ball sprites (sprites use tiles 256+)
 *   260..267  HUD ball icons, normal and selected (background tiles 256+)
 *   268..447  loading screen only: the title image (title.c); when loading
 *             ends the tile-ball dots and the grey font replace it
 *   268..283  tile balls: a white 2x2 dot at each quarter-tile position
 *             (sub = row * 4 + column), background palette 0 (tballs.c)
 *   284..299  the same dots in grey (fading hit tracers)
 *   352..447  font, grey (dimmed text)
 * Parts: large TL, TR, BL, BR; rect L, R; small. States: 3 fresh ... 0 nearly
 * destroyed (BRICK_DAMAGE_STATE). Outlines: 0 plain, 1 poisoned, 2 cash, 3 both.
 * All text is HUD/menu text and uses palette 1 (the sprite palette), so the
 * bricks keep palette 0 to themselves (design.md section 7).
 */
#define GFX_PARTS         7u
#define GFX_STATES        4u
#define GFX_OUTLINES      4u
#define GFX_DEBRIS_FRAMES 2u

#define TILE_BLANK        0u
#define TILE_BRICK_BASE   96u
#define TILE_FLASH_BASE   208u
#define TILE_DEBRIS_BASE  215u
#define TILE_DIAMOND_BASE 229u
#define TILE_BAR_ON       245u
#define TILE_BAR_OFF      246u
#define TILE_ICON_BASE    260u
#define TILE_FONT_DIM     352u
#define TILE_TBALL_W      268u
#define TILE_TBALL_G      284u
#define TILE_TITLE_BASE   268u
#define TILE_TITLE_END    448u    /* name table at 0x3800 */
#define TITLE_MAX_ROWS    13u     /* the loading screen needs 10 rows below it */
#define gfx_brick_index(part, state, outline) \
    ((uint16_t)(TILE_BRICK_BASE + (uint16_t)((outline) * GFX_STATES + (state)) * GFX_PARTS + (part)))

/* Text renderer offsets: added to each ASCII code to get the tile entry. */
#define TEXT_OFFSET_NORMAL ((signed int)(TILE_USE_SPRITE_PALETTE - 32))
#define TEXT_OFFSET_DIM    ((signed int)(TILE_USE_SPRITE_PALETTE + TILE_FONT_DIM - 32))

/* Background tile for cell (cx, cy) of a live brick. */
uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy);
/* Hit-flash tile for cell (cx, cy) of a brick. */
uint16_t gfx_flash_tile(const Brick *b, uint8_t cx, uint8_t cy);
/* Debris tile (frame 0 or 1) for cell (cx, cy) of a destroyed brick. */
uint16_t gfx_debris_tile(const Brick *b, uint8_t cx, uint8_t cy, uint8_t frame);
/* Sprite tile index (0-based within the sprite tile half) for a ball type. */
uint8_t gfx_ball_sprite(uint8_t type);
/* Name-table entry (palette 1) for a type's HUD icon, plain or selected. */
uint16_t gfx_icon_tile(uint8_t type, bool selected);
/* Profiler: set BG colour 0 (shows as a band in empty background). */
void gfx_profile_colour(uint8_t sms_colour);


#endif
