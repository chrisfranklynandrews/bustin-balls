#include "SMSlib.h"
#include "gfx.h"
#include "world.h"

/*
 * BG palette (SMS colours are 2 bits per channel):
 *  0 black, 1 white,
 *  2-5 red shades   (large bricks, fresh -> nearly destroyed)
 *  6-9 blue shades  (rect bricks)
 * 10-13 grey shades (small bricks)
 * 14 green (poisoned outline), 15 gold (cash outline)
 */
static const uint8_t bg_palette[16] = {
    RGB(0,0,0), RGB(3,3,3),
    RGB(3,1,1), RGB(3,0,0), RGB(2,0,0), RGB(1,0,0),
    RGB(1,1,3), RGB(0,0,3), RGB(0,0,2), RGB(0,0,1),
    RGB(3,3,3), RGB(2,2,2), RGB(1,1,1), RGB(1,1,2),
    RGB(0,3,0), RGB(3,2,0),
};
#define PAL_GREEN 14u
#define PAL_GOLD  15u
static const uint8_t fill_base[BRICK_SIZES] = { 2u, 6u, 10u };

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
static const uint8_t ball_highlight[BALL_TYPES] = { 1u, 7u, 5u, 6u };

/*
 * Brick tile parts: which outer edges of the brick this tile carries.
 * Order: large TL, TR, BL, BR; rect L, R; small.
 */
#define EDGE_T 1u
#define EDGE_B 2u
#define EDGE_L 4u
#define EDGE_R 8u
#define PARTS  7u
static const uint8_t part_edges[PARTS] = {
    EDGE_T | EDGE_L, EDGE_T | EDGE_R, EDGE_B | EDGE_L, EDGE_B | EDGE_R,
    EDGE_T | EDGE_B | EDGE_L, EDGE_T | EDGE_B | EDGE_R,
    EDGE_T | EDGE_B | EDGE_L | EDGE_R,
};
static const uint8_t part_size[PARTS] = {
    BRICK_LARGE, BRICK_LARGE, BRICK_LARGE, BRICK_LARGE, BRICK_RECT, BRICK_RECT, BRICK_SMALL
};

/* Outline variants: 0 plain (black gap), 1 poisoned (green), 2 cash (gold), 3 both
   (sides green, top/bottom gold). */
#define OUTLINES 4u
#define STATES   4u

static uint8_t tilebuf[32];

/* Set pixel (x, y) of the 4bpp planar tile in tilebuf to colour c. */
static void put_px(uint8_t x, uint8_t y, uint8_t c)
{
    uint8_t bit = (uint8_t)(0x80u >> x);
    uint8_t p;
    for (p = 0; p < 4u; p++) {
        uint8_t *row = &tilebuf[y * 4u + p];
        if (c & (1u << p)) *row |= bit;
        else *row &= (uint8_t)~bit;
    }
}

static void make_brick_tile(uint8_t part, uint8_t state, uint8_t outline)
{
    uint8_t edges = part_edges[part];
    uint8_t fill = (uint8_t)(fill_base[part_size[part]] + (3u - state));
    uint8_t side = (outline & 1u) ? PAL_GREEN : PAL_BLACK;     /* left/right edges */
    uint8_t topb = (outline & 2u) ? PAL_GOLD
                 : (outline == 1u) ? PAL_GREEN : PAL_BLACK;    /* top/bottom edges */
    uint8_t x, y, c;

    if (outline == 3u) { side = PAL_GREEN; topb = PAL_GOLD; }
    for (y = 0; y < 8u; y++) {
        for (x = 0; x < 8u; x++) {
            c = fill;
            if ((edges & EDGE_T) && y == 0u) c = topb;
            if ((edges & EDGE_B) && y == 7u) c = topb;
            if ((edges & EDGE_L) && x == 0u) c = side;
            if ((edges & EDGE_R) && x == 7u) c = side;
            put_px(x, y, c);
        }
    }
}

static uint16_t brick_tile_index(uint8_t part, uint8_t state, uint8_t outline)
{
    return (uint16_t)(TILE_BRICK_BASE + ((uint16_t)(outline * STATES + state) * PARTS) + part);
}

/* 4x4 ball in the top-left of an 8x8 sprite tile: grey rim, 2x2 core in the
   type colour. 0 = transparent, 9 = type colour. */
static const uint8_t ball_px[4][4] = {
    { 0, 2, 2, 0 },
    { 2, 9, 9, 3 },
    { 2, 9, 9, 3 },
    { 0, 3, 3, 0 },
};

/* All ball tiles, uploaded in one go to a constant address (see gfx_init). */
static uint8_t ballbuf[BALL_TYPES * 32u];

static void make_ball_tile(uint8_t type)
{
    uint8_t x, y, c;
    for (x = 0; x < 32u; x++) tilebuf[x] = 0;
    for (y = 0; y < 4u; y++) {
        for (x = 0; x < 4u; x++) {
            c = ball_px[y][x];
            if (c == 9u) c = ball_highlight[type];
            put_px(x, y, c);
        }
    }
    for (x = 0; x < 32u; x++) ballbuf[type * 32u + x] = tilebuf[x];
}

/* HUD icon: the ball centred in an 8x8 background tile (palette 1); the
   selected variant adds white corner marks as the shop cursor. */
static void make_icon_tile(uint8_t type, bool selected)
{
    static const uint8_t corner[12][2] = {
        {0,0},{1,0},{0,1}, {7,0},{6,0},{7,1}, {0,7},{1,7},{0,6}, {7,7},{6,7},{7,6},
    };
    uint8_t x, y, c;

    for (x = 0; x < 32u; x++) tilebuf[x] = 0;
    for (y = 0; y < 4u; y++) {
        for (x = 0; x < 4u; x++) {
            c = ball_px[y][x];
            if (c == 9u) c = ball_highlight[type];
            put_px((uint8_t)(x + 2u), (uint8_t)(y + 2u), c);
        }
    }
    if (selected)
        for (x = 0; x < 12u; x++) put_px(corner[x][0], corner[x][1], 1u);
}

/* devkitSMS's built-in font (SMSlib_autotext.c), ASCII 32..127, 1bpp. */
extern const unsigned char devkitSMS_font__tiles__1bpp[768];

void gfx_init(void)
{
    uint8_t part, state, outline, t;

    SMS_autoSetUpTextRenderer();        /* font -> tiles 0..95 */
    /* Text is HUD-only: draw it with palette 1 (sprite palette; colour 1 is
       white, colour 0 black) so the bricks keep all of palette 0. The
       renderer adds this offset to each character code. */
    SMS_configureTextRenderer(TEXT_OFFSET_NORMAL);
    /* Second copy of the font in grey (sprite palette colour 2) for dimmed
       text: unaffordable prices, locked or maxed items. */
    SMS_load1bppTiles(devkitSMS_font__tiles__1bpp, TILE_FONT_DIM, 768, 0, 2);
    SMS_loadBGPalette(bg_palette);
    SMS_loadSpritePalette(spr_palette);
    SMS_setBackdropColor(0);

    for (outline = 0; outline < OUTLINES; outline++)
        for (state = 0; state < STATES; state++)
            for (part = 0; part < PARTS; part++) {
                make_brick_tile(part, state, outline);
                SMS_loadTiles(tilebuf, brick_tile_index(part, state, outline), 32);
            }

    /*
     * Sprites use the second half of tile memory (tile 256 = VRAM 0x2000).
     * One upload to a constant address: SDCC 4.5.24 #16497 miscompiled
     * SMS_loadTiles(buf, 256u + t, 32) (wrong high byte of the address).
     */
    for (t = 0; t < BALL_TYPES; t++) make_ball_tile(t);
    SMS_loadTiles(ballbuf, 256, sizeof(ballbuf));

    for (t = 0; t < BALL_TYPES; t++) {
        make_icon_tile(t, false);
        SMS_loadTiles(tilebuf, gfx_icon_tile(t, false) & 0x1FFu, 32);
        make_icon_tile(t, true);
        SMS_loadTiles(tilebuf, gfx_icon_tile(t, true) & 0x1FFu, 32);
    }
}

uint16_t gfx_icon_tile(uint8_t type, bool selected)
{
    return (uint16_t)((TILE_ICON_BASE + type * 2u + (selected ? 1u : 0u)) | TILE_USE_SPRITE_PALETTE);
}

uint16_t gfx_brick_tile(const Brick *b, uint8_t cx, uint8_t cy)
{
    uint8_t size = b->info & BI_SIZE_MASK;
    uint8_t part;
    uint8_t outline = (uint8_t)(((b->info & BI_POISONED) ? 1u : 0u) | ((b->info & BI_CASH) ? 2u : 0u));

    if (size == BRICK_LARGE) part = (uint8_t)(cy * 2u + cx);
    else if (size == BRICK_RECT) part = (uint8_t)(4u + cx);
    else part = 6u;
    return brick_tile_index(part, BRICK_DAMAGE_STATE(b->hp), outline);
}

uint8_t gfx_ball_sprite(uint8_t type)
{
    return type;
}

void gfx_profile_colour(uint8_t sms_colour)
{
    SMS_setBGPaletteColor(0, sms_colour);
}
