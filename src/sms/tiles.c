/*
 * tiles.c - boot-time tile generation (design.md section 3 "Visual
 * language" and section 7 "Balls"). Banked: see tiles.h.
 *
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
#define C_BLACK 0u
#define C_WHITE 1u
#define C_GREEN 10u
#define C_GOLD  11u
#define C_CYAN  12u

/* Highlight, body, shadow per brick size. */
static const uint8_t family[BRICK_SIZES][3] = { { 2u, 3u, 4u }, { 5u, 6u, 7u }, { 1u, 8u, 9u } };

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
static const uint8_t ball_core[BALL_TYPES] = { 1u, 7u, 5u, 6u };

/* Tile parts (order shared with gfx.c): large TL, TR, BL, BR; rect L, R;
   small. Size and pixel offset of each part within its brick. */
static const uint8_t part_size[GFX_PARTS] = {
    BRICK_LARGE, BRICK_LARGE, BRICK_LARGE, BRICK_LARGE, BRICK_RECT, BRICK_RECT, BRICK_SMALL
};
static const uint8_t part_ox[GFX_PARTS] = { 0u, 8u, 0u, 8u, 0u, 8u, 0u };
static const uint8_t part_oy[GFX_PARTS] = { 0u, 0u, 8u, 8u, 0u, 0u, 0u };

/*
 * Crack pixels per size, as 0xYX in brick pixel coordinates, in the order
 * they appear: crack level n (1-3) uses the first crack_count[size][n-1].
 * Generated from the line segments in the brick-art mockup.
 */
static const uint8_t crack_large[] = {
    0x24, 0x35, 0x46, 0x56, 0x67, 0x78, 0x69, 0x6a, 0x5b, 0x5c, 0x88, 0x98, 0xa7, 0xb7,
    0xc7, 0x6c, 0x7d, 0x8d, 0x9e, 0xae, 0xc6, 0xd5, 0xd4, 0xd3, 0x82, 0x83, 0x94, 0x95,
};
static const uint8_t crack_rect[] = {
    0x15, 0x26, 0x37, 0x48, 0x39, 0x3a, 0x2b, 0x2c, 0x57, 0x67, 0x3d, 0x4d, 0x5e, 0x62,
    0x53, 0x54, 0x45,
};
static const uint8_t crack_small[] = { 0x12, 0x23, 0x34, 0x44, 0x53, 0x63, 0x45, 0x56, 0x51, 0x62 };
static const uint8_t *const crack_px[BRICK_SIZES] = { crack_large, crack_rect, crack_small };
static const uint8_t crack_count[BRICK_SIZES][3] = { { 6u, 15u, 28u }, { 4u, 10u, 17u }, { 3u, 6u, 10u } };

/* Diamond gem on a small brick: one bit per pixel (bit x), glint at (3, 3). */
static const uint8_t gem_rows[8] = { 0x00u, 0x08u, 0x1Cu, 0x3Eu, 0x1Cu, 0x08u, 0x00u, 0x00u };

/* Break debris: DEBRIS_POINTS pixels per brick in highlight / body colours
   (the shadows are too dark to see on black). */
#define DEBRIS_POINTS 10u
static const uint8_t debris_t[GFX_DEBRIS_FRAMES] = { 1u, 4u };

enum { KIND_BRICK, KIND_DIAMOND, KIND_FLASH, KIND_DEBRIS };

/* The brick being drawn. */
static uint8_t g_kind, g_size, g_outline, g_frame, g_w, g_h;
static uint16_t crackmap[16];       /* bit x of row y: crack pixel */
static uint8_t tilebuf[32];

static void set_cracks(uint8_t size, uint8_t level)
{
    uint8_t i, n = level ? crack_count[size][level - 1u] : 0u;
    const uint8_t *p = crack_px[size];

    for (i = 0; i < 16u; i++) crackmap[i] = 0;
    for (i = 0; i < n; i++) crackmap[p[i] >> 4] |= (uint16_t)(1u << (p[i] & 15u));
}

static uint8_t debris_px(uint8_t bx, uint8_t by)
{
    uint8_t k, t = debris_t[g_frame];

    for (k = 0; k < DEBRIS_POINTS; k++) {
        uint8_t px = (uint8_t)((uint8_t)(k * 7u + t * (uint8_t)(k % 3u + 1u)) % g_w);
        uint8_t py = (uint8_t)((uint8_t)(k * 5u + t * 2u) % g_h);
        if (px == bx && py == by) return family[g_size][k & 1u];
    }
    return C_BLACK;
}

/* Colour of pixel (bx, by) of the current brick. */
static uint8_t brick_px(uint8_t bx, uint8_t by)
{
    bool side = (bx == 0u || bx == (uint8_t)(g_w - 1u));
    bool tb = (by == 0u || by == (uint8_t)(g_h - 1u));

    if (g_kind == KIND_DEBRIS) return debris_px(bx, by);
    if (side || tb) {
        if (g_outline == 3u) return side ? C_GREEN : C_GOLD;
        if (g_outline == 1u) return C_GREEN;
        if (g_outline == 2u) return C_GOLD;
        return C_BLACK;
    }
    if (g_kind == KIND_FLASH) return C_WHITE;
    if (g_kind == KIND_DIAMOND) {
        if (bx == 3u && by == 3u) return C_WHITE;
        if ((gem_rows[by] >> bx) & 1u) return C_CYAN;
    }
    if ((crackmap[by] >> bx) & 1u) return C_BLACK;
    if (by == 1u || bx == 1u) return family[g_size][0];
    if (by == (uint8_t)(g_h - 2u) || bx == (uint8_t)(g_w - 2u)) return family[g_size][2];
    return family[g_size][1];
}

/* Builds tile `part` of the current brick into tilebuf and uploads it. */
static void emit_part(uint8_t part, uint16_t tile)
{
    uint8_t x, y, c, p;
    uint8_t ox = part_ox[part], oy = part_oy[part];

    g_size = part_size[part];
    g_w = (uint8_t)(brick_w(g_size) * 8u);
    g_h = (uint8_t)(brick_h(g_size) * 8u);
    for (y = 0; y < 8u; y++) {
        uint8_t planes[4] = { 0, 0, 0, 0 };
        for (x = 0; x < 8u; x++) {
            c = brick_px((uint8_t)(ox + x), (uint8_t)(oy + y));
            for (p = 0; p < 4u; p++) planes[p] = (uint8_t)((planes[p] << 1) | ((c >> p) & 1u));
        }
        for (p = 0; p < 4u; p++) tilebuf[y * 4u + p] = planes[p];
    }
    SMS_loadTiles(tilebuf, tile, 32);
}

/*
 * Loading screen (shown by tiles_init while it generates the bricks, about
 * a second or two): the title, a progress bar, and once the brick tiles
 * exist, a row of bricks above and below. Uses only the font, two bar tiles
 * and the brick tiles, so it can stay up while the rest is generated.
 */
#define BAR_X     6u
/* Loading screen rows, below the title image (rows 1 .. TITLE_ROWS) */
#define TITLE_Y   1u
#define LOAD_ROW0 (TITLE_Y + title_image_H)
#define BAR_Y     (LOAD_ROW0 + 5u)
#define BAR_W     20u
#define LOAD_STEPS (GFX_STATES * GFX_PARTS + GFX_PARTS + 1u)   /* see bar_step calls */
static uint8_t load_step, bar_shown;

static void bar_step(void)
{
    uint8_t want;

    if (load_step < LOAD_STEPS) load_step++;
    want = (uint8_t)((uint16_t)load_step * BAR_W / LOAD_STEPS);
    if (want == bar_shown) return;
    SMS_setNextTileatXY(BAR_X + bar_shown, BAR_Y);
    for (; bar_shown < want; bar_shown++) SMS_setTile(TILE_BAR_ON | TILE_USE_SPRITE_PALETTE);
}

/* A solid tile of colour c into tilebuf. */
static void solid_tile(uint8_t c)
{
    uint8_t i;
    for (i = 0; i < 32u; i++) tilebuf[i] = (c >> (i & 3u)) & 1u ? 0xFFu : 0x00u;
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

void tiles_loading_end(void) BB_BANKED
{
    SMS_displayOff();
    SMS_VRAMmemsetW(XYtoADDR(0, 0), 0x0000, 32u * 24u * 2u);
    /* the title image used these tiles and palette 1's free colours */
    SMS_load1bppTiles(devkitSMS_font__tiles__1bpp, TILE_FONT_DIM, 768, 0, 2);
    SMS_loadSpritePalette(spr_palette);
}

static void make_brick_tiles(void)
{
    uint8_t part, state, outline;

    for (state = 0; state < GFX_STATES; state++) {
        /* state 3 = fresh (no cracks) ... 0 = nearly destroyed (level 3) */
        for (part = 0; part < GFX_PARTS; part++) {
            if (part == 0u || part == 4u || part == 6u) set_cracks(part_size[part], (uint8_t)(3u - state));
            for (outline = 0; outline < GFX_OUTLINES; outline++) {
                g_outline = outline;
                g_kind = KIND_BRICK;
                emit_part(part, gfx_brick_index(part, state, outline));
                if (part == 6u) {
                    g_kind = KIND_DIAMOND;
                    emit_part(part, (uint16_t)(TILE_DIAMOND_BASE + outline * GFX_STATES + state));
                }
            }
            bar_step();
        }
    }
    g_outline = 0;
    for (part = 0; part < GFX_PARTS; part++) {
        g_kind = KIND_FLASH;
        emit_part(part, (uint16_t)(TILE_FLASH_BASE + part));
        g_kind = KIND_DEBRIS;
        for (g_frame = 0; g_frame < GFX_DEBRIS_FRAMES; g_frame++)
            emit_part(part, (uint16_t)(TILE_DEBRIS_BASE + g_frame * GFX_PARTS + part));
        bar_step();
    }
}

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

/* 4x4 ball: grey rim, 2x2 core in the type colour. 0 = transparent,
   9 = type colour. */
static const uint8_t ball_px[4][4] = {
    { 0, 2, 2, 0 },
    { 2, 9, 9, 3 },
    { 2, 9, 9, 3 },
    { 0, 3, 3, 0 },
};

/* All ball tiles, uploaded in one go to a constant address (see below). */
static uint8_t ballbuf[BALL_TYPES * 32u];

/* Draws ball `type` at (ox, oy) into a cleared tilebuf. */
static void draw_ball(uint8_t type, uint8_t ox, uint8_t oy)
{
    uint8_t x, y, c;

    for (x = 0; x < 32u; x++) tilebuf[x] = 0;
    for (y = 0; y < 4u; y++) {
        for (x = 0; x < 4u; x++) {
            c = ball_px[y][x];
            if (c == 9u) c = ball_core[type];
            put_px((uint8_t)(ox + x), (uint8_t)(oy + y), c);
        }
    }
}

/* HUD icon: the ball centred in an 8x8 background tile (palette 1); the
   selected variant adds white corner marks as the shop cursor. */
static void make_icon_tile(uint8_t type, bool selected)
{
    static const uint8_t corner[12][2] = {
        {0,0},{1,0},{0,1}, {7,0},{6,0},{7,1}, {0,7},{1,7},{0,6}, {7,7},{6,7},{7,6},
    };
    uint8_t k;

    draw_ball(type, 2u, 2u);
    if (selected)
        for (k = 0; k < 12u; k++) put_px(corner[k][0], corner[k][1], 1u);
}


void tiles_init(void) BB_BANKED
{
    uint8_t t, x;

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
    make_brick_tiles();
    loading_bricks();

    /*
     * Sprites use the second half of tile memory (tile 256 = VRAM 0x2000).
     * One upload to a constant address: SDCC 4.5.24 #16497 miscompiled
     * SMS_loadTiles(buf, 256u + t, 32) (wrong high byte of the address).
     */
    for (t = 0; t < BALL_TYPES; t++) {
        draw_ball(t, 0u, 0u);
        for (x = 0; x < 32u; x++) ballbuf[t * 32u + x] = tilebuf[x];
    }
    SMS_loadTiles(ballbuf, 256, sizeof(ballbuf));

    for (t = 0; t < BALL_TYPES; t++) {
        make_icon_tile(t, false);
        SMS_loadTiles(tilebuf, gfx_icon_tile(t, false) & 0x1FFu, 32);
        make_icon_tile(t, true);
        SMS_loadTiles(tilebuf, gfx_icon_tile(t, true) & 0x1FFu, 32);
    }
    bar_step();
}
