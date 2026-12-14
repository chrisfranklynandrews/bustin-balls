/*
 * sound.h - sound effects on Spark, played through spark/music.h effect
 * streams. Mirrors src/sms/sound.h's surface: the game posts effects with
 * sound_play(), OPTIONS sets enable and volume, and main calls
 * sound_update() once a frame to advance the player.
 */
#ifndef BB_SPARK_SOUND_H
#define BB_SPARK_SOUND_H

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

/* These live in Spark bank 2 (see sound.c); the streams are read by the
 * fixed-bank player while that bank is selected for the call. */

/* Silence every channel and hook the player up. Call once, after _DATA is
 * zeroed and before the options are loaded (sound_set_volume applies the
 * restored setting). */
void sound_init(void) __banked;
/* Advance the player one frame and keep the master volume in step with
 * the OPTIONS settings. Call once a frame. */
void sound_update(void) __banked;
/* Asks for an effect; it starts within this frame unless its channel is
 * playing something of higher priority. Safe to call any time. */
void sound_play(uint8_t sfx) __banked;
/* Options (menu OPTIONS page, saved by savegame.c): false silences
   everything; volume is SOUND_LOW..SOUND_HIGH. */
enum { SOUND_LOW = 0, SOUND_MED, SOUND_HIGH, SOUND_LEVELS };
extern bool sound_enabled;
extern uint8_t sound_volume;
void sound_set_volume(uint8_t level) __banked;

#endif
