/*
 * text.h - HUD and menu text on SMS. All text uses palette 1 (gfx.h).
 */
#ifndef BB_SMS_TEXT_H
#define BB_SMS_TEXT_H

#include "bb_types.h"

enum { TEXT_NORMAL = 0, TEXT_DIM = 1 };

/* Prints s at (x, y). */
void    text_at(uint8_t x, uint8_t y, const char *s, uint8_t style);
/* Prints s right-aligned in the `width` columns starting at x (padded with
   spaces on the left, cut to width). width <= 24. */
void    text_right(uint8_t x, uint8_t y, uint8_t width, const char *s, uint8_t style);
/* Blanks `width` tiles from (x, y), using palette 1 (so the profiler's
   palette-0 colour bands don't show through menus). */
void    text_blank(uint8_t x, uint8_t y, uint8_t width);
/* Decimal digits of v into buf (NUL-terminated, buf >= 6 chars); returns
   the number of digits. */
uint8_t text_u16(char *buf, uint16_t v);
/* text_right of a decimal number. */
void    text_u16_right(uint8_t x, uint8_t y, uint8_t width, uint16_t v, uint8_t style);

#endif
