/*
 * menu.h - the pause menu (port of src/sms/menu.h): covers the playfield
 * (24 columns at the field origin, on the main layer) while the game
 * keeps running underneath. Pages (Left/Right): PRESTIGE, UPGRADES
 * (prestige shop, PP), DIAMONDS (unlocks and stars), OPTIONS, GLOSSARY
 * (the abbreviations on screen), HELP (the concept and controls). Up/Down
 * picks an item, A buys or confirms, B closes (Start also closes).
 *
 * Prestiging ends the run inside the menu; the next run starts when the
 * menu closes, so everything bought in between applies to it.
 *
 * Spark split: menu_input/menu_cpu run in the CPU part of the frame,
 * menu_draw (budgeted rows) in VBlank.
 */
#ifndef BB_SPARK_MENU_H
#define BB_SPARK_MENU_H

#include "bb_types.h"

/* Page ids (published for headless checks). */
enum { MENU_PG_PRESTIGE = 0, MENU_PG_UPGRADES, MENU_PG_DIAMONDS,
       MENU_PG_OPTIONS, MENU_PG_GLOSSARY, MENU_PG_HELP, MENU_PAGES };

/* All banked (cartridge bank 1, as SMS bank 2): the menu is the largest
   front-end module and runs at most a few rows a frame. */
bool menu_is_open(void) __banked;
/* True after prestiging, until the menu closes: no run in progress. */
bool menu_between_runs(void) __banked;
uint8_t menu_page(void) __banked;
void menu_open(void) __banked;
void menu_close(void) __banked;
/* At boot: opens the menu on HELP, as on SMS. */
void menu_open_help(void) __banked;
/* Input for one frame (pressed edges). May close the menu. (CPU part.) */
void menu_input(uint16_t pressed) __banked;
/* Live refresh + one slot format per frame. (CPU part.) */
void menu_cpu(void) __banked;
/* Draws up to ROWS_PER_FRAME dirty rows. (VBlank part.) */
void menu_draw(void) __banked;

#endif
