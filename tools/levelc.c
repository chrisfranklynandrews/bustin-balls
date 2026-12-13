/*
 * levelc.c - level compiler (`make`, design.md section 3 "Levels"): reads
 * the levels/ .txt files and writes src/core/level_data.c, the levels as compact ROM
 * data with their loader. Built with gcc; needs only the core headers.
 *
 * Text format: lines starting with '#' are comments ("# name: ..." names the
 * level). Then exactly GRID_H lines of GRID_W cells:
 *   .        empty
 *   L        large brick (2x2: the same letter in all four cells)
 *   R        rect brick (2x1: two cells side by side)
 *   S        small brick (1x1)
 *   l r s    the same, as cash bricks
 *   D        diamond (a small brick)
 * Bricks are read left to right, top to bottom: the first unclaimed cell of
 * a letter starts a brick, which must find its whole shape in that letter.
 * The bottom LEVEL_FREE_ROWS rows must stay empty (balls spawn there).
 *
 * Usage: levelc out.c level1.txt level2.txt ...  (exit 1 with a message on
 * any error, writing nothing).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "config.h"
#include "field.h"
#include "level_data.h"

/* 254: the stage pool is the levels + 1 procedural layout, counted in a
   uint8_t (levels.c), and 0xFF is LEVEL_FIRST. */
#define MAX_LEVELS 254

static uint8_t blob[MAX_LEVELS][1 + 2 * MAX_BRICKS];
static uint16_t blob_len[MAX_LEVELS];
static char names[MAX_LEVELS][64];

static void set_name(char *dst, const char *src)
{
    size_t i;
    for (i = 0; i + 1u < sizeof names[0] && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

/* Writes s inside a C comment of the generated file: "*" + "/" would end the
   comment early, "/" + "*" fails -Werror=comment, and control characters
   don't belong in source. */
static void put_comment_text(FILE *out, const char *s)
{
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c < 0x20 || c == 0x7F) c = '?';
        fputc(c, out);
        if ((c == '*' && s[1] == '/') || (c == '/' && s[1] == '*')) fputc(' ', out);
    }
}

static int fail(const char *file, int line, const char *msg)
{
    if (line) fprintf(stderr, "%s:%d: %s\n", file, line, msg);
    else fprintf(stderr, "%s: %s\n", file, msg);
    return 1;
}

static int compile(const char *file, int n)
{
    char grid[GRID_H][GRID_W];
    int  gline[GRID_H];
    bool claimed[GRID_H][GRID_W];
    char buf[256];
    int  line = 0, rows = 0, x, y, i, j, count = 0;
    FILE *f = fopen(file, "r");

    if (!f) return fail(file, 0, "can't open");
    names[n][0] = 0;
    while (fgets(buf, sizeof buf, f)) {
        size_t len = strlen(buf);
        line++;
        while (len && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) buf[--len] = 0;
        if (buf[0] == '#') {
            if (strncmp(buf, "# name:", 7) == 0) {
                const char *s = buf + 7;
                while (*s == ' ') s++;
                set_name(names[n], s);
            }
            continue;
        }
        if (len == 0 && rows == 0) continue;            /* blank lines before the grid */
        if (rows >= (int)GRID_H) {
            if (len == 0) continue;                     /* trailing blank lines */
            fclose(f);
            return fail(file, line, "more than GRID_H grid lines");
        }
        if (len != GRID_W) {
            fclose(f);
            snprintf(buf, sizeof buf, "grid line has %d cells, want %u", (int)len, GRID_W);
            return fail(file, line, buf);
        }
        memcpy(grid[rows], buf, GRID_W);
        gline[rows++] = line;
    }
    fclose(f);
    if (rows != (int)GRID_H) {
        snprintf(buf, sizeof buf, "%d grid lines, want %u", rows, GRID_H);
        return fail(file, 0, buf);
    }

    memset(claimed, 0, sizeof claimed);
    blob_len[n] = 1;
    for (y = 0; y < (int)GRID_H; y++) {
        for (x = 0; x < (int)GRID_W; x++) {
            char c = grid[y][x];
            int size, w, h;
            bool cash = false, diamond = false;

            if (c == '.' || claimed[y][x]) continue;
            switch (c) {
            case 'L': size = BRICK_LARGE; break;
            case 'R': size = BRICK_RECT;  break;
            case 'S': size = BRICK_SMALL; break;
            case 'l': size = BRICK_LARGE; cash = true; break;
            case 'r': size = BRICK_RECT;  cash = true; break;
            case 's': size = BRICK_SMALL; cash = true; break;
            case 'D': size = BRICK_SMALL; diamond = true; break;
            default:
                snprintf(buf, sizeof buf, "column %d: unknown cell '%c'", x + 1, c);
                return fail(file, gline[y], buf);
            }
            w = size == BRICK_SMALL ? 1 : 2;
            h = size == BRICK_LARGE ? 2 : 1;
            for (j = 0; j < h; j++)
                for (i = 0; i < w; i++)
                    if (y + j >= (int)GRID_H || x + i >= (int)GRID_W
                        || grid[y + j][x + i] != c || claimed[y + j][x + i]) {
                        snprintf(buf, sizeof buf, "column %d: '%c' doesn't make a whole %dx%d brick",
                                 x + 1, c, w, h);
                        return fail(file, gline[y], buf);
                    }
            if (y + h > (int)(GRID_H - LEVEL_FREE_ROWS)) {
                snprintf(buf, sizeof buf, "column %d: the bottom %u rows must stay empty (balls spawn there)",
                         x + 1, LEVEL_FREE_ROWS);
                return fail(file, gline[y], buf);
            }
            for (j = 0; j < h; j++)
                for (i = 0; i < w; i++) claimed[y + j][x + i] = true;
            if (++count > (int)MAX_BRICKS) return fail(file, 0, "too many bricks");
            blob[n][blob_len[n]++] = (uint8_t)(x | (size << 5));
            blob[n][blob_len[n]++] = (uint8_t)(y | (cash ? 0x20 : 0) | (diamond ? 0x40 : 0));
        }
    }
    if (count == 0) return fail(file, 0, "no bricks");
    blob[n][0] = (uint8_t)count;
    if (!names[n][0]) set_name(names[n], file);
    return 0;
}

int main(int argc, char **argv)
{
    char tmp[512];
    FILE *out;
    int n, levels = argc - 2;
    uint16_t i, sum = 0;

    if (argc < 2) {
        fputs("usage: levelc out.c level.txt...\n", stderr);
        return 1;
    }
    if (levels > MAX_LEVELS) return fail(argv[1], 0, "too many levels");
    for (n = 0; n < levels; n++)
        if (compile(argv[n + 2], n)) return 1;
    for (n = 0; n < levels; n++)                    /* level_data_sum(): see level_data.h */
        for (i = 1; i < blob_len[n]; i = (uint16_t)(i + 2u)) {
            uint8_t a = blob[n][i], b = blob[n][i + 1u];
            uint8_t info = (uint8_t)(BI_ALIVE | (a >> 5) | ((b & 0x20u) ? BI_CASH : 0u) | ((b & 0x40u) ? BI_DIAMOND : 0u));
            sum = LEVEL_SUM_STEP(sum, a & 0x1Fu);
            sum = LEVEL_SUM_STEP(sum, b & 0x1Fu);
            sum = LEVEL_SUM_STEP(sum, info);
        }

    snprintf(tmp, sizeof tmp, "%s.tmp", argv[1]);
    if (!(out = fopen(tmp, "wb"))) return fail(tmp, 0, "can't write");
    fputs("/* Generated by tools/levelc.c from the levels/ .txt files (make). Do not edit:\n"
          "   see level_data.h. Per level: brick count, then 2 bytes per brick:\n"
          "   x | size << 5, y | cash << 5 | diamond << 6. */\n"
          "#ifdef BB_SPARK_BANKED\n"
          "#pragma codeseg BANK2\n"
          "#pragma constseg BANK2\n"
          "#endif\n"
          "#include \"level_data.h\"\n"
          "#include \"field_build.h\"\n\n", out);
    for (n = 0; n < levels; n++) {
        fputs("/* ", out);
        put_comment_text(out, argv[n + 2]);
        fputs(": ", out);
        put_comment_text(out, names[n]);
        fprintf(out, ", %u bricks */\nstatic const uint8_t lv%d[] = {", blob[n][0], n);
        for (i = 0; i < blob_len[n]; i++) fprintf(out, "%s%u,", (i % 16u) ? " " : "\n    ", blob[n][i]);
        fputs("\n};\n", out);
    }
    fprintf(out, "\nstatic const uint8_t * const level_blob[%d] = {", levels ? levels : 1);
    for (n = 0; n < levels; n++) fprintf(out, " lv%d,", n);
    if (!levels) fputs(" 0", out);
    fprintf(out, " };\n\n"
            "uint8_t level_data_count(void) BB_BANKED\n"
            "{\n"
            "    return %du;\n"
            "}\n\n"
            "uint16_t level_data_sum(void) BB_BANKED\n"
            "{\n"
            "    return 0x%04Xu;\n"
            "}\n\n"
            "void level_data_build(Field *f, uint8_t idx) BB_BANKED\n"
            "{\n"
            "    const uint8_t *p = level_blob[idx];\n"
            "    uint8_t n = *p++;\n\n"
            "    field_clear(f);\n"
            "    while (n--) {\n"
            "        uint8_t a = *p++, b = *p++;\n"
            "        (void)field_add_brick(f, (uint8_t)(a & 0x1Fu), (uint8_t)(b & 0x1Fu), (uint8_t)(a >> 5),\n"
            "                              (uint8_t)(((b & 0x20u) ? BI_CASH : 0u) | ((b & 0x40u) ? BI_DIAMOND : 0u)));\n"
            "    }\n"
            "}\n", levels, (unsigned)sum);
    if (fclose(out) != 0) return fail(tmp, 0, "write failed");
    remove(argv[1]);
    if (rename(tmp, argv[1]) != 0) return fail(argv[1], 0, "can't rename the output");
    return 0;
}
