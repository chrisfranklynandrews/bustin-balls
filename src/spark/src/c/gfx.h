/*
 * gfx.h - Spark graphics: tile layout and the per-frame field/ball drawing.
 *
 * Tile indices and palette colour indices are the SMS ones (src/sms/gfx.h):
 * the packed tile data (tile_data_packed.c, from tools/tilec.c via
 * tools/convert_spark_tiles.mjs) uses the same order, so the lookups port
 * across. Differences are only in the hardware encoding: palette banks
 * replace SMS's two palettes (bricks = bank 0, sprites = bank 1, the same
 * split as SMS palette 0/1), and colour 0 is transparent, so the black
 * gradient backdrop shows through cracks and empty cells.
 */
#ifndef BB_SPARK_GFX_H
#define BB_SPARK_GFX_H

#include <stdint.h>

#include "bb_types.h"
#include "field.h"
#include "world.h"

/* Field origin in tiles: 24x24 cells (192px) at tile (4,3) = pixel (32,24),
 * leaving the right side for the step-3 panel. */
#define GFX_FIELD_X 4u
#define GFX_FIELD_Y 3u

/* Tile layout; the pure per-cell lookups (gfx_tiles.h) are used only by
 * gfx.c in the firmware (the host test includes it directly), so other
 * callers do not carry a dead copy of them. */
#define TILE_BLANK        0u

/* Palettes (banks) and the tile byte counts must match tile_data_packed.c.
 * Bank 0 = bricks, bank 1 = ball sprites, bank 2 = dim text (ink grey),
 * bank 3 = menu background solid (ink black), bank 4 = the loading-screen
 * title image (title_data_packed.c, loaded by title.c), bank 5 = HUD and
 * menu ball-type icons (split from the sprites so they can be brighter).
 * Normal text uses bank 15 (SPARK_TEXT_BANK), loaded explicitly by
 * gfx_init. */
#define GFX_PAL_BANK_FIELD  0u
#define GFX_PAL_BANK_SPRITE 1u
#define GFX_PAL_BANK_DIM    2u
#define GFX_PAL_BANK_BG     3u
#define GFX_PAL_BANK_TITLE  4u
#define GFX_PAL_BANK_ICON   5u
#define BB_BRICK_TILES_BYTES  4768u /* tiles 96..244 */
#define BB_SPRITE_TILES_BYTES 384u  /* sprite tiles 0..11: balls, then icons */
#define BB_BALL_SPRITE_BYTES  128u  /* the 4 ball tiles (icons: step 3, layer upload) */
#define BB_TILE_DATA_BANK     2u    /* constseg BANK2 in tile_data_packed.c */
/* Layer-0 tile for the ball-type icons (uploaded from bb_sprite_tiles). */
#define TILE_ICON_BASE_SPRK   256u
/* Layer-1 solid tile (menu background), pattern filled with colour 1.
 * Its index equals the background palette bank (3), so a full-width
 * tilemap fill is one DMA transfer (tile byte == attribute byte). */
#define TILE_SOLID_SPRK       3u

/* The base colours of a palette bank (0..3, 5), for the prestige flash. */
const uint16_t *gfx_palette(uint8_t bank);

/* Shake lengths in frames. */
#define GFX_SHAKE_DIAMOND 8u  /* diamond brick break: +-2 px decay */
#define GFX_SHAKE_STAGE   12u /* stage clear / prestige run start: +-3 px decay */

void gfx_shake(uint8_t frames);
void gfx_step_shake(bool suppress);
void gfx_draw_shake(void);

/* Upload palettes, gradient backdrop, tiles and sprites; clear the full
 * 64x64 field-layer tilemap and enable it with X/Y wrap. Screen shake
 * relies on that wrap for negative offsets near 509..511. Call once at
 * boot, after the first VBlank wait. */
void gfx_init(void);

/* Background tile for cell (cx, cy) of a live brick (port of src/sms/gfx.c). */
uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy);
/* Sprite tile (0-based) for a ball type. */
uint8_t gfx_ball_sprite(uint8_t type);

/* CPU part of field drawing: a redraw sweep (1 row a frame) after a stage
 * load, otherwise up to 6 dirty bricks, with hit-flash/debris effects.
 * Composes this frame's tilemap rows in RAM; call once per frame from the
 * CPU section while the menu is closed, after the simulation. */
void gfx_prepare_dirty(World *w);

/* VBlank part: DMA the rows gfx_prepare_dirty composed. Call right after
 * spark_wait_vblank(), while the menu is closed. */
void gfx_draw_dirty(void);

/* CPU part: fill the shadow sprite table from the world's balls (and
 * hide entries that shrunk out). Call once per frame from the CPU
 * section while the menu is closed, after the simulation. */
void gfx_prepare_balls(const World *w);

/* VBlank part: DMA the shadow sprite table to the hardware. Call after
 * spark_wait_vblank(), alongside gfx_draw_dirty(). */
void gfx_draw_balls(void);

/* Ask for a full field redraw sweep (the next gfx_prepare_dirty starts it). */
void gfx_request_redraw(World *w);

/* True and cleared when a live brick was painted (hit flash) since the
 * last call. Painting is composed in the CPU section
 * (gfx_prepare_dirty); main posts SFX_HIT from there too, once a frame,
 * keeping the banked sound call out of VBlank entirely. */
bool gfx_take_hit(void);
/* True while a sweep is drawing rows (panel text shares the budget). */
bool gfx_sweep_active(void);

/* One tilemap entry on any layer (panel/menu icons). `attributes` is
 * the palette bank byte (spark_tile_attributes); the tile's bit 8 is
 * ORed into attribute bit 7 here, as the hardware requires for tiles
 * 256-511. In VBlank only. */
void gfx_set_tile(uint8_t layer, uint8_t x, uint8_t y, uint16_t tile, uint8_t attributes);

/* Menu window background on the main layer over the field (solid black
 * tiles); showing it is a DMA fill that blocks until done. Hiding needs
 * nothing: the field sweep on menu close repaints the rect. */
void gfx_menu_bg(void);

/* Hide every ball sprite (the menu covers the field). */
void gfx_hide_balls(void);

#endif
