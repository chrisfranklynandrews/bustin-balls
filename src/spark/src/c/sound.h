/*
 * sound.h - sound effects on Spark (step 5 will play these through
 * spark/music.h; for now the player is a stub so the OPTIONS page and
 * the sound_play call sites exist). Mirrors src/sms/sound.h's surface.
 */
#ifndef BB_SPARK_SOUND_H
#define BB_SPARK_SOUND_H

#include "bb_types.h"

enum {
    SFX_HIT = 0,    /* a brick cracks (or is poisoned) */
    SFX_BREAK,      /* a brick breaks */
    SFX_CASH,       /* a cash brick breaks */
    SFX_DIAMOND,    /* a diamond brick breaks */
    SFX_STAGE,      /* stage cleared */
    SFX_BUY,        /* bought something */
    SFX_SELL,       /* sold a ball */
    SFX_DENY,       /* can't afford / not allowed */
    SFX_MOVE,       /* cursor moved */
    SFX_PRESTIGE,   /* ended a run for PP */
    SFX_COUNT
};

/* Asks for an effect (stub until step 5). Safe to call any time. */
void sound_play(uint8_t sfx);
/* Options (menu OPTIONS page): false silences everything; volume is
   SOUND_LOW..SOUND_HIGH. */
enum { SOUND_LOW = 0, SOUND_MED, SOUND_HIGH, SOUND_LEVELS };
extern bool sound_enabled;
extern uint8_t sound_volume;
void sound_set_volume(uint8_t level);

#endif
