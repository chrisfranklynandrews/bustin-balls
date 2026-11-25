/*
 * imgc - converts a PNG into SMS background tiles (design.md section 7
 * "Loading screen").
 *
 *   imgc in.png out.c name base max_tiles
 *
 * Writes out.c with
 *   const uint8_t  <name>_palette[16];         SMS colours, for palette 1
 *   const uint8_t  <name>_tiles[];             4bpp planar, 32 bytes a tile
 *   const uint16_t <name>_map[];               name-table entries, row by row
 *   const uint16_t <name>_tiles_size;         bytes of tile data
 * and <name>.h next to it, which declares them and has the image size as
 * enum constants (<name>_W, _H in tiles). Prints a summary.
 *
 * The image:
 *   - width and height multiples of 8, at most 32 x 24 tiles;
 *   - colours snap to the SMS's 64 (2 bits per channel); pixels with alpha
 *     below 128 are black;
 *   - palette 1 entries 0-3 are shared with the game's text and the loading
 *     bar (black, white, light grey, dark grey), so the image can use those
 *     plus up to 12 more colours;
 *   - all-black tiles use tile 0 (the font's blank space), and tiles that
 *     repeat (also mirrored or upside down) are stored once.
 * Tiles are numbered from base; more than max_tiles different tiles is an
 * error. Map entries carry the tile number, the flip bits and the palette 1
 * bit, ready for SMS_loadTileMapArea.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO_WIDE
#include "stb_image.h"
#pragma GCC diagnostic pop

#define MAX_TW 32
#define MAX_TH 24
#define MAX_TILES (MAX_TW * MAX_TH)

/* SMSlib name-table bits */
#define FLIP_X 0x0200u
#define FLIP_Y 0x0400u
#define PAL1   0x0800u

typedef struct { uint8_t px[8][8]; } Tile;

static Tile tiles[MAX_TILES];
static unsigned ntiles;
static uint16_t map[MAX_TILES];
static uint8_t pal[16] = { 0x00, 0x3F, 0x2A, 0x15 };   /* black, white, light/dark grey */
static unsigned npal = 4;
static unsigned long off_colour;                       /* pixels not exactly an SMS colour */

static uint8_t snap(uint8_t v)
{
    unsigned q = (v + 42u) / 85u;                      /* 0, 85, 170, 255 */
    if (v != (uint8_t)(q * 85u)) off_colour++;
    return (uint8_t)q;
}

static int colour_index(uint8_t sms, const char *path, int x, int y)
{
    unsigned i;
    for (i = 0; i < npal; i++)
        if (pal[i] == sms) return (int)i;
    if (npal == 16) {
        fprintf(stderr, "%s: more than 16 colours (12 besides black, white and the two greys); "
                        "first extra one at pixel %d,%d\n", path, x, y);
        exit(1);
    }
    pal[npal] = sms;
    return (int)npal++;
}

static int same(const Tile *a, const Tile *b, int fx, int fy)
{
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            if (a->px[y][x] != b->px[fy ? 7 - y : y][fx ? 7 - x : x]) return 0;
    return 1;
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

static int blank(const Tile *t)
{
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            if (t->px[y][x]) return 0;
    return 1;
}

int main(int argc, char **argv)
{
    const char *in, *out, *name;
    unsigned base, max_tiles, tw, th, tx, ty, i;
    int w, h, n, x, y;
    unsigned char *img;
    char tmp[640], hdr[600], *slash;
    FILE *f;

    if (argc != 6) {
        fprintf(stderr, "usage: imgc in.png out.c name base max_tiles\n");
        return 2;
    }
    in = argv[1]; out = argv[2]; name = argv[3];
    base = (unsigned)strtoul(argv[4], NULL, 0);
    max_tiles = (unsigned)strtoul(argv[5], NULL, 0);

    img = stbi_load(in, &w, &h, &n, 4);
    if (!img) { fprintf(stderr, "%s: %s\n", in, stbi_failure_reason()); return 1; }
    if (w % 8 || h % 8 || w / 8 > MAX_TW || h / 8 > MAX_TH) {
        fprintf(stderr, "%s: %dx%d; width and height must be multiples of 8, at most 256x192\n", in, w, h);
        return 1;
    }
    tw = (unsigned)w / 8u; th = (unsigned)h / 8u;

    for (ty = 0; ty < th; ty++) {
        for (tx = 0; tx < tw; tx++) {
            Tile t;
            uint16_t entry = 0;
            int found = 0;
            for (y = 0; y < 8; y++) {
                for (x = 0; x < 8; x++) {
                    int px = (int)tx * 8 + x, py = (int)ty * 8 + y;
                    const unsigned char *p = &img[((size_t)py * (size_t)w + (size_t)px) * 4u];
                    uint8_t sms = 0;
                    if (p[3] >= 128u) sms = (uint8_t)(snap(p[0]) | snap(p[1]) << 2 | snap(p[2]) << 4);
                    t.px[y][x] = (uint8_t)colour_index(sms, in, px, py);
                }
            }
            if (blank(&t)) {
                map[ty * tw + tx] = PAL1;               /* tile 0: blank */
                continue;
            }
            for (i = 0; i < ntiles && !found; i++) {
                int fx, fy;
                for (fy = 0; fy < 2 && !found; fy++)
                    for (fx = 0; fx < 2 && !found; fx++)
                        if (same(&t, &tiles[i], fx, fy)) {
                            entry = (uint16_t)((base + i) | (fx ? FLIP_X : 0u) | (fy ? FLIP_Y : 0u));
                            found = 1;
                        }
            }
            if (!found) {
                tiles[ntiles] = t;
                entry = (uint16_t)(base + ntiles++);
            }
            map[ty * tw + tx] = (uint16_t)(entry | PAL1);
        }
    }
    stbi_image_free(img);
    if (ntiles > max_tiles) {
        fprintf(stderr, "%s: %u different tiles, the loading screen has room for %u "
                        "(blank, repeated and mirrored tiles are free)\n", in, ntiles, max_tiles);
        return 1;
    }
    printf("%s: %ux%u tiles, %u stored (of %u), %u colours", in, tw, th, ntiles, max_tiles, npal);
    if (off_colour) printf(", %lu pixels snapped to the nearest SMS colour", off_colour);
    printf("\n");

    /* header next to out.c */
    snprintf(hdr, sizeof hdr, "%s", out);
    slash = strrchr(hdr, '/');
    snprintf(slash ? slash + 1 : hdr, sizeof hdr - (size_t)(slash ? slash + 1 - hdr : 0), "%s.h", name);

    snprintf(tmp, sizeof tmp, "%s.tmp", hdr);
    if (!(f = fopen(tmp, "wb"))) { fprintf(stderr, "%s: can't write\n", tmp); return 1; }
    fprintf(f, "/* Generated by tools/imgc.c from %s. Do not edit. */\n"
               "#ifndef BB_IMG_%s_H\n#define BB_IMG_%s_H\n\n"
               "#include \"bb_types.h\"\n\n"
               "enum { %s_W = %u, %s_H = %u };     /* in tiles */\n\n"
               "extern const uint8_t  %s_palette[16];\n"
               "extern const uint8_t  %s_tiles[];\n"
               "extern const uint16_t %s_tiles_size;     /* bytes */\n"
               "extern const uint16_t %s_map[%u];\n\n#endif\n",
            in, name, name, name, tw, name, th,
            name, name, name, name, tw * th);
    if (fclose(f) != 0) { fprintf(stderr, "%s: write failed\n", tmp); return 1; }
    /* Only the size is in the header: a new picture of the same size leaves
       it unchanged (date included), so the rest of the game doesn't
       recompile. */
    if (same_file(tmp, hdr)) remove(tmp);
    else {
        remove(hdr);
        if (rename(tmp, hdr) != 0) { fprintf(stderr, "%s: can't rename\n", hdr); return 1; }
    }

    snprintf(tmp, sizeof tmp, "%s.tmp", out);
    if (!(f = fopen(tmp, "wb"))) { fprintf(stderr, "%s: can't write\n", tmp); return 1; }
    fprintf(f, "/* Generated by tools/imgc.c from %s (make). Do not edit: change the PNG. */\n"
               "#include \"%s.h\"\n\n", in, name);
    fprintf(f, "const uint8_t %s_palette[16] = {\n   ", name);
    for (i = 0; i < 16; i++) fprintf(f, " 0x%02X,", i < npal ? pal[i] : 0u);
    fprintf(f, "\n};\n\nconst uint8_t %s_tiles[%u] = {\n", name, ntiles ? ntiles * 32u : 1u);
    if (!ntiles) fprintf(f, "    0\n");
    for (i = 0; i < ntiles; i++) {
        fprintf(f, "   ");
        for (y = 0; y < 8; y++) {
            unsigned plane;
            for (plane = 0; plane < 4; plane++) {
                unsigned bits = 0;
                for (x = 0; x < 8; x++)
                    bits |= ((tiles[i].px[y][x] >> plane) & 1u) << (7 - x);
                fprintf(f, " 0x%02X,", bits);
            }
        }
        fprintf(f, "\n");
    }
    fprintf(f, "};\n\nconst uint16_t %s_tiles_size = %uu;\n", name, ntiles * 32u);
    fprintf(f, "\nconst uint16_t %s_map[%u] = {\n", name, tw * th);
    for (ty = 0; ty < th; ty++) {
        fprintf(f, "   ");
        for (tx = 0; tx < tw; tx++) fprintf(f, " 0x%04X,", map[ty * tw + tx]);
        fprintf(f, "\n");
    }
    fprintf(f, "};\n");
    if (fclose(f) != 0) { fprintf(stderr, "%s: write failed\n", tmp); return 1; }
    remove(out);
    if (rename(tmp, out) != 0) { fprintf(stderr, "%s: can't rename\n", out); return 1; }
    return 0;
}
