/*
 * tiles.c - palettes, tile uploads and the loading screen at boot (design.md
 * section 7 "Loading screen"). Banked: see tiles.h.
 *
 * The brick, ball and icon tiles are drawn at build time by tools/tilec.c
 * (tile_data.c, bank 3); its colour indices refer to the two palettes here.
 * Bricks use the bevel + cracks style: each size has a colour family of
 * highlight (top/left), body and shadow (bottom/right) that never changes;
 * damage adds black cracks. The outline carries status (green poisoned,
 * gold cash, both split sides / top-bottom).
 */
#include "SMSlib.h"
#include "gfx.h"
#include "flash.h"
#include "tiles.h"
#include "world.h"
#include "text.h"
#include "title.h"
#include "tile_data.h"
#include "sound.h"

/* devkitSMS's built-in font (SMSlib_autotext.c), ASCII 32..127, 1bpp. */
extern const unsigned char devkitSMS_font__tiles__1bpp[768];

/*
 * BG palette 0 (bricks only; SMS colours are 2 bits per channel):
 *  0 black (gaps, cracks)   1 white (steel highlight, hit flash, gem glint)
 *  2-4 red   highlight / body / shadow   (large bricks)
 *  5-7 blue  highlight / body / shadow   (rect bricks)
 *  8-9 steel body / shadow               (small bricks)
 * 10 green (poisoned outline)  11 gold (cash outline)  12 cyan (diamond)
 * 13-15 free.
 */
static const uint8_t bg_palette[16] = {
    RGB(0,0,0), RGB(3,3,3),
    RGB(3,1,1), RGB(2,0,0), RGB(1,0,0),
    RGB(1,2,3), RGB(0,1,2), RGB(0,0,1),
    RGB(2,2,2), RGB(1,1,1),
    RGB(0,3,0), RGB(3,2,0), RGB(0,3,3),
    0, 0, 0,
};

/*
 * Sprite palette (palette 1, shared with panel text; design.md section 7
 * "Balls"): 0 transparent / text background, 1 white, 2 light grey, 3 dark
 * grey, then type cores 1/7/5/6 (basic white, heavy magenta, poison green,
 * seeking yellow). 4 and 8-15 are free.
 */
static const uint8_t spr_palette[16] = {
    RGB(0,0,0), RGB(3,3,3), RGB(2,2,2), RGB(1,1,1),
    0,          RGB(0,3,0), RGB(3,3,0), RGB(3,0,3),
    0,0,0,0,0,0,0,0,
};
static uint8_t tilebuf[32];

/*
 * Loading screen: the title image, the name, a progress bar and two rows of
 * bricks. Loading takes well under a second since the tiles are drawn at
 * build time, so the screen stays up for a minimum time (tiles_loading_end)
 * and the bar fills over it.
 */
#define BAR_X     6u
/* Loading screen rows, below the title image (rows 1 .. TITLE_ROWS) */
#define TITLE_Y   1u
#define LOAD_ROW0 (TITLE_Y + title_image_H)
#define BAR_Y     (LOAD_ROW0 + 5u)
#define BAR_W     20u
static uint8_t bar_shown, shown_at;

static void bar_to(uint8_t want)
{
    if (want <= bar_shown) return;
    SMS_setNextTileatXY(BAR_X + bar_shown, BAR_Y);
    for (; bar_shown < want; bar_shown++) SMS_setTile(TILE_BAR_ON | TILE_USE_SPRITE_PALETTE);
}

/* A solid tile of colour c into tilebuf. */
static void solid_tile(uint8_t c)
{
    uint8_t i;
    for (i = 0; i < 32u; i++) tilebuf[i] = (c >> (i & 3u)) & 1u ? 0xFFu : 0x00u;
}

/* Tile-ball dots (gfx.h, tballs.c): a 2x2 dot at each quarter-tile position,
   in white (palette 0 colour 1) and grey (colour 8). */
static void tball_tiles(void)
{
    static const uint8_t colour[2] = { 1u, 8u };
    uint8_t c, t, i;

    for (c = 0; c < 2u; c++) {
        for (t = 0; t < 16u; t++) {
            uint8_t mask = (uint8_t)(0xC0u >> ((t & 3u) * 2u));
            uint8_t row = (uint8_t)((t >> 2) * 2u);
            for (i = 0; i < 32u; i++) tilebuf[i] = 0;
            for (i = 0; i < 4u; i++) {
                uint8_t v = (colour[c] >> i) & 1u ? mask : 0u;
                tilebuf[row * 4u + i] = v;
                tilebuf[(row + 1u) * 4u + i] = v;
            }
            SMS_loadTiles(tilebuf, (uint16_t)((c ? TILE_TBALL_G : TILE_TBALL_W) + t), 32);
        }
    }
}

static void loading_screen(void)
{
    uint8_t x;

    solid_tile(1u);                         /* palette 1: white */
    SMS_loadTiles(tilebuf, TILE_BAR_ON, 32);
    solid_tile(3u);                         /* dark grey */
    SMS_loadTiles(tilebuf, TILE_BAR_OFF, 32);
    title_show(TITLE_Y);
    text_at(9, LOAD_ROW0 + 3u, "BUSTIN' BALLS", TEXT_NORMAL);
    text_at(12, LOAD_ROW0 + 7u, "LOADING", TEXT_NORMAL);  /* the grey font comes later */
    SMS_setNextTileatXY(BAR_X, BAR_Y);
    for (x = 0; x < BAR_W; x++) SMS_setTile(TILE_BAR_OFF | TILE_USE_SPRITE_PALETTE);
    SMS_displayOn();
    shown_at = sound_vblanks;
}

/* Rows of fresh rect bricks framing the title, every fourth one cash. */
static void loading_bricks(void)
{
    uint8_t r, x;

    for (r = 0; r < 2u; r++) {
        SMS_setNextTileatXY(4, LOAD_ROW0 + 1u + r * 8u);
        for (x = 0; x < 12u; x++) {
            uint8_t outline = (uint8_t)(((x + r * 2u) & 3u) == 1u ? 2u : 0u);
            SMS_setTile(gfx_brick_index(4u, 3u, outline));
            SMS_setTile(gfx_brick_index(5u, 3u, outline));
        }
    }
}

void tiles_loading_end(uint8_t min_frames) BB_BANKED
{
    uint8_t t;

    /* keep the screen up for min_frames since it appeared; the bar shows it */
    while ((t = (uint8_t)(sound_vblanks - shown_at)) < min_frames) {
        bar_to((uint8_t)((uint16_t)t * BAR_W / min_frames));
        SMS_waitForVBlank();
    }
    bar_to(BAR_W);
    SMS_waitForVBlank();
    SMS_displayOff();
    SMS_VRAMmemsetW(XYtoADDR(0, 0), 0x0000, 32u * 24u * 2u);
    /* the title image used these tiles and palette 1's free colours */
    SMS_load1bppTiles(devkitSMS_font__tiles__1bpp, TILE_FONT_DIM, 768, 0, 2);
    tball_tiles();
    SMS_loadSpritePalette(spr_palette);
}

void tiles_init(void) BB_BANKED
{
    SMS_autoSetUpTextRenderer();        /* font -> tiles 0..95 */
    /* Text is HUD-only: draw it with palette 1 (sprite palette; colour 1 is
       white, colour 0 black) so the bricks keep all of palette 0. The
       renderer adds this offset to each character code. */
    SMS_configureTextRenderer(TEXT_OFFSET_NORMAL);
    /* The second copy of the font, in grey (sprite palette colour 2) for
       dimmed text, is loaded by tiles_loading_end: the title image uses its
       tiles until then. */
    flash_set_palettes(bg_palette, spr_palette);    /* keeps a RAM copy for flashes */
    SMS_setBackdropColor(0);

    loading_screen();
    tile_data_load();                   /* bricks, balls, icons: bank 3 */
    loading_bricks();
}
