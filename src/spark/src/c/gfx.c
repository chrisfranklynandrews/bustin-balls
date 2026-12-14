/*
 * gfx.c - Spark field and ball rendering (step 2). Ports of the SMS drawing
 * logic in src/sms/main.c (paint/dirty sweep/fx) and src/sms/gfx.c (tile
 * lookups), retargeted to Spark's packed tiles, palette banks and Flow DMA.
 * Differences that matter here:
 *
 *  - VRAM writes land only in VBlank, so the caller runs this right after
 *    spark_wait_vblank(), before the simulation (drawing is one frame
 *    behind the sim, as on SMS where the SAT copy precedes simulate()).
 *  - Colour 0 is transparent: cracks and empty cells show the black
 *    gradient backdrop, which stands in for SMS palette colour 0.
 *  - No 8-sprites-per-line limit to rotate around (32 a line, pool <= 12
 *    for now), so balls are not rotated through the table.
 */
#include <stdint.h>

#include <spark/frame.h>
#include <spark/mmio.h>
#include <spark/palette.h>
#include <spark/text.h>
#include <spark/video.h>

#include "gfx.h"
#include "gfx_tiles.h"

extern const uint8_t bb_brick_tiles[BB_BRICK_TILES_BYTES];
extern const uint8_t bb_sprite_tiles[BB_SPRITE_TILES_BYTES];

/* SMS colours are 2 bits a channel (tiles.c RGB(r,g,b)); expand to RGB565
 * by bit replication, so 3 reaches full scale (white = 0xFFFF). */
#define SPK_RGB(r, g, b) \
    ((uint16_t)(((uint16_t)(((uint16_t)(r) << 3) | ((uint16_t)(r) << 1) | ((uint16_t)(r) >> 1)) << 11) | \
                ((uint16_t)((((uint16_t)(g) << 4) | ((uint16_t)(g) << 2) | (uint16_t)(g)) << 5)) | \
                ((uint16_t)(((uint16_t)(b) << 3) | ((uint16_t)(b) << 1) | ((uint16_t)(b) >> 1)))))

/* Bank 0: the SMS background palette (bricks), same indices as tiles.c. */
static const uint16_t s_field_pal[16] = {
    SPK_RGB(0,0,0), SPK_RGB(3,3,3),
    SPK_RGB(3,1,1), SPK_RGB(2,0,0), SPK_RGB(1,0,0),
    SPK_RGB(1,2,3), SPK_RGB(0,1,2), SPK_RGB(0,0,1),
    SPK_RGB(2,2,2), SPK_RGB(1,1,1),
    SPK_RGB(0,3,0), SPK_RGB(3,2,0), SPK_RGB(0,3,3),
    SPK_RGB(0,0,0), SPK_RGB(0,0,0), SPK_RGB(0,0,0),
};

/* Bank 1: the SMS sprite palette (balls, later the HUD text). */
static const uint16_t s_sprite_pal[16] = {
    SPK_RGB(0,0,0), SPK_RGB(3,3,3), SPK_RGB(2,2,2), SPK_RGB(1,1,1),
    SPK_RGB(0,0,0), SPK_RGB(0,3,0), SPK_RGB(3,3,0), SPK_RGB(3,0,3),
    0, 0, 0, 0, 0, 0, 0, 0,
};

/* Bank 2: dim text (SMS grey font: palette colour 2). Entry 1 is the ink;
 * every other entry is black (unused). */
static const uint16_t s_dim_pal[16] = {
    SPK_RGB(0,0,0), SPK_RGB(2,2,2),
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/* Bank 3: menu background solid. Entry 1 (the solid tile's colour) is
 * opaque black; entry 0 would be transparent and is never used. */
static const uint16_t s_bg_pal[16] = { 0u };

const uint16_t *gfx_palette(uint8_t bank)
{
    switch (bank) {
    case 1u: return s_sprite_pal;
    case 2u: return s_dim_pal;
    case 3u: return s_bg_pal;
    default: return s_field_pal;
    }
}

/* Backdrop: solid black on every line (shows through colour-0 pixels). */
static const uint16_t s_black[256] = { 0u };

#define SPARK_MAIN_LAYER SPARK_LAYER_MAIN

/* Boot progress for headless checks (which gfx_init step is running). */
uint8_t g_bb_init_phase;

/* Field-draw state (defined here so gfx_init can establish it; bb_zero_data
 * zeroes _DATA but these are assigned explicitly at the end of gfx_init,
 * as SMS's sweep_row = GRID_H initial state). */
static uint8_t s_nfx;
static uint8_t s_sweep_row;

void gfx_init(void)
{
    g_bb_init_phase = 1u;
    spark_wait_vblank();
    g_bb_init_phase = 2u;
    spark_palette_load((uint8_t)(GFX_PAL_BANK_FIELD * 16u), s_field_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_SPRITE * 16u), s_sprite_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_DIM * 16u), s_dim_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_BG * 16u), s_bg_pal, 16u);
    g_bb_init_phase = 3u;
    spark_gradient_load(0u, s_black, 240u);
    spark_gradient_scroll(0u); /* register is undefined at power-on; only 240 of 512 entries are loaded */
    spark_gradient_enable();

    /* Tile 0 (blank) is made explicit: VRAM power-on contents are unknown. */
    g_bb_init_phase = 4u;
    spark_vram_fill(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_BLANK), 0u, 32u);
    spark_vram_copy(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_BRICK_BASE),
                    bb_brick_tiles, BB_TILE_DATA_BANK, BB_BRICK_TILES_BYTES);
    g_bb_init_phase = 5u;
    /* Ball sprites only (tiles 0..3): the HUD icons in bb_sprite_tiles are
     * BACKGROUND tiles on SMS (src/sms/gfx.c gfx_icon_tile), and Spark
     * layer patterns are separate from sprite patterns - step 3 uploads
     * the icon range to the main layer when the panel lands. */
    spark_vram_copy(SPARK_VRAM_SPRITE_TILE(0u),
                    bb_sprite_tiles, BB_TILE_DATA_BANK, BB_BALL_SPRITE_BYTES);

    /* HUD icons (bb_sprite_tiles tiles 4..11) as foreground-layer patterns
     * at tiles 256..263, and the solid menu-background tile on the main
     * layer (every byte 0x11: colour 1, opaque black via bank 3). */
    g_bb_init_phase = 6u;
    spark_vram_copy(SPARK_VRAM_TILE(SPARK_LAYER_FOREGROUND, TILE_ICON_BASE_SPRK),
                    bb_sprite_tiles + BB_BALL_SPRITE_BYTES, BB_TILE_DATA_BANK, 256u);
    spark_vram_fill(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_SOLID_SPRK), 0x11u, 32u);
    spark_tilemap_fill(SPARK_MAIN_LAYER, 0u, 0u, 40u, 30u,
                       TILE_BLANK, spark_tile_attributes(GFX_PAL_BANK_FIELD, 0u));
    /* Foreground tilemap to spaces (the boot font's blank glyph, tile 32):
     * its VRAM contents at power-on are the font patterns, but the map
     * itself is undefined. Text overwrites cells as needed. */
    spark_tilemap_fill(SPARK_LAYER_FOREGROUND, 0u, 0u, 40u, 30u,
                       32u, SPARK_TEXT_ATTRIBUTES);
    g_bb_init_phase = 7u;
    spark_sprites_hide(0u, SPARK_SPRITE_COUNT);
    g_bb_init_phase = 8u;

    spark_layer_scroll(SPARK_MAIN_LAYER, 0u, 0u);
    spark_layer_enable(SPARK_MAIN_LAYER, 0u);
    spark_layer_scroll(SPARK_LAYER_FOREGROUND, 0u, 0u);
    spark_layer_enable(SPARK_LAYER_FOREGROUND, 0u);
    spark_layer_disable(SPARK_LAYER_BACKGROUND);

    /* No sweep in progress, no FX live (the game start then requests a
     * redraw, which begins the sweep). Runtime assignment, not a static
     * initialiser: bb_zero_data has already wiped _DATA by now. */
    s_sweep_row = GRID_H;
    s_nfx = 0u;
}

/* The pure lookups live in gfx_tiles.h (shared with the host tests);
 * gfx_brick_tile keeps the public name the draw code uses. */
uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    return spark_gfx_brick_tile(b, cx, cy);
}

uint8_t gfx_ball_sprite(uint8_t type)
{
    return type;
}

/* One tilemap entry (field palette bank). Caller has set the VRAM address
 * when writing a run of cells (see draw_row). */
static void put_tile(uint16_t tile)
{
    SPARK_WRITE_VRAM_DATA(SPARK_TILE_LOW(tile));
    SPARK_WRITE_VRAM_DATA(spark_tile_entry_attributes(tile, GFX_PAL_BANK_FIELD, 0u));
}

/* How a brick's cells are painted (modes as in src/sms/main.c). */
enum { PAINT_NORMAL, PAINT_FLASH, PAINT_DEBRIS0, PAINT_DEBRIS1 };

static void paint_brick(const Brick *b, uint8_t mode)
{
    uint8_t size = b->info & BI_SIZE_MASK;
    uint8_t bw = brick_w(size), bh = brick_h(size);
    uint8_t i, j;
    uint16_t tile;

    for (j = 0u; j < bh; j++) {
        /* One address set per brick row; entries are contiguous. */
        spark_vram_set_address(SPARK_VRAM_TILEMAP_ENTRY(SPARK_MAIN_LAYER,
                                                        (uint8_t)(GFX_FIELD_X + b->x + 0u),
                                                        (uint8_t)(GFX_FIELD_Y + b->y + j)));
        for (i = 0u; i < bw; i++) {
            if (mode == PAINT_FLASH) tile = spark_gfx_flash_tile(b, i, j);
            else if (mode == PAINT_DEBRIS0) tile = spark_gfx_debris_tile(b, i, j, 0u);
            else if (mode == PAINT_DEBRIS1) tile = spark_gfx_debris_tile(b, i, j, 1u);
            else tile = (b->info & BI_ALIVE) ? gfx_brick_tile(b, i, j) : TILE_BLANK;
            put_tile(tile);
        }
    }
}

/*
 * Brick effects (design.md section 3), as on SMS: a live brick that changed
 * flashes white for FLASH_FRAMES; a destroyed brick shows two debris frames
 * of DEBRIS_LEN frames each, then goes blank. The core only queues a brick
 * when its look changes. When the list is full, bricks draw without the
 * effect.
 */
#define FX_MAX       12u
#define FLASH_FRAMES 3u
#define DEBRIS_LEN   4u
/* 6 (SMS uses 8): Spark port writes cost ~145 cycles a byte, so the
   dirty budget must share the VBlank window with the panel draw. */
#define DIRTY_PER_FRAME 6u
/* 1 row a frame: sweep rows are composed in RAM and DMA'd, but the copy
   still shares the VBlank window with the panel, menu and sprite DMA. */
#define SWEEP_ROWS   1u

static uint8_t s_fx_idx[FX_MAX], s_fx_time[FX_MAX];

static bool fx_start(uint8_t idx, uint8_t time)
{
    uint8_t k;

    for (k = 0u; k < s_nfx; k++)
        if (s_fx_idx[k] == idx) break;
    if (k == s_nfx) {
        if (s_nfx == FX_MAX) return false;
        s_nfx = (uint8_t)(s_nfx + 1u);
    }
    s_fx_idx[k] = idx;
    s_fx_time[k] = time;
    return true;
}

/* One combined per-frame paint budget covers FX repaints and dirty bricks
 * (gfx_draw_dirty): an FX expiry deferred by an exhausted budget keeps its
 * timer untouched and paints next frame. Returns bricks painted. */
static uint8_t fx_tick(World *w, uint8_t budget)
{
    uint8_t k = 0u;
    uint8_t used = 0u;

    while (k < s_nfx && used < budget) {
        const Brick *b = &w->field.bricks[s_fx_idx[k]];
        uint8_t t = (uint8_t)(s_fx_time[k] - 1u);
        s_fx_time[k] = t;
        if (!(b->info & BI_ALIVE) && t == DEBRIS_LEN) {
            paint_brick(b, PAINT_DEBRIS1);
            used = (uint8_t)(used + 1u);
        }
        if (t == 0u) {
            paint_brick(b, PAINT_NORMAL);
            used = (uint8_t)(used + 1u);
            s_nfx = (uint8_t)(s_nfx - 1u);
            s_fx_idx[k] = s_fx_idx[s_nfx];
            s_fx_time[k] = s_fx_time[s_nfx];
        } else {
            k = (uint8_t)(k + 1u);
        }
    }
    return used;
}

/* Set when an alive brick is painted (a hit redraw), taken once a frame by
 * main and posted as SFX_HIT: queueing it here keeps the banked sound call
 * out of VBlank. */
static bool s_hit_pending;

static void draw_brick(World *w, uint8_t idx)
{
    const Brick *b = &w->field.bricks[idx];

    if (b->info & BI_ALIVE) {
        paint_brick(b, fx_start(idx, FLASH_FRAMES) ? PAINT_FLASH : PAINT_NORMAL);
        s_hit_pending = true;
    } else {
        paint_brick(b, fx_start(idx, (uint8_t)(2u * DEBRIS_LEN)) ? PAINT_DEBRIS0 : PAINT_NORMAL);
    }
}

/* One playfield row straight from the cell map, composed in RAM and
 * DMA'd: 48 port writes would cost ~7k cycles (145 a byte), a DMA row
 * a few hundred plus the compose loop. */
static uint8_t s_rowbuf[GRID_W * 2u];

static void draw_row(World *w, uint8_t y)
{
    uint8_t x;

    for (x = 0u; x < GRID_W; x++) {
        uint8_t idx = w->field.cells[y][x];
        uint16_t tile = TILE_BLANK;
        if (idx != BRICK_NONE) {
            const Brick *b = &w->field.bricks[idx];
            tile = gfx_brick_tile(b, (uint8_t)(x - b->x), (uint8_t)(y - b->y));
        }
        s_rowbuf[x * 2u] = SPARK_TILE_LOW(tile);
        s_rowbuf[x * 2u + 1u] = spark_tile_entry_attributes(tile, GFX_PAL_BANK_FIELD, 0u);
    }
    spark_vram_copy(SPARK_VRAM_TILEMAP_ENTRY(SPARK_MAIN_LAYER, GFX_FIELD_X,
                                             (uint8_t)(GFX_FIELD_Y + y)),
                    s_rowbuf, 0u, (uint16_t)(GRID_W * 2u));
}

/*
 * Rows still to redraw in a sweep. A sweep starts when a full refresh is
 * requested (new stage) and redraws SWEEP_ROWS rows per frame with the
 * display on - no blank frames. Bricks changed during the sweep are queued
 * as normal and drawn after it.
 */
void gfx_draw_dirty(World *w)
{
    uint8_t n = 0u, idx;

    if (w->field.redraw_all) {
        field_dirty_reset(&w->field); /* also clears redraw_all */
        s_sweep_row = 0u;
        s_nfx = 0u; /* the sweep draws every brick as it is */
    }
    if (s_sweep_row < GRID_H) {
        while (n < SWEEP_ROWS && s_sweep_row < GRID_H) {
            draw_row(w, s_sweep_row++);
            n = (uint8_t)(n + 1u);
        }
        return;
    }
    n = fx_tick(w, DIRTY_PER_FRAME);
    while (n < DIRTY_PER_FRAME && field_take_dirty(&w->field, &idx)) {
        draw_brick(w, idx);
        n = (uint8_t)(n + 1u);
    }
}

/* Ball centre (units: 256 a cell, 32 a pixel) to screen pixel of its
 * sprite's top-left: field origin plus x>>5, minus 2 (the 4x4 ball sits
 * centred in its 8x8 sprite). */
static spark_sprite_t s_sprites[SPARK_SPRITE_COUNT];

/* The pool must fit the hardware table (raised deliberately, by
 * measurement, in step 6 - never silently past the sprite array). */
_Static_assert(MAX_BALLS <= SPARK_SPRITE_COUNT,
               "MAX_BALLS must not exceed the Spark sprite count");

/* Entries uploaded last frame: only max(current, previous) entries are
 * rebuilt and DMA'd each frame (the rest keep their hidden state from
 * the boot-time spark_sprites_hide). */
static uint8_t s_uploaded;

void gfx_draw_balls(const World *w)
{
    uint8_t i;
    uint8_t n = w->nballs;
    uint8_t count;

    if (n > SPARK_SPRITE_COUNT) n = SPARK_SPRITE_COUNT;
    count = (n > s_uploaded) ? n : s_uploaded; /* s_uploaded: last frame's true count */


    for (i = 0u; i < n; i++) {
        const Ball *b = &w->balls[i];
        /* Locals, not expressions in the call (docs/sdcc-bugs #4). */
        int16_t px = (int16_t)((int16_t)(GFX_FIELD_X * 8u) + (int16_t)(b->x >> 5) - 2);
        int16_t py = (int16_t)((int16_t)(GFX_FIELD_Y * 8u) + (int16_t)(b->y >> 5) - 2);
        spark_sprite_set(&s_sprites[i], px, py, gfx_ball_sprite(b->type),
                         spark_sprite_attributes(GFX_PAL_BANK_SPRITE, SPRITE_ATTR_SIZE_8X8),
                         0u);
    }
    for (; i < count; i++)
        spark_sprite_hide(&s_sprites[i]);
    spark_sprites_upload(s_sprites, 0u, count);
    s_uploaded = n; /* settled: the shrunk range was hidden by this upload */
}

bool gfx_take_hit(void)
{
    bool hit = s_hit_pending;

    s_hit_pending = false;
    return hit;
}

void gfx_request_redraw(World *w)
{
    w->field.redraw_all = true;
}

bool gfx_sweep_active(void)
{
    return s_sweep_row < GRID_H;
}

void gfx_set_tile(uint8_t layer, uint8_t x, uint8_t y, uint16_t tile, uint8_t attributes)
{
    spark_vram_set_address(SPARK_VRAM_TILEMAP_ENTRY(layer, x, y));
    SPARK_WRITE_VRAM_DATA(SPARK_TILE_LOW(tile));
    SPARK_WRITE_VRAM_DATA(attributes);
}

void gfx_menu_bg(void)
{
    /* Full width, the field's rows: tile byte == attribute byte (both 3),
     * so spark_tilemap_fill does it as one 3 KB DMA fill instead of 24 row
     * transfers (which ate most of a VBlank). Columns outside the field
     * stay solid until the next menu; the backdrop there is black too. */
    spark_tilemap_fill(SPARK_MAIN_LAYER, 0u, GFX_FIELD_Y, SPARK_TILEMAP_SIZE, GRID_H,
                       TILE_SOLID_SPRK, spark_tile_attributes(GFX_PAL_BANK_BG, 0u));
}

void gfx_hide_balls(void)
{
    uint8_t i;

    for (i = 0u; i < SPARK_SPRITE_COUNT; i++)
        spark_sprite_hide(&s_sprites[i]);
    spark_sprites_upload(s_sprites, 0u, SPARK_SPRITE_COUNT);
    s_uploaded = 0u;
}
