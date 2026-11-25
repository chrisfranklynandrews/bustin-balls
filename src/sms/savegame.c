/*
 * savegame.c - SMS save games, see savegame.h.
 *
 * SMSlib maps SRAM into slot 2 (0x8000-0xBFFF) while enabled. Banked code
 * runs from slot 1 and fixed code from bank 0, so nothing executing is
 * hidden by it. SRAM is enabled only for the copy in or out: packing and
 * unpacking (the slow part, recomputing prices) work on a RAM buffer.
 */
#include "SMSlib.h"
#include "savegame.h"
#include "save.h"
#include "game.h"
#include "sound.h"
#include "flash.h"
#include <string.h>

#define SLOT(i) (&SMS_SRAM[(uint16_t)(i) * SAVE_SLOT_SIZE])
/* Options, after the slots and separate from them, so resetting the game
   keeps them: 'O', 'P', flags (bit 0 sound on, bit 1 screen flashes OFF, so
   older blocks read as flashes on), volume, check byte. */
#define OPTS (&SMS_SRAM[(uint16_t)SAVE_SLOTS * SAVE_SLOT_SIZE])
#define OPTS_CHECK(on, vol) ((uint8_t)(0xA5u ^ (on) ^ (uint8_t)((vol) << 1)))

static uint8_t  buf[SAVE_SLOT_SIZE];
static uint16_t seq;            /* sequence number of the newest save */
static uint8_t  next_slot;      /* the older (or invalid) slot: written next */
static bool     have_save;
static bool     held;           /* debug erase/corrupt: no writes until reset */

uint8_t savegame_load(void) BB_BANKED
{
    uint8_t s;

    SMS_enableSRAM();
    s = save_newest(SLOT(0), SLOT(1), &seq);
    if (s < SAVE_SLOTS) memcpy(buf, SLOT(s), SAVE_SLOT_SIZE);
    SMS_disableSRAM();

    if (s >= SAVE_SLOTS) {
        have_save = false;
        next_slot = 0;
        seq = 0;
        return SG_NONE;
    }
    have_save = true;
    next_slot = (uint8_t)(s ^ 1u);
    return (save_unpack(buf, &meta, &run, &w) & SAVE_BETWEEN_RUNS) ? SG_BETWEEN : SG_RUN;
}

void savegame_write(bool between) BB_BANKED
{
    if (held) return;
    seq++;
    save_pack(buf, seq, &meta, &run, &w, between ? SAVE_BETWEEN_RUNS : 0u);
    SMS_enableSRAM();
    memcpy(SLOT(next_slot), buf, SAVE_SLOT_SIZE);
    SMS_disableSRAM();
    have_save = true;
    next_slot ^= 1u;
}

#ifdef BB_DEBUG
void savegame_corrupt_newest(void) BB_BANKED
{
    if (!have_save) return;
    SMS_enableSRAM();
    SLOT(next_slot ^ 1u)[20] ^= 0x5Au;      /* inside the payload: checksum fails */
    SMS_disableSRAM();
    held = true;                /* or the next save would repair it */
}
#endif

void savegame_reset(void) BB_BANKED
{
    SMS_enableSRAM();
    memset(SMS_SRAM, 0, SAVE_SLOTS * SAVE_SLOT_SIZE);
    SMS_disableSRAM();
    have_save = false;
    held = false;
    next_slot = 0;
    seq = 0;
}

void options_load(void) BB_BANKED
{
    uint8_t *o;
    uint8_t on, vol;

    SMS_enableSRAM();
    o = OPTS;
    on = o[2];
    vol = o[3];
    if (o[0] != 'O' || o[1] != 'P' || on > 3u || vol >= SOUND_LEVELS || o[4] != OPTS_CHECK(on, vol)) {
        on = 1u;                            /* none saved yet: defaults */
        vol = SOUND_HIGH;
    }
    SMS_disableSRAM();
    sound_enabled = (on & 1u) != 0u;
    flash_on = (on & 2u) == 0u;
    sound_set_volume(vol);
}

void options_save(void) BB_BANKED
{
    uint8_t *o;
    uint8_t on = (uint8_t)((sound_enabled ? 1u : 0u) | (flash_on ? 0u : 2u));

    SMS_enableSRAM();
    o = OPTS;
    o[0] = 'O';
    o[1] = 'P';
    o[2] = on;
    o[3] = sound_volume;
    o[4] = OPTS_CHECK(on, sound_volume);
    SMS_disableSRAM();
}

#ifdef BB_DEBUG
void savegame_erase(void) BB_BANKED
{
    savegame_reset();
    held = true;                /* or the next save would bring it back */
}
#endif
