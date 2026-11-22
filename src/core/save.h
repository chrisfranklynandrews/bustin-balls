/*
 * save.h - save games (design.md section 6). Platform-free: the
 * platform stores the bytes (SMS: battery-backed cartridge SRAM).
 *
 * A save slot is SAVE_SLOT_SIZE bytes: magic, format version, sequence
 * number, payload, then a Fletcher-16 checksum (mod-256 sums) over everything before it.
 * All values are written byte by byte, little-endian, so every platform
 * produces the same bytes. The platform keeps two slots and always
 * overwrites the older (or invalid) one; loading takes the newest valid one,
 * so a corrupted or half-written slot falls back to the other.
 *
 * Saved: the prestige state (Meta), the run's persistent state (cash, stage,
 * upgrade levels, balls bought, run diamonds and bricks) and owned balls per
 * type, plus the cached prices, stage values (HP, rewards, PP gain) and
 * prestige modifiers: recomputing those steps through every purchase, level
 * and stage (about 34M T, over 9 s, for a late game on
 * Z80), so they're saved as they are - bit-identical to a recompute by design
 * (economy.h), and the tests check that. Each save also stores fingerprints
 * of the tuning the caches came from (econ_tuning_id, meta_tuning_id): if
 * the tuning has changed since, loading recomputes that side's caches, once
 * and slowly, so a tuning change needs no new format version. Not saved: the bricks of the current
 * stage (a loaded game restarts the stage) and what's cheap to recompute
 * (power, paid rewards).
 */
#ifndef BB_SAVE_H
#define BB_SAVE_H

#include "bb_types.h"
#include "economy.h"
#include "prestige.h"
#include "world.h"

#define SAVE_VERSION   4u      /* 2: mod-256 Fletcher; 3: prestige caches, PP gain; 4: tuning ids */
#define SAVE_SLOT_SIZE 768u      /* 722 used (checked at compile time) */
#define SAVE_SLOTS     2u

/* SaveState.flags */
#define SAVE_BETWEEN_RUNS 0x01u  /* saved in the shop after a prestige, no run going */

/*
 * Packs the game into buf[SAVE_SLOT_SIZE] with sequence number seq.
 */
void save_pack(uint8_t *buf, uint16_t seq, const Meta *m, const Run *r, const World *w,
               uint8_t flags) BB_BANKED;

/* True if buf holds a valid save of this version; its sequence number in *seq. */
bool save_valid(const uint8_t *buf, uint16_t *seq) BB_BANKED;

/*
 * Which slot to load: the newest valid one (sequence numbers compared with
 * wrap-around), or SAVE_SLOTS if neither is valid. *seq gets its sequence.
 */
uint8_t save_newest(const uint8_t *slot0, const uint8_t *slot1, uint16_t *seq) BB_BANKED;

/*
 * Restores a valid save (check with save_valid first): Meta, then the run
 * at its saved stage with the stage's bricks fresh, upgrades, balls, cash
 * and cached prices. Returns the flags. If SAVE_BETWEEN_RUNS is set, the run
 * is a fresh one from the restored Meta (no run was going); the platform
 * reopens the shop.
 */
uint8_t save_unpack(const uint8_t *buf, Meta *m, Run *r, World *w) BB_BANKED;

#endif
