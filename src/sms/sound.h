/*
 * sound.h - sound effects on the SMS PSG (design.md section 7 "Sound").
 *
 * A small player of our own, not PSGlib: each effect is a short table of
 * pitch/volume steps on one of the four PSG channels (three tone, one
 * noise), with a priority. It runs from the VBlank interrupt, so effects
 * keep playing while the main loop is busy (a save blocks it for about 4
 * frames). The game only posts requests; nothing else touches the PSG.
 *
 * The interrupt can fire with any code bank mapped, so the player and its
 * tables live in bank 0.
 */
#ifndef BB_SMS_SOUND_H
#define BB_SMS_SOUND_H

#include "bb_types.h"

enum {
    SFX_HIT = 0,    /* a brick cracks (or is poisoned) */
    SFX_BREAK,      /* a brick breaks: noise burst */
    SFX_CASH,       /* a cash brick breaks: coin */
    SFX_DIAMOND,    /* a diamond brick breaks: sparkle */
    SFX_STAGE,      /* stage cleared */
    SFX_BUY,        /* bought something */
    SFX_SELL,       /* sold a ball */
    SFX_DENY,       /* can't afford / not allowed */
    SFX_MOVE,       /* cursor moved */
    SFX_PRESTIGE,   /* ended a run for PP */
    SFX_COUNT
};

/* Silences the PSG and hooks the player to the VBlank interrupt. Step
   lengths are in 60 Hz frames; on PAL (pal) the player catches up with an
   extra step every 5th frame, so effects keep their length. */
void sound_init(bool pal);
/* Asks for an effect; it starts at the next VBlank unless its channel is
   playing something of higher priority. Safe to call any time. */
void sound_play(uint8_t sfx);
/* Options (menu OPTIONS page, saved by savegame.c): false silences
   everything; volume is SOUND_LOW..SOUND_HIGH. */
enum { SOUND_LOW = 0, SOUND_MED, SOUND_HIGH, SOUND_LEVELS };
extern volatile bool sound_enabled;
/* VBlanks since sound_init (wraps at 256): the loading screen times itself
   with it. */
extern volatile uint8_t sound_vblanks;
extern uint8_t sound_volume;
void sound_set_volume(uint8_t level);

#endif
