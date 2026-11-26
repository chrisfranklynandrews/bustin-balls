#include "SMSlib.h"
#include "text.h"
#include "gfx.h"

#define TEXT_MAX 24u

static void set_style(uint8_t style)
{
    SMS_configureTextRenderer(style == TEXT_DIM ? TEXT_OFFSET_DIM : TEXT_OFFSET_NORMAL);
}

void text_at(uint8_t x, uint8_t y, const char *s, uint8_t style)
{
    set_style(style);
    SMS_printatXY(x, y, s);
    set_style(TEXT_NORMAL);
}

void text_right(uint8_t x, uint8_t y, uint8_t width, const char *s, uint8_t style)
{
    char buf[TEXT_MAX + 1u];
    uint8_t n = 0, i, pad;

    if (width > TEXT_MAX) width = TEXT_MAX;
    while (s[n] && n < width) n++;
    pad = (uint8_t)(width - n);
    for (i = 0; i < pad; i++) buf[i] = ' ';
    for (; i < width; i++) buf[i] = s[i - pad];
    buf[width] = '\0';
    text_at(x, y, buf, style);
}

void text_blank(uint8_t x, uint8_t y, uint8_t width)
{
    SMS_setNextTileatXY(x, y);
    while (width--) SMS_setTile(TILE_BLANK | TILE_USE_SPRITE_PALETTE);
}

uint8_t text_u16(char *buf, uint16_t v)
{
    /* by repeated subtraction: SDCC's 16-bit / and % cost about 1k T a digit */
    static const uint16_t pow10[4] = { 10000u, 1000u, 100u, 10u };
    uint8_t i = 0, k;

    for (k = 0; k < 4u; k++) {
        char d = '0';
        while (v >= pow10[k]) { v = (uint16_t)(v - pow10[k]); d++; }
        if (i || d != '0') buf[i++] = d;
    }
    buf[i++] = (char)('0' + v);
    buf[i] = '\0';
    return i;
}

void text_u16_right(uint8_t x, uint8_t y, uint8_t width, uint16_t v, uint8_t style)
{
    char buf[6];
    (void)text_u16(buf, v);
    text_right(x, y, width, buf, style);
}
