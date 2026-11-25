/*
 * panel.h - the side HUD (tile columns 24-31) and the run shop in it.
 *
 * During play the D-pad drives the shop: Up/Down picks a ball type,
 * Left/Right picks BALL / SPD / POW, Button 1 buys (hold to repeat),
 * Button 2 cycles the bulk amount once it's unlocked in the prestige shop.
 */
#ifndef BB_SMS_PANEL_H
#define BB_SMS_PANEL_H

#include "bb_types.h"

void panel_init(void);
/* Refreshes the values (cash, stage, counts...). Big numbers are formatted
   only when they changed; force redraws everything. */
void panel_update(bool force);
/* Shop input for one frame (keys pressed this frame, keys held). */
void panel_input(uint16_t pressed, uint16_t held);
/* Per-frame shop work: carries on bulk buys, redraws the shop rows if needed. */
void panel_frame(void);
/* RESET GAME: cancels a bulk buy in progress, cursor back to the start. */
void panel_reset(void);
/* Prices or availability changed outside the panel (new run, menu purchases,
   bot purchases): recompute the shop rows. */
void panel_shop_dirty(void);
/* A diamond was collected: blink the DIA label (true), or stop a blink and
   show the label (false, when the menu opens). */
void panel_diamond(bool on);

#endif
