/*
 * tilec - draws the game's tiles at build time (design.md section 3
 * "Visual language", section 7 "Balls" and "Loading screen").
 *
 *   tilec out.c
 *
 * Writes src/sms/tile_data.c: the brick, flash, debris and diamond tiles
 * (VRAM tiles 96..244), the ball sprites and the HUD icons (256..267) as
 * 4bpp planar data, and tile_data_load(), which uploads them (ROM bank 3).
 * Until Phase 10 the SMS drew these pixel by pixel at boot, which took about
 * 12 of the 15 seconds of the loading screen.
 *
 * Colours are indices into the palettes in src/sms/tiles.c: BG palette 0
 * for the bricks, palette 1 (sprites, HUD) for balls and icons. The two
 * files must agree on what each index means.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bb_types.h"
#include "field.h"
#include "world.h"
#include "gfx.h"

/* BG palette 0 indices (tiles.c bg_palette) */
#define C_BLACK 0u
#define C_WHITE 1u
#define C_GREEN 10u
#define C_GOLD  11u
#define C_CYAN  12u

/* Highlight, body, shadow per brick size. */
static const uint8_t family[BRICK_SIZES][3] = { { 2u, 3u, 4u }, { 5u, 6u, 7u }, { 1u, 8u, 9u } };

/* Sprite palette (palette 1) index of each ball type's core: basic white,
   heavy magenta, poison green, seeking yellow (tiles.c spr_palette). */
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

/* Every tile, by VRAM tile number; have[] marks the ones drawn. */
static uint8_t vram[512][32];
static uint8_t have[512];

static void store(uint16_t tile)
{
    if (tile >= 512u || have[tile]) { fprintf(stderr, "tilec: tile %u drawn twice\n", tile); exit(1); }
    memcpy(vram[tile], tilebuf, 32);
    have[tile] = 1;
}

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

/* Draws tile `part` of the current brick as VRAM tile `tile`. */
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
    store(tile);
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
        }
    }
    g_outline = 0;
    for (part = 0; part < GFX_PARTS; part++) {
        g_kind = KIND_FLASH;
        emit_part(part, (uint16_t)(TILE_FLASH_BASE + part));
        g_kind = KIND_DEBRIS;
        for (g_frame = 0; g_frame < GFX_DEBRIS_FRAMES; g_frame++)
            emit_part(part, (uint16_t)(TILE_DEBRIS_BASE + g_frame * GFX_PARTS + part));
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

/* Draws ball `type` at (ox, oy) into a cleared tilebuf. */
static void draw_ball(uint8_t type, uint8_t ox, uint8_t oy)
{
    uint8_t x, y, c;

    memset(tilebuf, 0, sizeof tilebuf);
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

/* Sprites use the second half of tile memory: tile 256 = VRAM 0x2000. */
#define TILE_SPRITE_BASE 256u

static void make_sprite_tiles(void)
{
    uint8_t t;

    for (t = 0; t < BALL_TYPES; t++) {
        draw_ball(t, 0u, 0u);
        store((uint16_t)(TILE_SPRITE_BASE + t));    /* gfx_ball_sprite(t) == t */
    }
    for (t = 0; t < BALL_TYPES; t++) {
        make_icon_tile(t, false);
        store((uint16_t)(TILE_ICON_BASE + t * 2u));
        make_icon_tile(t, true);
        store((uint16_t)(TILE_ICON_BASE + t * 2u + 1u));
    }
}

/* Writes tiles first..last as one array; every one must have been drawn. */
static void write_range(FILE *f, const char *name, uint16_t first, uint16_t last)
{
    uint16_t t;
    unsigned i;

    fprintf(f, "/* tiles %u..%u */\nstatic const uint8_t %s[%u] = {\n", first, last, name,
            (unsigned)(last - first + 1u) * 32u);
    for (t = first; t <= last; t++) {
        if (!have[t]) { fprintf(stderr, "tilec: tile %u missing\n", t); exit(1); }
        fprintf(f, "   ");
        for (i = 0; i < 32u; i++) fprintf(f, " 0x%02X,", vram[t][i]);
        fprintf(f, "\n");
    }
    fprintf(f, "};\n\n");
}

/* true if files a and b exist and have the same bytes */
static int same_file(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int ca, cb, eq = fa && fb;
    while (eq) {
        ca = fgetc(fa); cb = fgetc(fb);
        if (ca != cb) eq = 0;
        else if (ca == EOF) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return eq;
}

int main(int argc, char **argv)
{
    char tmp[600];
    FILE *f;
    uint16_t t, n = 0;
    const uint16_t brick_last = (uint16_t)(TILE_BAR_ON - 1u);
    const uint16_t sprite_last = (uint16_t)(TILE_ICON_BASE + BALL_TYPES * 2u - 1u);

    if (argc != 2) { fprintf(stderr, "usage: tilec out.c\n"); return 2; }
    make_brick_tiles();
    make_sprite_tiles();
    for (t = 0; t < 512u; t++) n = (uint16_t)(n + have[t]);
    if (n != (uint16_t)((brick_last - TILE_BRICK_BASE + 1u) + (sprite_last - TILE_SPRITE_BASE + 1u))) {
        fprintf(stderr, "tilec: %u tiles drawn, not the two ranges exactly (gfx.h layout?)\n", n);
        return 1;
    }

    snprintf(tmp, sizeof tmp, "%s.tmp", argv[1]);
    if (!(f = fopen(tmp, "wb"))) { fprintf(stderr, "%s: can't write\n", tmp); return 1; }
    fprintf(f, "/* Generated by tools/tilec.c (make). Do not edit: change the tool.\n"
               "   Brick, flash, debris and diamond tiles, ball sprites and HUD icons\n"
               "   (VRAM layout in gfx.h), uploaded by tile_data_load(). */\n"
               "#include \"SMSlib.h\"\n#include \"gfx.h\"\n#include \"tile_data.h\"\n\n");
    write_range(f, "bricks", TILE_BRICK_BASE, brick_last);
    write_range(f, "sprites", TILE_SPRITE_BASE, sprite_last);
    fprintf(f, "void tile_data_load(void) BB_BANKED\n{\n"
               "    SMS_loadTiles(bricks, TILE_BRICK_BASE, sizeof bricks);\n"
               "    SMS_loadTiles(sprites, %uu, sizeof sprites);   /* constant: docs/sdcc-bugs #2 */\n"
               "}\n", TILE_SPRITE_BASE);
    if (fclose(f) != 0) { fprintf(stderr, "%s: write failed\n", tmp); return 1; }
    if (same_file(tmp, argv[1])) { remove(tmp); return 0; }
    remove(argv[1]);
    if (rename(tmp, argv[1]) != 0) { fprintf(stderr, "%s: can't rename\n", argv[1]); return 1; }
    printf("tilec: %u tiles, %u bytes\n", n, n * 32u);
    return 0;
}
