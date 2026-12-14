/*
 * sound.c - Spark sound effects, see sound.h. The ten effects from
 * src/sms/sound.c are written as spark/music.h streams on the same
 * channel layout: square channels 0-2 and noise channel 3, one channel
 * per kind of sound, with the same priorities.
 *
 * Conversion notes (SMS Steps -> music streams):
 *  - 60 Hz frame lengths and the volume decay become stream ticks
 *    (speed 1) and instrument fade (sixteenths a frame, 16 per volume
 *    level). spark_music_update() applies the fade on a note's first
 *    frame too, so the instrument volume is lifted by one decay step
 *    (clamped to 15) to keep the SMS start loudness.
 *  - SMS pitch periods become equal-tempered notes (spark_note());
 *    period slides become frequency-value slides at the starting pitch.
 *    libspark applies a slide on the note's first frame, SMS from the
 *    second, so these lead by one frame (inaudible at these lengths).
 *  - The brick-break burst is white noise rate 1 of 4 on the SMS PSG;
 *    on Spark's 16 rates the closest match is preset 5 (6 kHz steps).
 *  - The 4-step SMS noise control (0xE5) is white noise rate 1; the
 *    other effects are all tones.
 *
 * OPTIONS: sound_enabled gates new effects and cuts playing ones (as on
 * SMS); LOW/MED/HIGH map to Flair master volumes 4/8/15 (the SMS
 * attenuation steps 0/3/6 are 0/6/12 dB, i.e. 1, 1/2 and 1/4 amplitude,
 * and Flair's master volume is linear 0..15).
 */
#include <spark/audio.h>
#include <spark/music.h>

#include "sound.h"

/* Spark bank 2: the effect streams and the player calls. The streams live
 * here so the fixed bank keeps only the per-frame call into this bank; the
 * player (fixed bank) reads them while this bank is selected, which the
 * banked call does for the whole of sound_update(). sound_play() likewise
 * reads the stream table in this bank. */
#pragma codeseg BANK2
#pragma constseg BANK2

#define INST(index) SPARK_MUSIC_INSTRUMENT(index)
#define SQ(octave, semitone, length) SPARK_MUSIC_NOTE(spark_note((octave), (semitone)), (length))
#define NOISE(rate, length) SPARK_MUSIC_NOTE((rate), (length))

/* Instrument table for all effects: { attack, decay, sustain, release,
 * volume, fade, sample, sample_note }. Square channels use a full-level
 * envelope (sustain 15) with a short release so key-off does not click;
 * the noise channel has no envelope and uses only volume and fade. */
enum {
    I_HIT = 0,      /* vol 15, fade 64: 4 levels a frame */
    I_BREAK,        /* vol 14, fade 32: 2 levels a frame (noise / deny tail) */
    I_STEADY,       /* vol 13, no fade */
    I_CASH2,        /* vol 15, fade 32 */
    I_TWINKLE,      /* vol 15, fade 48: clamped start, 1 level under SMS */
    I_SOFT_FADE,    /* vol 14, fade 16: 1 level a frame */
    I_SILENT,       /* vol 0 (a silent keyed note, like SMS attenuation 15) */
    I_BUY,          /* vol 13, fade 16 */
    I_DENY,         /* vol 12, no fade */
    I_MOVE,         /* vol 13, fade 64 */
    I_PRESTIGE,     /* vol 14, no fade */
    I_PRESTIGE_END  /* vol 15, fade 16 */
};

static const spark_music_instrument_t s_instruments[] = {
    { 0u, 0u, 15u, 2u, 15u, 64u, 0, 0u },  /* I_HIT */
    { 0u, 0u, 15u, 2u, 14u, 32u, 0, 0u },  /* I_BREAK */
    { 0u, 0u, 15u, 2u, 13u, 0u, 0, 0u },   /* I_STEADY */
    { 0u, 0u, 15u, 2u, 15u, 32u, 0, 0u },  /* I_CASH2 */
    { 0u, 0u, 15u, 2u, 15u, 48u, 0, 0u },  /* I_TWINKLE */
    { 0u, 0u, 15u, 2u, 14u, 16u, 0, 0u },  /* I_SOFT_FADE */
    { 0u, 0u, 15u, 2u, 0u, 0u, 0, 0u },    /* I_SILENT */
    { 0u, 0u, 15u, 2u, 13u, 16u, 0, 0u },  /* I_BUY */
    { 0u, 0u, 15u, 2u, 12u, 0u, 0, 0u },   /* I_DENY */
    { 0u, 0u, 15u, 2u, 13u, 64u, 0, 0u },  /* I_MOVE */
    { 0u, 0u, 15u, 2u, 14u, 0u, 0, 0u },   /* I_PRESTIGE */
    { 0u, 0u, 15u, 2u, 15u, 16u, 0, 0u }   /* I_PRESTIGE_END */
};

/* Effects, in SFX_* order. */
static const uint8_t s_hit[] = {
    INST(I_HIT), SPARK_MUSIC_SLIDE(-42), SQ(5, 4, 3), SPARK_MUSIC_END
};
static const uint8_t s_brk[] = {
    INST(I_BREAK), NOISE(5, 7), SPARK_MUSIC_END
};
static const uint8_t s_cash[] = {
    INST(I_STEADY), SQ(5, 11, 3),
    INST(I_CASH2), SQ(6, 4, 7),
    SPARK_MUSIC_END
};
/* diamond: a high twinkle, each note fading fast (C7 G7 E7 C8) */
static const uint8_t s_diamond[] = {
    INST(I_TWINKLE), SQ(7, 0, 3), SQ(7, 7, 3), SQ(7, 4, 3),
    INST(I_SOFT_FADE), SQ(8, 0, 10),
    SPARK_MUSIC_END
};
/* stage clear: a slower, lower fanfare, ta-ta-taaa (G4 G4 C5 E5 G5) */
static const uint8_t s_stage[] = {
    INST(I_STEADY), SQ(4, 7, 6),
    INST(I_SILENT), SQ(4, 7, 2),
    INST(I_STEADY), SQ(4, 7, 4), SQ(5, 0, 6), SQ(5, 4, 6),
    INST(I_SOFT_FADE), SQ(5, 7, 20),
    SPARK_MUSIC_END
};
static const uint8_t s_buy[] = {
    INST(I_BUY), SPARK_MUSIC_SLIDE(20), SQ(5, 0, 5), SPARK_MUSIC_END
};
static const uint8_t s_sell[] = {
    INST(I_BUY), SPARK_MUSIC_SLIDE(-60), SQ(5, 7, 6), SPARK_MUSIC_END
};
static const uint8_t s_deny[] = {
    INST(I_DENY), SQ(3, 3, 4),
    INST(I_SILENT), SQ(3, 3, 2),
    INST(I_BREAK), SQ(3, 3, 5),
    SPARK_MUSIC_END
};
static const uint8_t s_move[] = {
    INST(I_MOVE), SQ(5, 7, 2), SPARK_MUSIC_END
};
static const uint8_t s_prestige[] = {
    INST(I_PRESTIGE),
    SQ(4, 0, 3), SQ(4, 4, 3), SQ(4, 7, 3), SQ(5, 0, 3), SQ(5, 4, 3), SQ(5, 7, 3),
    INST(I_PRESTIGE_END), SQ(6, 0, 15),
    SPARK_MUSIC_END
};

static const uint8_t *const s_sfx_streams[SFX_COUNT] = {
    s_hit, s_brk, s_cash, s_diamond, s_stage,
    s_buy, s_sell, s_deny, s_move, s_prestige
};

/* Channels 0-2 tone, 3 noise. One channel per kind of sound, so a brick
   hit never cuts off a purchase. */
static const uint8_t s_sfx_chan[SFX_COUNT] = { 0u, 3u, 1u, 1u, 2u, 2u, 2u, 2u, 2u, 2u };
static const uint8_t s_sfx_prio[SFX_COUNT] = { 1u, 1u, 2u, 3u, 3u, 2u, 2u, 2u, 1u, 4u };

/* Flair master volume for SOUND_LOW, SOUND_MED, SOUND_HIGH. */
static const uint8_t s_master_volume[SOUND_LEVELS] = { 4u, 8u, 15u };

bool sound_enabled;
uint8_t sound_volume;

static uint8_t s_master;            /* master volume last written */
static bool s_output_on;            /* sound_enabled at the last sync */
static uint8_t s_prio[4];           /* priority of each channel's effect */

/* Apply the OPTIONS sound switch and volume. Disabling cuts playing
   effects, as the SMS player does at its next step. */
static void sound_output(void)
{
    uint8_t master;

    if (sound_enabled != s_output_on) {
        if (!sound_enabled) spark_music_stop();
        s_output_on = sound_enabled;
    }
    master = sound_enabled ? s_master_volume[sound_volume] : 0u;
    if (master != s_master) {
        s_master = master;
        spark_audio_master_volume(master);
    }
}

void sound_init(void) __banked
{
    uint8_t c;

    /* crt0 does not clear RAM: put the SDK player's state in a known
       state before anything uses it (no music in this build). */
    spark_music_stop();
    spark_audio_on(15u);            /* global enable; sound_output sets level */
    s_master = 15u;
    s_output_on = true;
    for (c = 0u; c < 4u; c++) s_prio[c] = 0u;
    sound_output();                 /* options may already say off / LOW / MED */
}

void sound_update(void) __banked
{
    sound_output();
    spark_music_update();
}

void sound_set_volume(uint8_t level) __banked
{
    if (level >= SOUND_LEVELS) level = SOUND_HIGH;
    sound_volume = level;
    sound_output();
}

void sound_play(uint8_t sfx) __banked
{
    uint8_t c;

    if (sfx >= SFX_COUNT) return;
    sound_output();
    if (!sound_enabled) return;

    c = s_sfx_chan[sfx];
    /* Keep the more important effect when a channel is busy, as on SMS. */
    if (spark_music_sfx_tracks[c].position != 0 && s_sfx_prio[sfx] < s_prio[c]) return;
    s_prio[c] = s_sfx_prio[sfx];
    spark_music_sfx(c, s_sfx_streams[sfx], s_instruments);
}
