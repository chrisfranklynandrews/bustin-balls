/*
 * savegame.c - Spark save games, see savegame.h.
 *
 * Spark's save service stores one payload per Game ID. This platform's
 * payload is one core save slot (SAVE_SLOT_SIZE bytes, the same bytes as on
 * SMS) followed by the 5-byte options block, so a write always replaces
 * both parts together. The options block keeps its SMS format and remains
 * logically separate: RESET GAME invalidates only the slot bytes, and bad
 * or missing options fall back to the defaults.
 *
 * The service is synchronous (spark/save.h). The buffer is in fixed low
 * RAM, so its RAM bank is 0. Reads query first because a read succeeds
 * only when the requested length exactly matches the stored payload.
 */
#include <spark/save.h>

#include "savegame.h"
#include "save.h"
#include "game.h"
#include "sound.h"
#include "flash.h"
#include <string.h>

#define SAVE_BANK 0u                    /* the buffer is in fixed low RAM */
#define OPTS_SIZE 5u
#define PAYLOAD_SIZE (SAVE_SLOT_SIZE + OPTS_SIZE)
#define OPTS_AT SAVE_SLOT_SIZE
/* 'O', 'P', flags (bit 0 sound on, bit 1 screen flashes OFF), volume,
   check byte: the SMS block, byte for byte. */
#define OPTS_CHECK(on, vol) ((uint8_t)(0xA5u ^ (on) ^ (uint8_t)((vol) << 1)))

static uint8_t  s_payload[PAYLOAD_SIZE];
static spark_save_result_t s_result;
static uint16_t s_seq;                  /* sequence of the loaded/newest save */
static bool     s_payload_read;         /* the boot read has been tried */
static bool     s_payload_present;      /* and returned an exact-length payload */

/* Published for the headless check (.noi): the last service results. */
uint8_t  g_bb_saveio_query_status;
uint8_t  g_bb_saveio_read_status;
uint8_t  g_bb_saveio_write_status;
uint16_t g_bb_saveio_payload_length;
uint8_t  g_bb_saveio_write_count;
uint8_t  g_bb_saveio_write_failures;

/* Query + read once per boot. The shadow buffer then tracks what the game
   writes; there is no reason to read the service again during the run. */
static bool read_payload(void)
{
    uint8_t status;
    uint16_t length;

    if (s_payload_read) return s_payload_present;
    s_payload_read = true;
    s_payload_present = false;

    spark_save_query(&s_result);
    status = s_result.status;
    length = s_result.payload_length;
    g_bb_saveio_query_status = status;
    g_bb_saveio_payload_length = length;
    if ((status & SAVE_STATUS_STORAGE_FAILURE_BIT) != 0u) return false;
    if ((status & SAVE_STATUS_SAVE_EXISTS_BIT) == 0u) return false;
    if (length != PAYLOAD_SIZE) return false;

    spark_save_read(s_payload, SAVE_BANK, PAYLOAD_SIZE, &s_result);
    status = s_result.status;
    length = s_result.payload_length;
    g_bb_saveio_read_status = status;
    g_bb_saveio_payload_length = length;
    if ((status & SAVE_STATUS_SUCCESS_BIT) == 0u) return false;

    s_payload_present = true;
    return true;
}

static bool write_payload(void)
{
    uint8_t status;
    uint16_t length;

    spark_save_write(s_payload, SAVE_BANK, PAYLOAD_SIZE, &s_result);
    status = s_result.status;
    length = s_result.payload_length;
    g_bb_saveio_write_status = status;
    g_bb_saveio_payload_length = length;
    if ((status & SAVE_STATUS_SUCCESS_BIT) == 0u) {
        if (g_bb_saveio_write_failures != 0xFFu)
            g_bb_saveio_write_failures = (uint8_t)(g_bb_saveio_write_failures + 1u);
        return false;
    }

    if (g_bb_saveio_write_count != 0xFFu)
        g_bb_saveio_write_count = (uint8_t)(g_bb_saveio_write_count + 1u);
    s_payload_read = true;
    s_payload_present = true;
    return true;
}

static void options_defaults(void)
{
    sound_enabled = true;
    flash_on = true;
    sound_set_volume(SOUND_HIGH);
}

/* Refresh the options bytes in the shadow payload from the live options. */
static void put_options(void)
{
    uint8_t *o = s_payload + OPTS_AT;
    uint8_t on = (uint8_t)((sound_enabled ? 1u : 0u) | (flash_on ? 0u : 2u));

    o[0] = 'O';
    o[1] = 'P';
    o[2] = on;
    o[3] = sound_volume;
    o[4] = OPTS_CHECK(on, sound_volume);
}

/* Apply the shadow payload's options, or the defaults when its options
   block is absent or bad. The game slot's own validity is separate. */
static void apply_options(void)
{
    const uint8_t *o = s_payload + OPTS_AT;
    uint8_t on = o[2];
    uint8_t vol = o[3];

    if (o[0] != 'O' || o[1] != 'P' || on > 3u || vol >= SOUND_LEVELS ||
            o[4] != OPTS_CHECK(on, vol)) {
        options_defaults();
    } else {
        sound_enabled = (on & 1u) != 0u;
        flash_on = (on & 2u) == 0u;
        sound_set_volume(vol);
    }
    put_options();      /* later game writes carry the options now in force */
}

uint8_t savegame_load(void)
{
    uint16_t stored_seq = 0u;
    uint8_t flags;

    s_seq = 0u;
    if (!read_payload() || !save_valid(s_payload, &stored_seq))
        return SG_NONE;

    flags = save_unpack(s_payload, &meta, &run, &w);
    s_seq = stored_seq;
    return (flags & SAVE_BETWEEN_RUNS) ? SG_BETWEEN : SG_RUN;
}

void savegame_write(bool between)
{
    s_seq = (uint16_t)(s_seq + 1u);
    save_pack(s_payload, s_seq, &meta, &run, &w, between ? SAVE_BETWEEN_RUNS : 0u);
    put_options();
    (void)write_payload();
}

void savegame_reset(void)
{
    /* No erase command exists in the service: overwrite the slot part with
       bytes that cannot validate, keeping the options. reset_game() writes
       the new game immediately after this; a power-off in between boots as
       a new game rather than resurrecting the reset one. */
    memset(s_payload, 0, SAVE_SLOT_SIZE);
    put_options();
    (void)write_payload();
    s_seq = 0u;
}

void options_load(void)
{
    (void)read_payload();
    apply_options();    /* absent or bad block: defaults */
}

void options_save(void)
{
    put_options();
    (void)write_payload();
}
