/*
 * economy.h - the run economy (design.md §1).
 *
 * Run currency ("cash") is earned by destroying bricks and spent on:
 *   - another ball of a type          (price grows per ball of that type)
 *     Selling one back refunds half of what the last one cost, and the
 *     price steps back to that amount (design.md section 1).
 *   - a speed upgrade for a type      (applies to every ball of that type)
 *   - a power upgrade for a type      (ditto)
 * Every run starts with one free Basic ball. Cash resets on prestige (Phase 5).
 *
 * Prices are defined step by step: price(n+1) = price(n) * growth, truncated.
 * Updating a cached price after each purchase therefore gives exactly the
 * same value as recomputing from scratch (e.g. after loading a save).
 *
 * All tunable numbers live in economy.c's tables (placeholders, tuned with
 * the autoplay bot: `bustinballs-bot`).
 */
#ifndef BB_ECONOMY_H
#define BB_ECONOMY_H

#include "bb_types.h"
#include "bignum.h"
#include "world.h"

enum { UPG_SPEED = 0, UPG_POWER = 1, UPG_KINDS = 2 };

/* Fraction bits in every economy big number (see economy.c). */
#define ECON_FRAC_BITS 16u

/* Levels are uint8_t; 255 means maxed. Speed also maxes out at the physical
   speed limit (balls must stay under one cell per tick). */
#define UPG_LEVEL_MAX 255u

/*
 * Modifiers from permanent progress, fixed for the length of a run.
 * prestige.c builds them from Meta; NULL / econ_mods_default() = no bonuses,
 * everything unlocked, cap OWNED_MAX (what the tests and tools use).
 */
typedef struct {
    BigNum   power_mult[BALL_TYPES];  /* fixed point, 1.0 = no bonus */
    BigNum   cash_mult;               /* fixed point */
    uint16_t ball_cap;                /* max owned balls (<= OWNED_MAX) */
    uint8_t  unlocked;                /* bit per ball type that can be bought */
    uint16_t start_stage;
    uint8_t  start_balls;             /* free Basic balls at run start (>= 1) */
    uint8_t  bulk;                    /* 0: x1 only, 1: x10, 2: x20, 3: MAX (UI) */
} RunMods;

void econ_mods_default(RunMods *m) BB_BANKED;

/* Ball prices are cached every PRICE_CKPT_STEP purchases, so selling can
   step a price back without recomputing it from the first ball. */
#define PRICE_CKPT_SHIFT 4u
#define PRICE_CKPTS      ((OWNED_MAX >> PRICE_CKPT_SHIFT) + 1u)

/*
 * Prestige tuning that stage values depend on: PP for prestiging at stage s
 * is 1.1^(s - PRESTIGE_MIN_STAGE) (prestige.h), cached per stage in
 * Run.pp_gain and in the ROM stage table. Changing either needs
 * `make stage-table` (the tests say so). The rest of the prestige tuning is
 * in prestige.c.
 */
#define PRESTIGE_MIN_STAGE 25u
#define PP_GROWTH          4506u    /* x1.1 per stage (Q4.12) */

typedef struct {
    RunMods  mods;
    BigNum   cash;
    uint16_t stage;                              /* 1-based */
    uint8_t  level[BALL_TYPES][UPG_KINDS];
    uint16_t bought[BALL_TYPES];                 /* balls bought this run (free one not counted) */

    /* Cached, derived from the above (econ_refresh recomputes them all). */
    BigNum   ball_price[BALL_TYPES];             /* price of the next ball */
    BigNum   last_paid[BALL_TYPES];              /* price of the last ball bought (0 if none) */
    BigNum   price_ckpt[BALL_TYPES][PRICE_CKPTS];/* ball price after 16k purchases */
    BigNum   upg_price[BALL_TYPES][UPG_KINDS];   /* price of the next level */
    BigNum   power[BALL_TYPES];                  /* damage per hit */
    BigNum   hp[BRICK_SIZES];                    /* full HP of a brick this stage */
    BigNum   reward[BRICK_SIZES];                /* base cash per brick this stage */
    BigNum   reward_paid[BRICK_SIZES];           /* reward * cash_mult * pay_scale (what's paid) */
    BigNum   pp_gain;                            /* PP for prestiging at this stage */
    /* This stage's layout (level_stage_balance): brick HP after its HP scale
       (what damage is measured against) and its pay scale. Not saved. */
    BigNum   hp_level[BRICK_SIZES];
    uint16_t pay_scale;

    uint32_t diamonds;                           /* collected this run (spent in Phase 5) */
    uint32_t bricks_destroyed;
} Run;

/* New run: no cash, start stage, free Basic ball(s), layout loaded.
   mods may be NULL (no bonuses). */
void econ_new_run(Run *r, World *w, const RunMods *mods) BB_BANKED;

/* Folds destroyed bricks into cash/diamonds. Call a few times per second. */
void econ_collect(Run *r, World *w) BB_BANKED;

/* Call when the field is empty: next stage, new layout, tougher bricks. */
void econ_next_stage(Run *r, World *w) BB_BANKED;

bool econ_can_buy_ball(const Run *r, const World *w, uint8_t type) BB_BANKED;
bool econ_buy_ball(Run *r, World *w, uint8_t type) BB_BANKED;
/*
 * Selling: needs a ball of that type and at least one other ball (a run
 * never ends up with no balls). Bought balls go first: the refund is half of
 * last_paid and the price steps back to it. A free ball (the starting
 * Basics) refunds nothing. Selling costs up to 15 big-number multiplies to
 * step last_paid back (about 200k T on Z80 at worst).
 */
bool econ_can_sell_ball(const Run *r, const World *w, uint8_t type) BB_BANKED;
bool econ_sell_ball(Run *r, World *w, uint8_t type) BB_BANKED;
/* What selling a ball of that type would refund now. */
void econ_sell_refund(const Run *r, uint8_t type, BigNum *out) BB_BANKED;
bool econ_upgrade_maxed(const Run *r, uint8_t type, uint8_t kind) BB_BANKED;
bool econ_can_buy_upgrade(const Run *r, uint8_t type, uint8_t kind) BB_BANKED;
bool econ_buy_upgrade(Run *r, World *w, uint8_t type, uint8_t kind) BB_BANKED;

/* Buys up to `qty` of the same thing (1, 10, 20; 255 = as many as possible).
   Returns how many were bought. Each one is a normal single purchase, so a
   bulk buy costs exactly the sum of the individual prices. */
uint8_t econ_buy_ball_n(Run *r, World *w, uint8_t type, uint8_t qty) BB_BANKED;
uint8_t econ_buy_upgrade_n(Run *r, World *w, uint8_t type, uint8_t kind, uint8_t qty) BB_BANKED;

/*
 * Converts big-number damage against a brick's full HP into HP units per hit
 * (field.h): round(damage / max_hp * 65536), clamped to 1..HP_FULL. 1 unit
 * minimum means every hit makes progress (slightly generous); HP_FULL means
 * one-hit kill. Slow (big-number division): on stage change / upgrade only.
 */
uint16_t hp_units_per_hit(const BigNum *damage, const BigNum *max_hp) BB_BANKED;

/* Fixed-point helpers shared with prestige.c */
void econ_fixed(BigNum *out, uint32_t whole) BB_BANKED;
/* out = p0 * g^n (g in Q4.12), truncated at each step */
void econ_grown(BigNum *out, uint16_t p0, uint16_t g, uint16_t n) BB_BANKED;
/*
 * Stage values for a stage, stepped from stage 1: brick HP and rewards per
 * size, and the PP for prestiging there (1.1^(stage - 25), 0 below
 * PRESTIGE_MIN_STAGE). The definition the ROM table (stage_table.c) is
 * generated from and checked against, and Run caches. Slow (about 14,600 T
 * per step and value); the game uses the table and steps the cache.
 */
void econ_stage_slow(uint16_t stage, BigNum *hp, BigNum *reward, BigNum *pp) BB_BANKED;
/* r = a * b for two fixed-point values */
void econ_mul_fixed(BigNum *r, const BigNum *a, const BigNum *b) BB_BANKED;

/* Formats an economy big number (cash, price...) for display, dropping the
   fraction: out must hold BN_FMT_LEN chars. */
void econ_format(char *out, const BigNum *a) BB_BANKED;
/* Same, in the HUD format (bn_format_hud): out must hold BN_HUD_LEN chars. */
void econ_format_hud(char *out, const BigNum *a) BB_BANKED;

/* Ball speed (units per tick) for a type at an upgrade level. */
uint8_t econ_speed_for(uint8_t type, uint8_t level) BB_BANKED;

/* Recomputes every cached value from the persistent state and pushes speed
   and damage into the world. Slow: steps through every price and stage (a
   late game is ~30M T on Z80), so loading restores the cached prices and HP
   instead and calls econ_refresh_light. */
void econ_refresh(Run *r, World *w) BB_BANKED;
/* Recomputes only what's cheap from the cached prices and stage values
   (power, paid rewards) and pushes speed and damage into the world. */
void econ_refresh_light(Run *r, World *w) BB_BANKED;

/* Order-sensitive digest of the run state, for PC-vs-Z80 cross-checks. */
uint16_t econ_checksum(const Run *r) BB_BANKED;
/*
 * Fingerprint of the tuning that Run's cached values come from (prices and
 * stage values). Saves store it; a different one at load means the tuning
 * changed since, and the caches are recomputed (save.h).
 */
uint16_t econ_tuning_id(void) BB_BANKED;

#endif
