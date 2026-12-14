/*
 * text.c - HUD and menu text on Spark (port of src/sms/text.c semantics).
 * Normal style is the boot font in bank 15 (white); dim is the same
 * glyphs with bank 2 attributes (grey ink, gfx.c palette bank 2).
 */
#include <spark/text.h>

#include "text.h"
#include "gfx.h"

#define TEXT_MAX 24u

uint8_t text_style_attr(uint8_t style)
{
    return (style == TEXT_DIM) ? spark_tile_attributes(GFX_PAL_BANK_DIM, 0u) : (uint8_t)SPARK_TEXT_ATTRIBUTES;
}

void text_at(uint8_t x, uint8_t y, const char *s, uint8_t style)
{
    spark_text_print(SPARK_TEXT_LAYER, x, y, s, text_style_attr(style));
}

void text_right(uint8_t x, uint8_t y, uint8_t width, const char *s, uint8_t style)
{
    char buf[TEXT_MAX + 1u];
    uint8_t len = 0, copy, i, pad, start = 0u;

    if (width > TEXT_MAX) width = TEXT_MAX;
    while (s[len]) len++;
    if (len > width) {
        start = (uint8_t)(len - width);
        copy = width;
        pad = 0u;
    } else {
        copy = len;
        pad = (uint8_t)(width - len);
    }
    for (i = 0u; i < pad; i++) buf[i] = ' ';
    for (i = 0u; i < copy; i++) buf[pad + i] = s[start + i];
    buf[width] = '\0';
    text_at(x, y, buf, style);
}

uint8_t text_u16(char *buf, uint16_t v)
{
    /* by repeated subtraction: SDCC's 16-bit / and % cost about 1k T a digit */
    static const uint16_t pow10[4] = { 10000u, 1000u, 100u, 10u };
    uint8_t i = 0, k;

    for (k = 0u; k < 4u; k++) {
        char d = '0';
        while (v >= pow10[k]) { v = (uint16_t)(v - pow10[k]); d++; }
        if (i || d != '0') buf[i++] = d;
    }
    buf[i++] = (char)('0' + v);
    buf[i] = '\0';
    return i;
}
