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
/* Redraw the whole playfield over the next frames (after a menu). */
void     game_redraw_field(void);

#endif
