/*
 * field_build.h - building a stage's field: clear it, add bricks. Banked on
 * SMS (Makefile SMS_BANK1_SRC); see field.h for the field itself.
 */
#ifndef BB_FIELD_BUILD_H
#define BB_FIELD_BUILD_H

#include "field.h"

void field_clear(Field *f) BB_BANKED;
/* False if out of bounds, overlapping another brick, or full. */
bool field_add_brick(Field *f, uint8_t x, uint8_t y, uint8_t size, uint8_t flags) BB_BANKED;

#endif
