/*
 * prestige.h - permanent progress across runs (design.md §1 "Prestige").
 *
 * Prestiging (from stage PRESTIGE_MIN_STAGE) ends the run and pays prestige
 * points (PP) based on the stage reached. PP buy global upgrades in the
 * prestige shop. Diamonds, collected from diamond bricks during runs and
 * banked immediately, unlock ball types and buy per-type stars.
 * Everything here survives prestige; the next run starts with RunMods built
 * from it (meta_mods).
 */
#ifndef BB_PRESTIGE_H
#define BB_PRESTIGE_H

#include "economy.h"

/* Prestige shop */
enum {
    PU_DAMAGE = 0,      /* x1.25 all damage per level */
    PU_CASH,            /* x1.25 cash per level */
    PU_HEADSTART,       /* start at stage 1 + 5 per level */
    PU_START_BALLS,     /* +2 free Basic balls per level */
    PU_CAPACITY,        /* ball cap 50, +25 per level (max 256) */
    PU_BULK,            /* x10, x20, MAX buying (3 levels) */
    PU_COUNT
};

#define BALL_CAP_START 50u
#define BALL_CAP_STEP  25u

typedef struct {
    BigNum   pp;                    /* unspent prestige points (fixed point) */
    BigNum   diamonds;              /* unspent diamonds (fixed point) */
    uint8_t  level[PU_COUNT];
    uint8_t  stars[BALL_TYPES];
    uint8_t  unlocked;              /* bit per ball type; Basic always */
    uint16_t prestiges;             /* runs completed */
    uint16_t best_stage;

    /* Cached, derived from the levels and stars: stepped by one multiply on
       each purchase, bit-identical to meta_refresh (which steps from 0 and
       is slow: about 14,600 T per level on Z80). Saved as they are. */
    BigNum   up_price[PU_COUNT];    /* next prestige upgrade level */
    BigNum   star_price[BALL_TYPES];/* next star */
    BigNum   dmg_mult;              /* x1.25 per PU_DAMAGE level */
    BigNum   cash_mult;             /* x1.25 per PU_CASH level */
    BigNum   star_mult[BALL_TYPES]; /* x1.5 per star */
} Meta;

void     meta_init(Meta *m) BB_BANKED;
/* Recomputes the cached values from the levels and stars (slow): after
   setting levels directly (tests, tools). */
void     meta_refresh(Meta *m) BB_BANKED;

/*
 * PP for ending a run at `stage` (fixed point): 1.1^(stage - 25), 0 below
 * PRESTIGE_MIN_STAGE. Slow (steps from stage 25); a run caches it for its
 * current stage in Run.pp_gain. Exponential on purpose: PP per minute keeps rising
 * until a stage takes ~10% of the run so far, which puts the natural
 * prestige point at the wall (15-30 min in run 1). A quadratic formula made
 * very short runs optimal ("prestige spam", Phase 5 bot).
 */
void     prestige_points(uint16_t stage, BigNum *out) BB_BANKED;

/* Run modifiers for the next run. */
void     meta_mods(const Meta *m, RunMods *out) BB_BANKED;
/* Starts a run with the current permanent bonuses. */
void     meta_start_run(const Meta *m, Run *r, World *w) BB_BANKED;
/* Moves diamonds collected in the run into the bank (call after econ_collect). */
void     meta_bank(Meta *m, Run *r) BB_BANKED;
/* Re-applies permanent bonuses to the run in progress (e.g. after a diamond
   unlock mid-run). Recomputes only what the modifiers change (power, paid
   rewards); prices and stage values stay cached. */
void     meta_reapply(const Meta *m, Run *r, World *w) BB_BANKED;

bool     meta_can_prestige(const Run *r) BB_BANKED;
/*
 * Ends the run: banks PP and diamonds. Returns false (and does nothing) below
 * PRESTIGE_MIN_STAGE. The caller then lets the player spend PP and diamonds
 * and calls meta_start_run, so every purchase (head start, starting balls...)
 * applies to the next run. Run and World are stale until then.
 */
bool     meta_end_run(Meta *m, Run *r, World *w) BB_BANKED;
/* meta_end_run + meta_start_run, with no shopping in between. */
void     meta_prestige(Meta *m, Run *r, World *w) BB_BANKED;

/* Prestige shop */
bool     meta_upgrade_maxed(const Meta *m, uint8_t pu) BB_BANKED;
void     meta_upgrade_price(const Meta *m, uint8_t pu, BigNum *out) BB_BANKED;
bool     meta_buy_upgrade(Meta *m, uint8_t pu) BB_BANKED;

/* Diamond shop */
void     meta_unlock_price(uint8_t type, BigNum *out) BB_BANKED;
bool     meta_buy_unlock(Meta *m, uint8_t type) BB_BANKED;
void     meta_star_price(const Meta *m, uint8_t type, BigNum *out) BB_BANKED;
bool     meta_buy_star(Meta *m, uint8_t type) BB_BANKED;

uint16_t meta_checksum(const Meta *m) BB_BANKED;
/* Fingerprint of the tuning Meta's cached values come from (see
   econ_tuning_id). */
uint16_t meta_tuning_id(void) BB_BANKED;

#endif
