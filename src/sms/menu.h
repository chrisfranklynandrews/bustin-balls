/*
 * menu.h - the pause menu: covers the playfield (columns 0-23) while the
 * game keeps running underneath. Pages (Left/Right): PRESTIGE, UPGRADES
 * (prestige shop, PP), DIAMONDS (unlocks and stars), OPTIONS, GLOSSARY
 * (the abbreviations on screen), HELP (the concept and controls), DEBUG. Up/Down picks
 * an item, Button 1 buys or confirms, Button 2 or Pause closes.
 *
 * Prestiging ends the run inside the menu; the next run starts when the
 * menu closes, so everything bought in between applies to it.
 */
#ifndef BB_SMS_MENU_H
#define BB_SMS_MENU_H

#include "bb_types.h"

bool menu_is_open(void) BB_BANKED;
/* True after prestiging, until the menu closes: no run in progress. */
bool menu_between_runs(void) BB_BANKED;
void menu_open(void) BB_BANKED;
void menu_close(void) BB_BANKED;
/* At boot, for a game saved in the shop between runs: opens the menu on
   HELP with no run going, as straight after a prestige. */
void menu_open_between(void) BB_BANKED;
/* At boot (a new game or a saved run): opens the menu on the HELP page. */
void menu_open_help(void) BB_BANKED;
/* Input and incremental drawing for one frame. May close the menu. */
void menu_frame(uint16_t pressed) BB_BANKED;

#endif
