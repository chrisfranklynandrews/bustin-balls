/*
 * flash.h - the prestige palette flash (design.md section 7 "Screen
 * flashes"; the user dropped a stage-clear one): the base
 * palettes are kept in RAM and brightened step by step at the start of
 * VBlank, so a flash needs no tiles or VRAM. Banked (Makefile
 * SMS_BANK2_SRC); flash_on false (OPTIONS) turns flashes off.
 */
#ifndef BB_SMS_FLASH_H
#define BB_SMS_FLASH_H

#include "bb_types.h"

extern bool flash_on;           /* option: screen flashes */
extern bool flash_active;       /* a flash is running: call flash_frame */

/* Loads both palettes and keeps them as the base (tiles_init, at boot). */
void flash_set_palettes(const uint8_t *bg, const uint8_t *spr) BB_BANKED;
/* The fade to white and back, unless the option is off. */
void flash_start(void) BB_BANKED;
/* Once per frame while flash_active, straight after VBlank. */
void flash_frame(void) BB_BANKED;

#endif
