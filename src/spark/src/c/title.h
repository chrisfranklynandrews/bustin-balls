/*
 * title.h - the Spark loading-screen title (port of src/sms/title.c and
 * the loading screen in src/sms/tiles.c): the title image from
 * assets/title.png, BUSTIN' BALLS, a loading bar, LOADING and two rows
 * of bricks, shown while the boot checks run and held for about two
 * seconds in total. In Spark bank 3 beside its tile data.
 */
#ifndef BB_SPARK_TITLE_H
#define BB_SPARK_TITLE_H

#include "bb_types.h"

/* Draw the loading screen (waits for VBlank for its VRAM writes). Call
 * once at boot, after gfx_init(). */
void title_init(void) __banked;

/* Hold the loading screen for its remaining minimum time, filling the
 * bar, then blank it for the game's first draw. Call after the save and
 * world load, before the main loop. */
void title_hold(void) __banked;

#endif
