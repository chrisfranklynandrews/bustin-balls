/*
 * gfx.c - Spark field and ball rendering (step 2). Ports of the SMS drawing
 * logic in src/sms/main.c (paint/dirty sweep/fx) and src/sms/gfx.c (tile
 * lookups), retargeted to Spark's packed tiles, palette banks and Flow DMA.
 * Differences that matter here:
 *
 *  - VRAM writes land only in VBlank, so the caller runs this right after
 *    spark_wait_vblank(), before the simulation (drawing is one frame
 *    behind the sim, as on SMS where the SAT copy precedes simulate()).
 *  - Colour 0 is transparent: cracks and empty cells show the gradient
 *    backdrop (gradient.c), which stands in for SMS palette colour 0.
 *  - No 8-sprites-per-line limit to rotate around (32 a line, pool is
 *    MAX_BALLS=32), so balls are not rotated through the table.
 */
#include <stdint.h>

#include <spark/frame.h>
#include <spark/mmio.h>
#include <spark/palette.h>
#include <spark/text.h>
#include <spark/video.h>

#include "gfx.h"
#include "gfx_tiles.h"
#include "gradient.h"

extern const uint8_t bb_brick_tiles[BB_BRICK_TILES_BYTES];
extern const uint8_t bb_sprite_tiles[BB_SPRITE_TILES_BYTES];

/* 8-bit channels to RGB565 (5-6-5), truncated like the hardware. Full
 * RGB565 replaces the SMS 2-bit palette expansion: the tile colour indices
 * are unchanged, only what each index maps to is richer. */
#define SPK_RGB565(r, g, b) \
    ((uint16_t)((((uint16_t)(r) & 0xF8u) << 8) | (((uint16_t)(g) & 0xFCu) << 3) | \
                ((uint16_t)(b) >> 3)))

/* Bank 0: bricks. Same indices as the SMS background palette (tiles.c
 * bg_palette): 0 black, 1 white (steel highlight, hit flash, gem glint),
 * 2-4 red highlight/body/shadow (large), 5-7 blue (rect),
 * 8-9 steel body/shadow (small), 10 poison green, 11 cash gold,
 * 12 diamond cyan, 13-15 spare. */
static const uint16_t s_field_pal[16] = {
    SPK_RGB565(0x00, 0x00, 0x00), SPK_RGB565(0xFF, 0xFF, 0xFF),
    SPK_RGB565(0xFF, 0x9A, 0x80), SPK_RGB565(0xE0, 0x30, 0x28), SPK_RGB565(0x6A, 0x10, 0x14),
    SPK_RGB565(0x90, 0xC8, 0xFF), SPK_RGB565(0x28, 0x64, 0xE0), SPK_RGB565(0x10, 0x2A, 0x70),
    SPK_RGB565(0xC8, 0xD0, 0xDC), SPK_RGB565(0x5A, 0x64, 0x74),
    SPK_RGB565(0x34, 0xE0, 0x50), SPK_RGB565(0xFF, 0xC8, 0x38), SPK_RGB565(0x38, 0xE0, 0xFF),
    0, 0, 0, /* 13-15 unused: zero, so a tile-data error shows as black */
};

/* Bank 1: ball sprites. 0 transparent, 1 white core (Basic), 2 ball rim,
 * 3 rim shade, 4 mid grey, 5/6/7 Poison green / Seeking yellow / Heavy
 * magenta (the type base colours). Entries 8-15 are the light/dark shade
 * pair of each type in type order (Basic, Heavy, Poison, Seeking), used
 * only by the full-cell Spark ball tiles (convert_spark_tiles.mjs); the
 * icons in bank 5 keep the SMS 4x4 art. */
static const uint16_t s_sprite_pal[16] = {
    SPK_RGB565(0x00, 0x00, 0x00), SPK_RGB565(0xFF, 0xFF, 0xFF),
    SPK_RGB565(0xD8, 0xDC, 0xE4), SPK_RGB565(0x5A, 0x62, 0x74),
    SPK_RGB565(0x90, 0x98, 0xA8), SPK_RGB565(0x30, 0xE0, 0x58),
    SPK_RGB565(0xFF, 0xE0, 0x48), SPK_RGB565(0xFF, 0x50, 0xC8),
    SPK_RGB565(0xC9, 0xD2, 0xE0), SPK_RGB565(0x5A, 0x62, 0x74),
    SPK_RGB565(0xFF, 0x9A, 0xD5), SPK_RGB565(0x9E, 0x20, 0x66),
    SPK_RGB565(0x7D, 0xFF, 0xAB), SPK_RGB565(0x14, 0x6B, 0x34),
    SPK_RGB565(0xFF, 0xF2, 0x9A), SPK_RGB565(0xC7, 0x8F, 0x00),
};

/* Bank 2: dim text. Entry 1 is the ink; every other entry is black. */
static const uint16_t s_dim_pal[16] = {
    SPK_RGB565(0x00, 0x00, 0x00), SPK_RGB565(0x8A, 0x90, 0xA0),
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/* Bank 3: menu background solid. Entry 1 (the solid tile's colour) is
 * opaque black; entry 0 would be transparent and is never used. */
static const uint16_t s_bg_pal[16] = { 0u };

/* Bank 5: HUD and menu ball-type icons, split from the sprite bank so the
 * tiny 2x2 cores and rim can be brighter than a moving ball's. */
static const uint16_t s_icon_pal[16] = {
    SPK_RGB565(0x00, 0x00, 0x00), SPK_RGB565(0xFF, 0xFF, 0xFF),
    SPK_RGB565(0xE8, 0xEC, 0xF4), SPK_RGB565(0x70, 0x78, 0x88),
    SPK_RGB565(0x98, 0xA0, 0xB0), SPK_RGB565(0x30, 0xFF, 0x60),
    SPK_RGB565(0xFF, 0xE8, 0x30), SPK_RGB565(0xFF, 0x48, 0xD8),
    0, 0, 0, 0, 0, 0, 0, 0,
};

/* Bank 15: normal text (the boot font's ink is colour 1). Loaded
 * explicitly instead of trusting the palette the boot left behind. */
static const uint16_t s_text_pal[16] = {
    SPK_RGB565(0x00, 0x00, 0x00), SPK_RGB565(0xFF, 0xFF, 0xFF),
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

const uint16_t *gfx_palette(uint8_t bank)
{
    switch (bank) {
    case GFX_PAL_BANK_FIELD: return s_field_pal;
    case 1u: return s_sprite_pal;
    case 2u: return s_dim_pal;
    case 3u: return s_bg_pal;
    case GFX_PAL_BANK_ICON: return s_icon_pal;
    default: return s_bg_pal; /* unknown bank (incl. title bank 4): all-zero,
                                 * so a typo fails visibly instead of aliasing bricks */
    }
}

#define SPARK_MAIN_LAYER SPARK_LAYER_MAIN

/* Boot progress for headless checks (which gfx_init step is running). */
uint8_t g_bb_init_phase;

/* Field-draw state (defined here so gfx_init can establish it; bb_zero_data
 * zeroes _DATA but these are assigned explicitly at the end of gfx_init,
 * as SMS's sweep_row = GRID_H initial state). */
static uint8_t s_nfx;
static uint8_t s_sweep_row;

/* Screen shake: the decaying pixel offsets, indexed by the frames remaining
 * after this frame's decrement. Scroll is the two's complement of the pixel
 * offset modulo 512; layer wrap keeps those negative shifts visible. */
static const int8_t s_shake_dx[12] = { -1,  0, -1, 1, -1,  1, -2,  2, -2, 2, -3,  3 };
static const int8_t s_shake_dy[12] = {  0,  1, -1, 0,  1, -2,  2, -1, -2, 3,  2, -2 };
_Static_assert(sizeof s_shake_dx == sizeof s_shake_dy,
               "shake offset tables must have the same length");
_Static_assert(GFX_SHAKE_DIAMOND <= sizeof s_shake_dx &&
               GFX_SHAKE_STAGE <= sizeof s_shake_dx,
               "shake lengths must fit the offset table");
static uint8_t s_shake_rem;
static int8_t  s_shake_x, s_shake_y;
static bool    s_scroll_dirty;

void gfx_shake(uint8_t frames)
{
    if (frames > (uint8_t)sizeof s_shake_dx) frames = (uint8_t)sizeof s_shake_dx;
    if (frames > s_shake_rem) s_shake_rem = frames;
}

void gfx_step_shake(bool suppress)
{
    if (suppress) {
        if (s_shake_rem != 0u || s_shake_x != 0 || s_shake_y != 0) {
            s_shake_rem = 0u;
            s_shake_x = 0;
            s_shake_y = 0;
            s_scroll_dirty = true;
        }
    } else if (s_shake_rem > 0u) {
        s_shake_rem = (uint8_t)(s_shake_rem - 1u);
        s_shake_x = s_shake_dx[s_shake_rem];
        s_shake_y = s_shake_dy[s_shake_rem];
        s_scroll_dirty = true;
    } else if (s_shake_x != 0 || s_shake_y != 0) {
        s_shake_x = 0;
        s_shake_y = 0;
        s_scroll_dirty = true;
    }
}

void gfx_draw_shake(void)
{
    if (s_scroll_dirty) {
        spark_layer_scroll(SPARK_MAIN_LAYER,
                           (uint16_t)(-(int16_t)s_shake_x) & 511u,
                           (uint16_t)(-(int16_t)s_shake_y) & 511u);
        s_scroll_dirty = false;
    }
}

void gfx_init(void)
{
    g_bb_init_phase = 1u;
    spark_wait_vblank();
    g_bb_init_phase = 2u;
    spark_palette_load((uint8_t)(GFX_PAL_BANK_FIELD * 16u), s_field_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_SPRITE * 16u), s_sprite_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_DIM * 16u), s_dim_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_BG * 16u), s_bg_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_ICON * 16u), s_icon_pal, 16u);
    spark_palette_load((uint8_t)(SPARK_TEXT_BANK * 16u), s_text_pal, 16u);
    g_bb_init_phase = 3u;
    gradient_init(); /* backdrop ramp, generated in bank 2 (gradient.c) */

    /* Tile 0 (blank) is made explicit: VRAM power-on contents are unknown. */
    g_bb_init_phase = 4u;
    spark_vram_fill(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_BLANK), 0u, 32u);
    spark_vram_copy(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_BRICK_BASE),
                    bb_brick_tiles, BB_TILE_DATA_BANK, BB_BRICK_TILES_BYTES);
    g_bb_init_phase = 5u;
    /* Ball sprites only (tiles 0..3, the Spark full-cell balls from the
     * converter): the HUD icons in bb_sprite_tiles are
     * BACKGROUND tiles on SMS (src/sms/gfx.c gfx_icon_tile), and Spark
     * layer patterns are separate from sprite patterns - the icon range
     * is uploaded to the foreground layer below. */
    spark_vram_copy(SPARK_VRAM_SPRITE_TILE(0u),
                    bb_sprite_tiles, BB_TILE_DATA_BANK, BB_BALL_SPRITE_BYTES);

    /* HUD icons (bb_sprite_tiles tiles 4..11) as foreground-layer patterns
     * at tiles 256..263, and the solid menu-background tile on the main
     * layer (every byte 0x11: colour 1, opaque black via bank 3). */
    g_bb_init_phase = 6u;
    spark_vram_copy(SPARK_VRAM_TILE(SPARK_LAYER_FOREGROUND, TILE_ICON_BASE_SPRK),
                    bb_sprite_tiles + BB_BALL_SPRITE_BYTES, BB_TILE_DATA_BANK, 256u);
    spark_vram_fill(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_SOLID_SPRK), 0x11u, 32u);
    spark_tilemap_fill(SPARK_MAIN_LAYER, 0u, 0u, SPARK_TILEMAP_SIZE, SPARK_TILEMAP_SIZE,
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
    spark_layer_enable(SPARK_MAIN_LAYER, LAYER_CONTROL_WRAP_X | LAYER_CONTROL_WRAP_Y);
    spark_layer_scroll(SPARK_LAYER_FOREGROUND, 0u, 0u);
    spark_layer_enable(SPARK_LAYER_FOREGROUND, 0u);
    spark_layer_disable(SPARK_LAYER_BACKGROUND);

    /* No sweep in progress, no FX live (the game start then requests a
     * redraw, which begins the sweep). Runtime assignment, not a static
     * initialiser: bb_zero_data has already wiped _DATA by now. */
    s_sweep_row = GRID_H;
    s_nfx = 0u;
    s_shake_rem = 0u;
    s_shake_x = 0;
    s_shake_y = 0;
    s_scroll_dirty = false;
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
/* 6 (SMS uses 8): the dirty budget shares the frame with the panel and
   sprite DMA. Redraw rows are composed in RAM in the CPU part
   (gfx_prepare_dirty) and only DMA'd in VBlank (gfx_draw_dirty): doing
   the tile lookups and per-row copies in VBlank overran the window once
   several real balls were live, and a late DMA missed the VBlank. */
#define DIRTY_PER_FRAME 6u
/* Paint queue capacity in tilemap rows. One frame paints at most
 * DIRTY_PER_FRAME bricks and a brick is at most 2 rows tall
 * (brick_h: BRICK_LARGE), so 12 rows would exactly fit; the queue is
 * twice that so the whole-brick guard in paint_brick never triggers
 * today, and the assert ties the two constants together if either
 * changes. */
#define PAINT_Q_MAX  24u
_Static_assert(PAINT_Q_MAX >= DIRTY_PER_FRAME * 2u,
               "paint queue must hold a full frame of brick rows");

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

/* How a brick's cells are painted (modes as in src/sms/main.c). */
enum { PAINT_NORMAL, PAINT_FLASH, PAINT_DEBRIS0, PAINT_DEBRIS1 };

/* One composed tilemap row (a brick is at most 2 cells wide = 4 bytes). */
typedef struct {
    uint16_t addr;
    uint8_t  len;
    uint8_t  data[4];
} PaintRow;

static PaintRow s_paintq[PAINT_Q_MAX];
static uint8_t s_paintn;

static uint16_t paint_cell_tile(const Brick *b, uint8_t i, uint8_t j, uint8_t mode)
{
    if (mode == PAINT_FLASH) return spark_gfx_flash_tile(b, i, j);
    if (mode == PAINT_DEBRIS0) return spark_gfx_debris_tile(b, i, j, 0u);
    if (mode == PAINT_DEBRIS1) return spark_gfx_debris_tile(b, i, j, 1u);
    return (b->info & BI_ALIVE) ? gfx_brick_tile(b, i, j) : TILE_BLANK;
}

/* Compose a brick's rows into this frame's paint queue (CPU part).
 * Whole bricks only: if the queue cannot hold every row, paint none
 * of them (a half-painted brick would corrupt the field until its
 * next redraw). The capacity assert above makes this unreachable at
 * the current budget. If it ever fires, the caller has already spent
 * its dirty/FX state, so the paint is lost until the next full
 * redraw - not merely deferred. */
static void paint_brick(const Brick *b, uint8_t mode)
{
    uint8_t size = (uint8_t)(b->info & BI_SIZE_MASK);
    uint8_t bw = brick_w(size), bh = brick_h(size);
    uint8_t i, j;

    if ((uint8_t)(s_paintn + bh) > PAINT_Q_MAX) return;
    for (j = 0u; j < bh; j++) {
        PaintRow *q;
        uint16_t tile;

        q = &s_paintq[s_paintn];
        for (i = 0u; i < bw; i++) {
            tile = paint_cell_tile(b, i, j, mode);
            q->data[i * 2u] = SPARK_TILE_LOW(tile);
            q->data[i * 2u + 1u] = spark_tile_entry_attributes(tile, GFX_PAL_BANK_FIELD, 0u);
        }
        q->len = (uint8_t)(bw * 2u);
        q->addr = (uint16_t)SPARK_VRAM_TILEMAP_ENTRY(SPARK_MAIN_LAYER,
                                                      (uint8_t)(GFX_FIELD_X + b->x),
                                                      (uint8_t)(GFX_FIELD_Y + b->y + j));
        s_paintn = (uint8_t)(s_paintn + 1u);
    }
}

/* One combined per-frame paint budget covers FX repaints and dirty bricks
 * (gfx_prepare_dirty): an FX expiry deferred by an exhausted budget keeps
 * its timer untouched and paints next frame. Returns bricks painted. */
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

/* One playfield row straight from the cell map, composed in RAM for the
 * next VBlank's DMA. */
static uint8_t s_rowbuf[GRID_W * 2u];
static uint8_t s_sweep_draw;
static bool s_sweep_ready;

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
    s_sweep_draw = y;
    s_sweep_ready = true;
}

/*
 * Rows still to redraw in a sweep. A sweep starts when a full refresh is
 * requested (new stage) and redraws one row per frame with the
 * display on - no blank frames. Bricks changed during the sweep are queued
 * as normal and drawn after it.
 *
 * CPU part: compose this frame's rows (sweep row, or up to DIRTY_PER_FRAME
 * FX/dirty brick repaints) into RAM. Call from the CPU section once per
 * frame while the menu is closed, after the simulation.
 */
void gfx_prepare_dirty(World *w)
{
    uint8_t n = 0u, idx;

    s_paintn = 0u;
    if (w->field.redraw_all) {
        field_dirty_reset(&w->field); /* also clears redraw_all */
        s_sweep_row = 0u;
        s_nfx = 0u; /* the sweep draws every brick as it is */
    }
    if (s_sweep_row < GRID_H) {
        draw_row(w, s_sweep_row++);
        return;
    }
    n = fx_tick(w, DIRTY_PER_FRAME);
    while (n < DIRTY_PER_FRAME && field_take_dirty(&w->field, &idx)) {
        draw_brick(w, idx);
        n = (uint8_t)(n + 1u);
    }
}

/* VBlank part: DMA the rows gfx_prepare_dirty composed. Call right after
 * spark_wait_vblank(), while the menu is closed. */
void gfx_draw_dirty(void)
{
    uint8_t i;

    if (s_sweep_ready) {
        spark_vram_copy(SPARK_VRAM_TILEMAP_ENTRY(SPARK_MAIN_LAYER, GFX_FIELD_X,
                                                 (uint8_t)(GFX_FIELD_Y + s_sweep_draw)),
                        s_rowbuf, 0u, (uint16_t)(GRID_W * 2u));
        s_sweep_ready = false;
    }
    for (i = 0u; i < s_paintn; i++) {
        spark_vram_copy((uint32_t)s_paintq[i].addr, s_paintq[i].data, 0u,
                        s_paintq[i].len);
    }
    s_paintn = 0u;
}

/* Ball centre (units: 256 a cell, 32 a pixel) to screen pixel of its
 * sprite's top-left: field origin plus x>>5, minus 4 (the full-cell 8x8
 * ball is centred in its sprite, so its centre lands on the ball's
 * pixel, as the SMS 4x4 art did with its -2). */
static spark_sprite_t s_sprites[SPARK_SPRITE_COUNT];

/* The pool must fit the hardware table (raised deliberately, by
 * measurement, in step 6 - never silently past the sprite array). */
_Static_assert(MAX_BALLS <= SPARK_SPRITE_COUNT,
               "MAX_BALLS must not exceed the Spark sprite count");
/* The direct entry fill below packs positions into uint8_t bytes: the field
 * must stay on screen (24x24 cells at (4,3) is 224x216 of 320x240), which
 * also keeps the pixel offsets below 256. */
_Static_assert((GFX_FIELD_X * 8u) + (GRID_W * 8u) <= 320u,
               "the field must fit the Spark screen width");
_Static_assert((GFX_FIELD_Y * 8u) + (GRID_H * 8u) <= 240u,
               "the field must fit the Spark screen height");

/* Entries uploaded last frame: only max(current, previous) entries are
 * rebuilt and DMA'd each frame (the rest keep their hidden state from
 * the boot-time spark_sprites_hide). */
static uint8_t s_uploaded;
static uint8_t s_upload_count;

/*
 * CPU part: fill the shadow sprite entries directly instead of calling
 * spark_sprite_set() and shifting 16-bit positions. Doing it in VBlank
 * cost ~35k cycles in the VBlank window at a dozen balls (measured with
 * tools/pool-bench), leaving no room for the panel/field draws; the CPU
 * part has plenty of time and VBlank only DMAs the table.
 *
 * Ball positions are cells*256 + fraction in 0..23; the pixel is field
 * origin + (pos >> 5) - 4, 28..219 across and 20..211 down on screen.
 * Screen shake shifts both axes by at most 3 px, so the shaken envelope
 * is 25..222 across and 17..214 down. The hardware encodes
 * x-160 / y-120 as nine signed bits: low byte in the entry, sign bit
 * in `extended`. Tile is gfx_ball_sprite(type), 0..3, 8x8, palette
 * bank 1, band 0.
 */
void gfx_prepare_balls(const World *w)
{
    uint8_t i;
    uint8_t n = w->nballs;
    uint8_t count;
    uint8_t ox = (uint8_t)((int8_t)(GFX_FIELD_X * 8u - 4u) + s_shake_x);
    uint8_t oy = (uint8_t)((int8_t)(GFX_FIELD_Y * 8u - 4u) + s_shake_y);

    if (n > SPARK_SPRITE_COUNT) n = SPARK_SPRITE_COUNT;
    count = (n > s_uploaded) ? n : s_uploaded; /* s_uploaded: last frame's true count */

    for (i = 0u; i < n; i++) {
        const Ball *b = &w->balls[i];
        /* No clamp needed: the core invariant keeps ball positions
         * inside the field (0..FIELD_W_UNITS-1) - step_ball only stores
         * a new position when the leading edge is in range (world.c),
         * and spawns are in-field by construction (world_setup.c). So
         * ux>>5 is 0..191 and px/py land in the ranges above; a wrapped
         * cast here could only mean that invariant broke. */
        uint16_t ux = (uint16_t)b->x;
        uint16_t uy = (uint16_t)b->y;
        uint8_t px = (uint8_t)(ox + (ux >> 5));
        uint8_t py = (uint8_t)(oy + (uy >> 5));
        spark_sprite_t *s = &s_sprites[i];

        s->y_low = (uint8_t)(py - 120u);
        s->tile_low = gfx_ball_sprite(b->type);
        s->attributes = spark_sprite_attributes(GFX_PAL_BANK_SPRITE, SPRITE_ATTR_SIZE_8X8);
        s->x_low = (uint8_t)(px - 160u);
        s->extended = (uint8_t)((px < 160u ? SPRITE_EXT_X_HIGH : 0u) |
                                (py < 120u ? SPRITE_EXT_Y_HIGH : 0u));
    }
    for (; i < count; i++)
        spark_sprite_hide(&s_sprites[i]);
    s_upload_count = count;
    s_uploaded = n; /* settled: the shrunk range was hidden by this upload */
}

/* VBlank part: one DMA transfer of the shadow entries (a few hundred
 * cycles even at a full pool). */
void gfx_draw_balls(void)
{
    spark_sprites_upload(s_sprites, 0u, s_upload_count);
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
    /* Tile index bit 8 lives in attribute bit 7; spark_tile_attributes
     * leaves it clear, so OR it in here (tiles 256-511). */
    SPARK_WRITE_VRAM_DATA((uint8_t)(attributes | (((uint16_t)(tile) >> 1) & TILE_ATTR_TILE_HIGH)));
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
    s_upload_count = 0u;
}
