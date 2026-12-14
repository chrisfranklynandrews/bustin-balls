/*
 * savegame.h - Spark save games: one save-service payload holding a single
 * SAVE_SLOT_SIZE slot image plus the 5-byte options block, via spark/save.h
 * (see src/core/save.h "Spark contract"). Runs rarely, but stays in the
 * fixed bank: it is small and the boot path calls it before the menu.
 */
#ifndef BB_SPARK_SAVEGAME_H
#define BB_SPARK_SAVEGAME_H

#include "bb_types.h"

enum { SG_NONE = 0, SG_RUN, SG_BETWEEN };

/* Scratch save-slot memory for the boot self-check. Valid only before
   options_load()/savegame_load(); reuses the shadow payload to save low RAM. */
uint8_t *savegame_boot_scratch(void);
/* Restores meta/run/world from the stored payload. SG_NONE: new game. */
uint8_t savegame_load(void);
/* Writes the game (between: saved in the shop after a prestige). Skipped
   while the boot save is unreadable, so an intact old save cannot be
   overwritten by mistake. */
void savegame_write(bool between);
/* RESET GAME: erases the stored game (options stay). */
void savegame_reset(void);
/* Once a frame from the main loop; retries a failed write on spare frames. */
void savegame_frame(bool spare);
/* True when boot storage errors make the old save unsafe to overwrite. */
bool savegame_unreadable(void);
/* True while a write has failed and the shadow payload still needs a retry. */
bool savegame_write_dirty(void);
/* Options block, apart from the game save. */
void options_load(void);
void options_save(void);

#endif
