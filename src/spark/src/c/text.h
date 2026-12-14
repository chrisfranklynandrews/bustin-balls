/*
 * text.h - HUD and menu text on Spark: the boot font in layer 0's tiles
 * 0..255 (white in palette bank 15; dim text is the same glyphs in bank 2,
 * injected grey). All calls write through the VRAM port: VBlank only.
 */
#ifndef BB_SPARK_TEXT_H
#define BB_SPARK_TEXT_H

#include "bb_types.h"

enum { TEXT_NORMAL = 0, TEXT_DIM = 1 };

/* Tilemap attribute byte for a text style (normal: boot font bank 15;
   dim: bank 2, whose palette entry 1 is grey). Shared so the panel and
   menu cannot drift from text_at. */
uint8_t text_style_attr(uint8_t style);

/* Prints s at (x, y) on the foreground layer. */
void    text_at(uint8_t x, uint8_t y, const char *s, uint8_t style);
/* Prints s right-aligned in the `width` columns starting at x (padded with
   spaces on the left; an over-long string keeps its tail, so fixed-width
   numbers keep their least-significant digits). width <= 24. */
void    text_right(uint8_t x, uint8_t y, uint8_t width, const char *s, uint8_t style);
/* Decimal digits of v into buf (NUL-terminated, buf >= 6 chars); returns
   the number of digits. */
uint8_t text_u16(char *buf, uint16_t v);

#endif
