/*
 * savegame.h - SMS save games in battery-backed cartridge SRAM (design.md
 * section 6). Two slots of SAVE_SLOT_SIZE bytes at the start of
 * SRAM; the format and slot rules are in core save.h. Runs rarely, so it
 * lives in a ROM bank (Makefile SMS_BANK2_SRC).
 */
#ifndef BB_SMS_SAVEGAME_H
#define BB_SMS_SAVEGAME_H

#include "bb_types.h"

/* What savegame_load found. */
enum { SG_NONE = 0, SG_RUN, SG_BETWEEN };

/* At boot, after meta_init: restores meta/run/world from the newest valid
   slot. With SG_NONE nothing was loaded and the caller starts a new game. */
uint8_t savegame_load(void) BB_BANKED;
/* Saves the game to the older slot. between: saved in the shop after a
   prestige, with no run going. Does nothing after a debug erase/corrupt. */
void savegame_write(bool between) BB_BANKED;
#ifdef BB_DEBUG                    /* the debug ROM's DEBUG page */
/* Debug: damage the newest slot (the next boot falls back to the other).
   Saving stops until reset, so the damage is still there at the next boot. */
void savegame_corrupt_newest(void) BB_BANKED;
/* Debug: erase both slots (the next boot starts a new game). Saving stops
   until reset. */
void savegame_erase(void) BB_BANKED;
#endif

/* Options page RESET GAME: erases both slots (not the options) and keeps
   saving; the caller starts the new game. */
void savegame_reset(void) BB_BANKED;
/* Sound options in their own SRAM block (defaults if none saved). */
void options_load(void) BB_BANKED;
void options_save(void) BB_BANKED;

#endif
