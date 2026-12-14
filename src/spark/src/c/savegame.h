/*
 * savegame.h - Spark save games (step 4 fills this in: one payload holding
 * a single SAVE_SLOT_SIZE slot image plus the 5-byte options block, via
 * spark/save.h - see src/core/save.h "Spark contract"). Until then these
 * are no-op stubs so the menu/panel ports compile against the final API:
 * no save ever loads, writes are dropped, options stay at their defaults.
 */
#ifndef BB_SPARK_SAVEGAME_H
#define BB_SPARK_SAVEGAME_H

#include "bb_types.h"

enum { SG_NONE = 0, SG_RUN, SG_BETWEEN };

/* Restores meta/run/world from the stored payload. SG_NONE: new game. */
uint8_t savegame_load(void);
/* Writes the game (between: saved in the shop after a prestige). */
void savegame_write(bool between);
/* RESET GAME: erases the stored game (options stay). */
void savegame_reset(void);
/* Options block, apart from the game save. */
void options_load(void);
void options_save(void);

#endif
