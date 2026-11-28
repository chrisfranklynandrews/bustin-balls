/*
 * tballs.h - tile balls (design.md section 7 "Tile balls"): the balls you
 * can't see, shown as 2x2 dots in background tiles. Decoys move like balls
 * and bounce off bricks but do no damage; tracers show each hidden hit
 * arriving at the brick it damages. Display only: the simulation doesn't
 * know about either.
 */
#ifndef BB_SMS_TBALLS_H
#define BB_SMS_TBALLS_H

#include "bb_types.h"

/* sound_vblanks when the main-loop pass began: tile balls stop if a VBlank
   has passed since (the frame is lost). */
extern uint8_t tball_vblank;
/* Once a frame, in the game (not the menu), last in the main loop. draw
   false while the field is being redrawn: the decoys keep moving unseen. */
void tball_frame(bool draw);
/* Forget what's drawn: the field is being redrawn (new stage, menu closed;
   blank false) or covered (menu open; blank true: blank the dots first). */
void tball_reset(bool blank);

#endif
