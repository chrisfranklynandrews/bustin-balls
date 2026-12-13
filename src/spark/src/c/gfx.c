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
#include <spark/video.h>

#include "gfx.h"

extern const uint8_t bb_brick_tiles[BB_BRICK_TILES_BYTES];
extern const uint8_t bb_sprite_tiles[BB_SPRITE_TILES_BYTES];

/* SMS colours are 2 bits a channel (tiles.c RGB(r,g,b)); expand to RGB565. */
#define SPK_RGB(r, g, b) \
    ((uint16_t)(((uint16_t)((uint16_t)(r) << 3 | (uint16_t)(r) << 1) << 11) | \
                ((uint16_t)((uint16_t)(g) << 4 | (uint16_t)(g) << 2) << 5) | \
                ((uint16_t)((uint16_t)(b) << 3 | (uint16_t)(b) << 1))))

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

/* Backdrop: solid black on every line (shows through colour-0 pixels). */
static const uint16_t s_black[256] = { 0u };

#define SPARK_MAIN_LAYER SPARK_LAYER_MAIN

/* Boot progress for headless checks (which gfx_init step is running). */
uint8_t g_bb_init_phase;

void gfx_init(void)
{
    g_bb_init_phase = 1u;
    spark_wait_vblank();
    g_bb_init_phase = 2u;
    spark_palette_load((uint8_t)(GFX_PAL_BANK_FIELD * 16u), s_field_pal, 16u);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_SPRITE * 16u), s_sprite_pal, 16u);
    g_bb_init_phase = 3u;
    spark_gradient_load(0u, s_black, 240u);
    spark_gradient_enable();

    /* Tile 0 (blank) is made explicit: VRAM power-on contents are unknown. */
    g_bb_init_phase = 4u;
    spark_vram_fill(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_BLANK), 0u, 32u);
    spark_vram_copy(SPARK_VRAM_TILE(SPARK_MAIN_LAYER, TILE_BRICK_BASE),
                    bb_brick_tiles, BB_TILE_DATA_BANK, BB_BRICK_TILES_BYTES);
    g_bb_init_phase = 5u;
    spark_vram_copy(SPARK_VRAM_SPRITE_TILE(0u),
                    bb_sprite_tiles, BB_TILE_DATA_BANK, BB_SPRITE_TILES_BYTES);

    g_bb_init_phase = 6u;
    spark_tilemap_fill(SPARK_MAIN_LAYER, 0u, 0u, 40u, 30u,
                       TILE_BLANK, spark_tile_attributes(GFX_PAL_BANK_FIELD, 0u));
    g_bb_init_phase = 7u;
    spark_sprites_hide(0u, SPARK_SPRITE_COUNT);
    g_bb_init_phase = 8u;

    spark_layer_scroll(SPARK_MAIN_LAYER, 0u, 0u);
    spark_layer_enable(SPARK_MAIN_LAYER, 0u);
    spark_layer_disable(SPARK_LAYER_FOREGROUND);
    spark_layer_disable(SPARK_LAYER_BACKGROUND);
}

/* Tile part for cell (cx, cy) of a brick (order in gfx.h). */
static uint8_t part_of(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t size = b->info & BI_SIZE_MASK;

    if (size == BRICK_LARGE) return (uint8_t)(cy * 2u + cx);
    if (size == BRICK_RECT) return (uint8_t)(4u + cx);
    return 6u;
}

uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t outline = (uint8_t)(((b->info & BI_POISONED) ? 1u : 0u) | ((b->info & BI_CASH) ? 2u : 0u));
    uint8_t state = BRICK_DAMAGE_STATE(b->hp);

    if (b->info & BI_DIAMOND)
        return (uint16_t)(TILE_DIAMOND_BASE + outline * GFX_STATES + state);
    return gfx_brick_index(part_of(b, cx, cy), state, outline);
}

static uint16_t gfx_flash_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    return (uint16_t)(TILE_FLASH_BASE + part_of(b, cx, cy));
}

static uint16_t gfx_debris_tile(const Brick *b, uint8_t cx, uint8_t cy, uint8_t frame)
{
    return (uint16_t)(TILE_DEBRIS_BASE + frame * GFX_PARTS + part_of(b, cx, cy));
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

static void put_cell(uint8_t cx, uint8_t cy, uint16_t tile)
{
    spark_vram_set_address(SPARK_VRAM_TILEMAP_ENTRY(SPARK_MAIN_LAYER,
                                                    (uint8_t)(GFX_FIELD_X + cx),
                                                    (uint8_t)(GFX_FIELD_Y + cy)));
    put_tile(tile);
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
        for (i = 0u; i < bw; i++) {
            if (mode == PAINT_FLASH) tile = gfx_flash_tile(b, i, j);
            else if (mode == PAINT_DEBRIS0) tile = gfx_debris_tile(b, i, j, 0u);
            else if (mode == PAINT_DEBRIS1) tile = gfx_debris_tile(b, i, j, 1u);
            else tile = (b->info & BI_ALIVE) ? gfx_brick_tile(b, i, j) : TILE_BLANK;
            put_cell((uint8_t)(b->x + i), (uint8_t)(b->y + j), tile);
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
#define DIRTY_PER_FRAME 8u
#define SWEEP_ROWS   2u

static uint8_t s_fx_idx[FX_MAX], s_fx_time[FX_MAX];
static uint8_t s_nfx;
static uint8_t s_sweep_row;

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

static void fx_tick(World *w)
{
    uint8_t k = 0u;

    while (k < s_nfx) {
        const Brick *b = &w->field.bricks[s_fx_idx[k]];
        uint8_t t = (uint8_t)(s_fx_time[k] - 1u);
        s_fx_time[k] = t;
        if (!(b->info & BI_ALIVE) && t == DEBRIS_LEN) paint_brick(b, PAINT_DEBRIS1);
        if (t == 0u) {
            paint_brick(b, PAINT_NORMAL);
            s_nfx = (uint8_t)(s_nfx - 1u);
            s_fx_idx[k] = s_fx_idx[s_nfx];
            s_fx_time[k] = s_fx_time[s_nfx];
        } else {
            k = (uint8_t)(k + 1u);
        }
    }
}

static void draw_brick(World *w, uint8_t idx)
{
    const Brick *b = &w->field.bricks[idx];

    if (b->info & BI_ALIVE) {
        paint_brick(b, fx_start(idx, FLASH_FRAMES) ? PAINT_FLASH : PAINT_NORMAL);
    } else {
        paint_brick(b, fx_start(idx, (uint8_t)(2u * DEBRIS_LEN)) ? PAINT_DEBRIS0 : PAINT_NORMAL);
    }
}

/* One playfield row straight from the cell map. */
static void draw_row(World *w, uint8_t y)
{
    uint8_t x;

    spark_vram_set_address(SPARK_VRAM_TILEMAP_ENTRY(SPARK_MAIN_LAYER,
                                                    GFX_FIELD_X,
                                                    (uint8_t)(GFX_FIELD_Y + y)));
    for (x = 0u; x < GRID_W; x++) {
        uint8_t idx = w->field.cells[y][x];
        if (idx == BRICK_NONE) {
            put_tile(TILE_BLANK);
        } else {
            const Brick *b = &w->field.bricks[idx];
            put_tile(gfx_brick_tile(b, (uint8_t)(x - b->x), (uint8_t)(y - b->y)));
        }
    }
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
        field_dirty_reset(&w->field);
        w->field.redraw_all = false;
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
    fx_tick(w);
    while (n < DIRTY_PER_FRAME && field_take_dirty(&w->field, &idx)) {
        draw_brick(w, idx);
        n = (uint8_t)(n + 1u);
    }
}

/* Ball centre (units: 256 a cell, 32 a pixel) to screen pixel of its
 * sprite's top-left: field origin plus x>>5, minus 2 (the 4x4 ball sits
 * centred in its 8x8 sprite). */
static spark_sprite_t s_sprites[SPARK_SPRITE_COUNT];

void gfx_draw_balls(const World *w)
{
    uint8_t i;
    uint8_t n = w->nballs;

    for (i = 0u; i < n; i++) {
        const Ball *b = &w->balls[i];
        /* Locals, not expressions in the call (docs/sdcc-bugs #4). */
        int16_t px = (int16_t)((int16_t)(GFX_FIELD_X * 8u) + (int16_t)(b->x >> 5) - 2);
        int16_t py = (int16_t)((int16_t)(GFX_FIELD_Y * 8u) + (int16_t)(b->y >> 5) - 2);
        spark_sprite_set(&s_sprites[i], px, py, gfx_ball_sprite(b->type),
                         spark_sprite_attributes(GFX_PAL_BANK_SPRITE, SPRITE_ATTR_SIZE_8X8),
                         0u);
    }
    for (; i < SPARK_SPRITE_COUNT; i++)
        spark_sprite_hide(&s_sprites[i]);
    spark_sprites_upload(s_sprites, 0u, SPARK_SPRITE_COUNT);
}

void gfx_request_redraw(World *w)
{
    w->field.redraw_all = true;
}
