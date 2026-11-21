/*
 * game.h - state shared by the SMS front-end modules (main.c owns it).
 */
#ifndef BB_SMS_GAME_H
#define BB_SMS_GAME_H

#include "world.h"
#include "economy.h"
#include "prestige.h"

extern World w;
extern Run   run;
extern Meta  meta;
extern bool  profiler;      /* debug: CPU profiler colour bands */
extern bool  autobuy;       /* debug: the greedy bot buys for you */

uint16_t game_owned_total(void);
/* Debug cheat: n free balls, cycling through the unlocked types. */
void     game_add_free_balls(uint8_t n);
/* Redraw the whole playfield over the next frames (after a menu). */
void     game_redraw_field(void);

#endif
