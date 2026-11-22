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
#include <string.h>

#define SLOT(i) (&SMS_SRAM[(uint16_t)(i) * SAVE_SLOT_SIZE])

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

void savegame_corrupt_newest(void) BB_BANKED
{
    if (!have_save) return;
    SMS_enableSRAM();
    SLOT(next_slot ^ 1u)[20] ^= 0x5Au;      /* inside the payload: checksum fails */
    SMS_disableSRAM();
    held = true;                /* or the next save would repair it */
}

void savegame_erase(void) BB_BANKED
{
    SMS_enableSRAM();
    memset(SMS_SRAM, 0, SAVE_SLOTS * SAVE_SLOT_SIZE);
    SMS_disableSRAM();
    held = true;                /* or the next save would bring it back */
}
