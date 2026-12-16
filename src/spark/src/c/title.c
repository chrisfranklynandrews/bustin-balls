/*
 * title.c - the Spark loading-screen title, see title.h.
 *
 * Same screen as the SMS loading screen: the title image (assets/title.png
 * converted by tools/convert_spark_title.mjs into title_data_packed.c),
 * BUSTIN' BALLS, a 20-cell loading bar, LOADING and two rows of fresh
 * rect bricks framing the title. The boot checks run behind it (~26
 * frames of compute); title_hold() then keeps it up and fills the bar for
 * another TITLE_HOLD frames, about two seconds in total, before clearing
 * it for the game's first draw (as SMS holds its loading screen for 2 s).
 *
 * All VRAM writes land in VBlank: text and bar cells through the port
 * first, then the tile/tilemap DMA copies. Boot only, so a banked module.
 */
#include <spark/frame.h>
#include <spark/palette.h>
#include <spark/text.h>
#include <spark/video.h>

#include "gfx.h"
#include "gfx_tiles.h"
#include "text.h"
#include "title.h"
#include "title_data_packed.h"

/* Spark bank 3: boot only, called a few times from main. */
#pragma codeseg BANK3
#pragma constseg BANK3

#define SCR_COLS    40u

/* Rows as on SMS: the image at row 1, then the name, bar and LOADING. */
#define TITLE_X     ((SCR_COLS - BB_TITLE_W) / 2u)
#define TITLE_Y     1u
#define LOAD_ROW0   (TITLE_Y + BB_TITLE_H)
#define NAME_Y      (LOAD_ROW0 + 3u)
#define BAR_Y       (LOAD_ROW0 + 5u)
#define LOADING_Y   (LOAD_ROW0 + 7u)

#define NAME_LEN    13u                 /* "BUSTIN' BALLS" */
#define LOADING_LEN 7u                  /* "LOADING" */
#define NAME_X      ((SCR_COLS - NAME_LEN) / 2u)
#define LOADING_X   ((SCR_COLS - LOADING_LEN) / 2u)
#define BAR_W       20u
#define BAR_X       ((SCR_COLS - BAR_W) / 2u)

/* Two rows of 12 rect bricks, as on SMS: 24 cells from column 4. */
#define BRICK_X     4u
#define BRICK_COLS  24u
#define BRICK_ROWS  2u
#define BRICK_STEP  8u
#define BRICK_Y0    (LOAD_ROW0 + 1u)
#define BRICK_LAST_Y (BRICK_Y0 + (BRICK_ROWS - 1u) * BRICK_STEP)

/* About two seconds in total with the boot checks' ~26 frames of compute
   behind the title; the bar has one cell filled every 4-5 frames. */
#define TITLE_HOLD_FRAMES 90u
/* title_hold counts frames and bar cells in uint8_t. */
_Static_assert(TITLE_HOLD_FRAMES <= 255u, "the hold loop counter is uint8_t");
/* acc stays below TITLE_HOLD_FRAMES between iterations, then adds BAR_W
 * before the compare: that sum must fit in uint8_t without wrapping. */
_Static_assert(TITLE_HOLD_FRAMES + BAR_W <= 256u, "the bar fill accumulator is uint8_t");

/* Composed in low RAM and DMA'd: one tilemap row of bricks, fresh (state
   3), every fourth brick cash (outline 2), as SMS's loading_bricks(). */
static void draw_brick_row(uint8_t y, uint8_t r)
{
    uint8_t buf[BRICK_COLS * 2u];
    uint8_t x;

    for (x = 0u; x < BRICK_COLS; x++) {
        uint8_t outline = (uint8_t)((((x >> 1) + r * 2u) & 3u) == 1u ? 2u : 0u);
        uint16_t tile = spark_gfx_brick_index((uint8_t)(4u + (x & 1u)), 3u, outline);
        buf[x * 2u] = SPARK_TILE_LOW(tile);
        buf[x * 2u + 1u] = spark_tile_entry_attributes(tile, GFX_PAL_BANK_FIELD, 0u);
    }
    spark_vram_copy(SPARK_VRAM_TILEMAP_ENTRY(SPARK_LAYER_MAIN, BRICK_X, y),
                    buf, 0u, (uint16_t)(BRICK_COLS * 2u));
}

void title_init(void) __banked
{
    uint8_t r;

    spark_wait_vblank();
    /* Port-write work first (text, palette), DMA after (tiles, maps). */
    text_at(NAME_X, NAME_Y, "BUSTIN' BALLS", TEXT_NORMAL);
    text_at(LOADING_X, LOADING_Y, "LOADING", TEXT_NORMAL);
    spark_palette_load((uint8_t)(GFX_PAL_BANK_TITLE * 16u), bb_title_pal, 16u);

    spark_vram_copy(SPARK_VRAM_TILE(SPARK_LAYER_MAIN, BB_TITLE_TILE_BASE),
                    bb_title_tiles, BB_TITLE_DATA_BANK, BB_TITLE_TILES_BYTES);
    spark_vram_copy(SPARK_VRAM_TILE(SPARK_LAYER_MAIN, BB_TITLE_BAR_ON),
                    bb_title_bar_tiles, BB_TITLE_DATA_BANK, 64u);
    for (r = 0u; r < BB_TITLE_H; r++) {
        spark_vram_copy(SPARK_VRAM_TILEMAP_ENTRY(SPARK_LAYER_MAIN, TITLE_X,
                                                 (uint8_t)(TITLE_Y + r)),
                        bb_title_map + (uint16_t)r * (BB_TITLE_W * 2u),
                        BB_TITLE_DATA_BANK, (uint16_t)(BB_TITLE_W * 2u));
    }
    spark_tilemap_fill(SPARK_LAYER_MAIN, BAR_X, BAR_Y, BAR_W, 1u,
                       BB_TITLE_BAR_OFF, spark_tile_attributes(GFX_PAL_BANK_TITLE, 0u));
    for (r = 0u; r < BRICK_ROWS; r++)
        draw_brick_row((uint8_t)(BRICK_Y0 + r * BRICK_STEP), r);
}

void title_hold(void) __banked
{
    uint8_t acc = 0u, filled = 0u, f;

    for (f = 0u; f < TITLE_HOLD_FRAMES; f++) {
        spark_wait_vblank();
        /* Fill one bar cell every ~4.5 frames without a division. */
        acc = (uint8_t)(acc + BAR_W);
        if (acc >= TITLE_HOLD_FRAMES) {
            acc = (uint8_t)(acc - TITLE_HOLD_FRAMES);
            if (filled < BAR_W) {
                gfx_set_tile(SPARK_LAYER_MAIN, (uint8_t)(BAR_X + filled), BAR_Y,
                             BB_TITLE_BAR_ON,
                             spark_tile_attributes(GFX_PAL_BANK_TITLE, 0u));
                filled = (uint8_t)(filled + 1u);
            }
        }
    }

    /* The last fill lands on the final loop frame; wait one VBlank so the
     * completed bar is actually displayed before blanking erases it. */
    spark_wait_vblank();

    /* Blank everything the loading screen drew (the game's menu/field start
       drawing on the next VBlank): the main-layer image, bar and bricks,
       and the foreground text rows. */
    spark_tilemap_fill(SPARK_LAYER_MAIN, BRICK_X, TITLE_Y,
                       (uint8_t)(BAR_X + BAR_W - BRICK_X),
                       (uint8_t)(BRICK_LAST_Y - TITLE_Y + 1u),
                       TILE_BLANK, spark_tile_attributes(GFX_PAL_BANK_FIELD, 0u));
    spark_tilemap_fill(SPARK_LAYER_FOREGROUND, NAME_X, NAME_Y, NAME_LEN,
                       (uint8_t)(LOADING_Y - NAME_Y + 1u),
                       32u, SPARK_TEXT_ATTRIBUTES);
}
