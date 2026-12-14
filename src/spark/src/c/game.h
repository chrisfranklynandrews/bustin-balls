/*
 * game.h - game state shared by the Spark front-end modules (main.c owns
 * it), mirroring src/sms/game.h.
 */
#ifndef BB_SPARK_GAME_H
#define BB_SPARK_GAME_H

#include "world.h"
#include "economy.h"
#include "prestige.h"

extern World w;
extern Run   run;
extern Meta  meta;

uint16_t game_owned_total(void);

/* HUD short names, one table for the panel, menu and glossary. */
extern const char *const bb_type_name[BALL_TYPES];

#endif
