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
 *
 * A storage failure is not the same as an absent or corrupt save: the old
 * payload may still be intact (and write failures leave it intact, by the
 * hardware contract). If the boot read cannot be completed, writes are
 * blocked for the session rather than overwriting that payload. A failed
 * write instead marks the shadow payload dirty and savegame_frame retries
 * it on a later spare frame.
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
/* Failed writes are retried about once a second, on a no-simulation-tick
   frame. The service is synchronous, so this bounds the extra hitch. */
#define SAVE_RETRY_FRAMES 60u

static uint8_t  s_payload[PAYLOAD_SIZE];
static spark_save_result_t s_result;
static uint16_t s_seq;                  /* sequence of the loaded/newest save */
static uint8_t  s_write_retry;          /* frames until the next dirty-write retry */
static bool     s_payload_read;         /* the boot read has been tried */
static bool     s_payload_present;      /* and returned an exact-length payload */

/* Published for the headless check (.noi): the last service results and
   the protective states above. */
uint8_t  g_bb_saveio_query_status;
uint8_t  g_bb_saveio_read_status;
uint8_t  g_bb_saveio_write_status;
uint16_t g_bb_saveio_payload_length;
uint8_t  g_bb_saveio_write_count;
uint8_t  g_bb_saveio_write_failures;
uint8_t  g_bb_saveio_unreadable;
uint8_t  g_bb_saveio_write_dirty;

/* The boot self-check runs before the service read and needs a large save
   buffer. The shadow payload is not live yet, so it doubles as that scratch
   buffer instead of costing another SAVE_SLOT_SIZE bytes of low RAM. */
uint8_t *savegame_boot_scratch(void)
{
    return s_payload;
}

/* Query + read once per boot. The shadow buffer then tracks what the game
   writes; there is no reason to read the service again during the run. */
static bool read_payload(void)
{
    uint8_t status;
    uint16_t length;
    uint8_t tries;

    if (s_payload_read) return s_payload_present;
    s_payload_read = true;
    s_payload_present = false;

    /* One immediate retry rides over a transient query failure. Repeated
       failure means there may be a save we cannot see: block all writes for
       the session rather than replacing it. */
    status = 0u;
    length = 0u;
    for (tries = 0u; tries < 2u; tries++) {
        spark_save_query(&s_result);
        status = s_result.status;
        length = s_result.payload_length;
        g_bb_saveio_query_status = status;
        g_bb_saveio_payload_length = length;
        if ((status & SAVE_STATUS_STORAGE_FAILURE_BIT) == 0u) break;
    }
    if ((status & (SAVE_STATUS_STORAGE_FAILURE_BIT |
                   SAVE_STATUS_INVALID_COMMAND_BIT |
                   SAVE_STATUS_INVALID_ADDRESS_RANGE_BIT)) != 0u) {
        g_bb_saveio_unreadable = 1u;
        return false;
    }
    if ((status & SAVE_STATUS_SAVE_EXISTS_BIT) == 0u) return false;

    /* A wrong length is a corrupt or incompatible payload, not an
       unreadable good one: it is safe to treat it as no save and eventually
       overwrite it. */
    if (length != PAYLOAD_SIZE) return false;

    for (tries = 0u; tries < 2u; tries++) {
        spark_save_read(s_payload, SAVE_BANK, PAYLOAD_SIZE, &s_result);
        status = s_result.status;
        length = s_result.payload_length;
        g_bb_saveio_read_status = status;
        g_bb_saveio_payload_length = length;
        if ((status & SAVE_STATUS_SUCCESS_BIT) != 0u) break;
    }
    if ((status & SAVE_STATUS_SUCCESS_BIT) == 0u) {
        g_bb_saveio_unreadable = 1u;
        return false;
    }

    s_payload_present = true;
    return true;
}

static bool write_payload(void)
{
    uint8_t status;
    uint16_t length;

    if (g_bb_saveio_unreadable) return false;

    spark_save_write(s_payload, SAVE_BANK, PAYLOAD_SIZE, &s_result);
    status = s_result.status;
    length = s_result.payload_length;
    g_bb_saveio_write_status = status;
    g_bb_saveio_payload_length = length;
    if ((status & SAVE_STATUS_SUCCESS_BIT) == 0u) {
        if (g_bb_saveio_write_failures != 0xFFu)
            g_bb_saveio_write_failures = (uint8_t)(g_bb_saveio_write_failures + 1u);
        /* The service leaves the previous stored payload intact on failure.
           Keep this shadow dirty and retry it later. */
        g_bb_saveio_write_dirty = 1u;
        s_write_retry = SAVE_RETRY_FRAMES;
        return false;
    }

    if (g_bb_saveio_write_count != 0xFFu)
        g_bb_saveio_write_count = (uint8_t)(g_bb_saveio_write_count + 1u);
    g_bb_saveio_write_dirty = 0u;
    s_write_retry = 0u;
    s_payload_read = true;
    s_payload_present = true;
    return true;
}

/* Retry a dirty shadow payload. `spare` is a frame with no simulation
   tick, matching the autosave fallback policy. */
void savegame_frame(bool spare)
{
    if (!g_bb_saveio_write_dirty) return;
    if (s_write_retry) {
        s_write_retry--;
        return;
    }
    if (!spare) return;
    (void)write_payload();
}

bool savegame_unreadable(void)
{
    return g_bb_saveio_unreadable != 0u;
}

bool savegame_write_dirty(void)
{
    return g_bb_saveio_write_dirty != 0u;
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
    if (!read_payload() || !save_valid(s_payload, &stored_seq)) {
        /* No valid game is live in the shadow. Keep its slot bytes invalid
           even though the boot self-check used the same buffer as scratch;
           an options write must never resurrect that test image. */
        memset(s_payload, 0, SAVE_SLOT_SIZE);
        put_options();
        return SG_NONE;
    }

    flags = save_unpack(s_payload, &meta, &run, &w);
    s_seq = stored_seq;
    return (flags & SAVE_BETWEEN_RUNS) ? SG_BETWEEN : SG_RUN;
}

void savegame_write(bool between)
{
    if (g_bb_saveio_unreadable) return;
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
    if (g_bb_saveio_unreadable) return;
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
