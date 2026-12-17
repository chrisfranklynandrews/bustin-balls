/*
 * panel.h - the side HUD and run shop (port of src/sms/panel.h).
 *
 * Spark split (VRAM writes land only in VBlank, formatting is CPU work):
 * panel_input/panel_frame/panel_update run in the CPU part of the frame
 * (purchases execute, values are compared and formatted into caches, and
 * rows are composed in RAM); panel_draw runs in VBlank and only DMAs the
 * composed shop and HUD rows from those caches.
 *
 * All banked (cartridge bank 1, with the menu): the fixed bank is tight,
 * and a few trampolines a frame cost nothing measurable.
 */
#ifndef BB_SPARK_PANEL_H
#define BB_SPARK_PANEL_H

#include "bb_types.h"

void panel_init(void) __banked;
/* Formats changed HUD values into caches and queues their rows for
   panel_draw. force redraws everything. (CPU part.) */
void panel_update(bool force) __banked;
/* Shop input for one frame (keys pressed this frame, keys held). (CPU.) */
void panel_input(uint16_t pressed, uint16_t held) __banked;
/* Per-frame shop work: carries on bulk buys, one purchase per frame. (CPU.) */
void panel_frame(void) __banked;
/* Prints queued rows: labels (once), the shop rows if dirty, changed HUD
   values. (VBlank part.) */
void panel_draw(void) __banked;
/* RESET GAME: cancels a bulk buy in progress, cursor back to the start. */
void panel_reset(void) __banked;
/* Cancels a bulk buy in progress (menu opened, or the run it was buying
   for is gone): nothing stranded executes later against another run. */
void panel_cancel_pending(void) __banked;
/* Prices or availability changed outside the panel (new run, menu
   purchases): recompute the shop rows at the next panel_update. */
void panel_shop_dirty(void) __banked;
/* Selection, for published state (headless checks). */
uint8_t panel_sel_type(void) __banked;
uint8_t panel_sel_act(void) __banked;
uint8_t panel_bulk_sel(void) __banked;
uint8_t panel_pending(void) __banked;

#endif
