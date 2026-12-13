#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 0 (see src/spark/Makefile). */
#pragma codeseg BANK0
#pragma constseg BANK0
#endif
#include "economy.h"
#include "levels.h"
#include "stage_table.h"
#include <string.h>

/* ===================== Tuning tables (placeholders) =====================
 * Growth factors are Q4.12: 4096 = x1.0, 4710 = x1.15, 5120 = x1.25.
 */

/* Ball prices: first extra ball of each type, and growth per ball bought. */
static const uint16_t ball_price0[BALL_TYPES]  = { 10u, 150u, 400u, 800u };
static const uint16_t ball_growth[BALL_TYPES]  = { 4915u, 5120u, 5120u, 5120u };   /* 1.20, 1.25 */

/* Upgrade prices per type: first level, and growth per level. */
static const uint16_t upg_price0[UPG_KINDS][BALL_TYPES] = {
    { 25u, 100u, 200u, 300u },     /* speed */
    { 15u,  60u, 120u, 180u },     /* power */
};
static const uint16_t upg_growth[UPG_KINDS] = { 5939u, 5325u };                   /* 1.45, 1.30 */

/* Damage per hit at power level 0. */
static const uint16_t base_power[BALL_TYPES] = { 4u, 12u, 3u, 5u };

/* Stage 1 brick HP and reward per size, and growth per stage.
   Basic does 4: large dies in 1 hit, rect 2, small 4 at stage 1. */
static const uint16_t hp0[BRICK_SIZES]     = { 4u, 8u, 16u };
static const uint16_t reward0[BRICK_SIZES] = { 1u, 2u, 5u };
#define HP_GROWTH      4710u   /* 1.15 per stage */
#define REWARD_GROWTH  4588u   /* 1.12 per stage */
#define CASH_BRICK_MULT 5u     /* cash bricks pay 5x */

/* Speed: base * (8 + level) / 8, i.e. +12.5% of base per level, up to the
   physical cap of 255 units per tick. */
#define SPEED_STEP_DIV 8u

/* ======================================================================== */

/*
 * Every economy big number (cash, prices, HP, rewards, power) is fixed point
 * with ECON_FRAC_BITS fraction bits, so growth compounds properly from small
 * starting values (an integer reward of 1 * 1.12 would truncate back to 1
 * every stage, forever). Display with econ_format().
 */
void econ_fixed(BigNum *out, uint32_t whole) BB_BANKED
{
    bn_from_u32(out, whole);
    bn_shl(out, out, ECON_FRAC_BITS);
}
#define fixed econ_fixed

void econ_mul_fixed(BigNum *r, const BigNum *a, const BigNum *b) BB_BANKED
{
    bn_mul(r, a, b);
    bn_shr(r, r, ECON_FRAC_BITS);
}

void econ_mods_default(RunMods *m) BB_BANKED
{
    uint8_t t;
    for (t = 0; t < BALL_TYPES; t++) econ_fixed(&m->power_mult[t], 1u);
    econ_fixed(&m->cash_mult, 1u);
    m->ball_cap = OWNED_MAX;
    m->unlocked = (uint8_t)((1u << BALL_TYPES) - 1u);
    m->start_stage = 1;
    m->start_balls = 1;
    m->bulk = 3;
}

void econ_format(char *out, const BigNum *a) BB_BANKED
{
    BigNum whole;
    bn_shr(&whole, a, ECON_FRAC_BITS);
    bn_format(out, &whole);
}

void econ_format_hud(char *out, const BigNum *a) BB_BANKED
{
    BigNum whole;
    bn_shr(&whole, a, ECON_FRAC_BITS);
    bn_format_hud(out, &whole);
}

uint8_t econ_speed_for(uint8_t type, uint8_t level) BB_BANKED
{
    uint16_t s = (uint16_t)((uint16_t)ball_base_speed[type] * (uint16_t)(SPEED_STEP_DIV + level) / SPEED_STEP_DIV);
    return s > 255u ? 255u : (uint8_t)s;
}

/* price after n steps of growth from p0: p0 * g^n, truncated at each step */
void econ_grown(BigNum *out, uint16_t p0, uint16_t g, uint16_t n) BB_BANKED
{
    fixed(out, p0);
    while (n--) bn_mul_q12(out, out, g);
}
#define grown econ_grown

static void calc_power(Run *r, uint8_t t)
{
    uint8_t lv = r->level[t][UPG_POWER];
    /* base * (level + 1) * 2^(level / 10): linear, doubling every 10 levels */
    fixed(&r->power[t], (uint32_t)base_power[t] * (uint32_t)(lv + 1u));
    bn_shl(&r->power[t], &r->power[t], (uint16_t)(lv / 10u));
    econ_mul_fixed(&r->power[t], &r->power[t], &r->mods.power_mult[t]);   /* prestige/stars */
}

static void calc_paid(Run *r)
{
    uint8_t s;
    for (s = 0; s < BRICK_SIZES; s++) {
        econ_mul_fixed(&r->reward_paid[s], &r->reward[s], &r->mods.cash_mult);
        bn_mul_q12(&r->reward_paid[s], &r->reward_paid[s], r->pay_scale);
    }
}

/* The stage layout's HP and pay scales (design.md section 3 "Levels"). */
static void calc_level(Run *r)
{
    uint16_t hp_scale;
    uint8_t s;

    level_stage_balance(r->stage, &hp_scale, &r->pay_scale);
    for (s = 0; s < BRICK_SIZES; s++) bn_mul_q12(&r->hp_level[s], &r->hp[s], hp_scale);
}

/* See economy.h. */
uint16_t hp_units_per_hit(const BigNum *damage, const BigNum *max_hp) BB_BANKED
{
    BigNum scaled;
    uint32_t q;

    if (bn_is_zero(max_hp) || bn_cmp(damage, max_hp) >= 0) return HP_FULL;
    bn_shl(&scaled, damage, 16u);           /* damage * 65536 */
    q = bn_div_u32(&scaled, max_hp);        /* < 65536 since damage < max_hp */
    if (q == 0u) return 1u;
    return q > HP_FULL ? HP_FULL : (uint16_t)q;
}

/* Pushes speed and damage-per-hit for type t into the world. */
static void push_type(const Run *r, World *w, uint8_t t)
{
    uint8_t s;

    world_set_speed(w, t, econ_speed_for(t, r->level[t][UPG_SPEED]));
    for (s = 0; s < BRICK_SIZES; s++)
        world_set_damage(w, t, s, hp_units_per_hit(&r->power[t], &r->hp_level[s]));
}

static void push_all(const Run *r, World *w)
{
    uint8_t t;
    for (t = 0; t < BALL_TYPES; t++) push_type(r, w, t);
}

/* Stage values one stage on, to stage `to`. */
static void stage_step(BigNum *hp, BigNum *reward, BigNum *pp, uint16_t to)
{
    uint8_t s;
    for (s = 0; s < BRICK_SIZES; s++) {
        bn_mul_q12(&hp[s], &hp[s], HP_GROWTH);
        bn_mul_q12(&reward[s], &reward[s], REWARD_GROWTH);
    }
    if (to > PRESTIGE_MIN_STAGE) bn_mul_q12(pp, pp, PP_GROWTH);
    else if (to == PRESTIGE_MIN_STAGE) fixed(pp, 1u);
}

/* The closed form, value by value: independent of stage_step, so the tests
   comparing the two (and the table) check something. */
void econ_stage_slow(uint16_t stage, BigNum *hp, BigNum *reward, BigNum *pp) BB_BANKED
{
    uint8_t s;

    for (s = 0; s < BRICK_SIZES; s++) {
        grown(&hp[s], hp0[s], HP_GROWTH, (uint16_t)(stage - 1u));
        grown(&reward[s], reward0[s], REWARD_GROWTH, (uint16_t)(stage - 1u));
    }
    if (stage < PRESTIGE_MIN_STAGE) bn_zero(pp);
    else grown(pp, 1u, PP_GROWTH, (uint16_t)(stage - PRESTIGE_MIN_STAGE));
}

/* Stage values: the nearest ROM checkpoint at or below, then step
   (at most 3 steps up to the table's end, stage_table.h). Bit-identical to
   econ_stage_slow. */
static void calc_stage(Run *r)
{
    uint16_t k = (uint16_t)((uint16_t)(r->stage - 1u) >> STAGE_CKPT_SHIFT);
    uint16_t at;

    if (k >= STAGE_CKPTS) k = STAGE_CKPTS - 1u;
    at = (uint16_t)(1u + (k << STAGE_CKPT_SHIFT));
    stage_table_get((uint8_t)k, r->hp, r->reward, &r->pp_gain);
    while (at < r->stage) stage_step(r->hp, r->reward, &r->pp_gain, ++at);
}

/* Ball prices of type t from scratch: price, last_paid and checkpoints. */
static void calc_ball_price(Run *r, uint8_t t)
{
    uint16_t n;
    BigNum *p = &r->ball_price[t];

    fixed(p, ball_price0[t]);
    bn_zero(&r->last_paid[t]);
    for (n = 0; ; n++) {
        if ((n & ((1u << PRICE_CKPT_SHIFT) - 1u)) == 0u) r->price_ckpt[t][n >> PRICE_CKPT_SHIFT] = *p;
        if (n == r->bought[t]) break;
        r->last_paid[t] = *p;
        bn_mul_q12(p, p, ball_growth[t]);
    }
}

void econ_refresh_light(Run *r, World *w) BB_BANKED
{
    uint8_t t;

    calc_level(r);
    for (t = 0; t < BALL_TYPES; t++) calc_power(r, t);
    calc_paid(r);
    push_all(r, w);
}

void econ_refresh(Run *r, World *w) BB_BANKED
{
    uint8_t t, k;

    /* the slow, cached part (saved as is, save.h), then the cheap part */
    for (t = 0; t < BALL_TYPES; t++) {
        calc_ball_price(r, t);
        for (k = 0; k < UPG_KINDS; k++)
            grown(&r->upg_price[t][k], upg_price0[k][t], upg_growth[k], r->level[t][k]);
    }
    calc_stage(r);
    econ_refresh_light(r, w);
}

void econ_new_run(Run *r, World *w, const RunMods *mods) BB_BANKED
{
    uint8_t t, k;

    if (mods) r->mods = *mods;
    else econ_mods_default(&r->mods);
    if (r->mods.ball_cap > OWNED_MAX) r->mods.ball_cap = OWNED_MAX;
    if (r->mods.start_balls == 0u) r->mods.start_balls = 1;
    if (r->mods.start_stage == 0u) r->mods.start_stage = 1;

    /* everything a save writes is reset, so the bytes don't depend on the
       last run: price checkpoints above the purchases are written only when
       reached, so zero them here */
    memset(r->price_ckpt, 0, sizeof r->price_ckpt);
    bn_zero(&r->cash);
    r->stage = r->mods.start_stage;
    for (t = 0; t < BALL_TYPES; t++) {
        r->bought[t] = 0;
        for (k = 0; k < UPG_KINDS; k++) r->level[t][k] = 0;
    }
    r->diamonds = 0;
    r->bricks_destroyed = 0;

    world_clear_balls(w);
    level_load_stage(&w->field, r->stage);
    world_new_stage(w);
    econ_refresh(r, w);
    world_set_owned(w, BALL_BASIC, r->mods.start_balls);   /* the free one(s) */
}

void econ_collect(Run *r, World *w) BB_BANKED
{
    uint16_t kills[BRICK_SIZES], cash_kills[BRICK_SIZES], diamonds;
    BigNum earned;
    uint8_t s;

    field_collect_kills(&w->field, kills, cash_kills, &diamonds);
    for (s = 0; s < BRICK_SIZES; s++) {
        /* normal pay for every brick, plus (mult - 1) extra for cash bricks */
        uint16_t n = (uint16_t)(kills[s] + cash_kills[s] * (CASH_BRICK_MULT - 1u));
        if (n == 0u) continue;
        r->bricks_destroyed += kills[s];
        if (n == 1u) {
            bn_add(&r->cash, &r->cash, &r->reward_paid[s]);
        } else {
            bn_mul_u16(&earned, &r->reward_paid[s], n);
            bn_add(&r->cash, &r->cash, &earned);
        }
    }
    r->diamonds += diamonds;
}

void econ_next_stage(Run *r, World *w) BB_BANKED
{
    econ_collect(r, w);              /* bank the last bricks of the old stage */
    r->stage++;
    level_load_stage(&w->field, r->stage);
    world_new_stage(w);
    stage_step(r->hp, r->reward, &r->pp_gain, r->stage);
    calc_level(r);
    calc_paid(r);
    push_all(r, w);
}

static uint16_t total_owned(const World *w)
{
    uint8_t t;
    uint16_t n = 0;
    for (t = 0; t < BALL_TYPES; t++) n = (uint16_t)(n + w->owned[t]);
    return n;
}

bool econ_can_buy_ball(const Run *r, const World *w, uint8_t type) BB_BANKED
{
    return ((r->mods.unlocked >> type) & 1u)
        && total_owned(w) < r->mods.ball_cap
        && bn_cmp(&r->cash, &r->ball_price[type]) >= 0;
}

bool econ_buy_ball(Run *r, World *w, uint8_t type) BB_BANKED
{
    if (!econ_can_buy_ball(r, w, type)) return false;
    bn_sub(&r->cash, &r->cash, &r->ball_price[type]);
    r->last_paid[type] = r->ball_price[type];
    r->bought[type]++;
    bn_mul_q12(&r->ball_price[type], &r->ball_price[type], ball_growth[type]);
    if ((r->bought[type] & ((1u << PRICE_CKPT_SHIFT) - 1u)) == 0u)
        r->price_ckpt[type][r->bought[type] >> PRICE_CKPT_SHIFT] = r->ball_price[type];
    (void)world_add_ball(w, type);
    return true;
}

bool econ_can_sell_ball(const Run *r, const World *w, uint8_t type) BB_BANKED
{
    (void)r;
    return w->owned[type] > 0u && total_owned(w) > 1u;
}

void econ_sell_refund(const Run *r, uint8_t type, BigNum *out) BB_BANKED
{
    bn_shr(out, &r->last_paid[type], 1u);       /* zero when nothing was bought */
}

bool econ_sell_ball(Run *r, World *w, uint8_t type) BB_BANKED
{
    BigNum refund;
    uint16_t n;

    if (!econ_can_sell_ball(r, w, type)) return false;
    if (r->bought[type] > 0u) {
        econ_sell_refund(r, type, &refund);
        bn_add(&r->cash, &r->cash, &refund);
        r->ball_price[type] = r->last_paid[type];
        n = --r->bought[type];
        /* last_paid = price after n - 1 purchases, from the checkpoint below it */
        if (n == 0u) {
            bn_zero(&r->last_paid[type]);
        } else {
            n--;
            r->last_paid[type] = r->price_ckpt[type][n >> PRICE_CKPT_SHIFT];
            for (n &= (uint16_t)((1u << PRICE_CKPT_SHIFT) - 1u); n; n--)
                bn_mul_q12(&r->last_paid[type], &r->last_paid[type], ball_growth[type]);
        }
    }
    world_set_owned(w, type, (uint16_t)(w->owned[type] - 1u));
    return true;
}

bool econ_upgrade_maxed(const Run *r, uint8_t type, uint8_t kind) BB_BANKED
{
    uint8_t lv = r->level[type][kind];
    if (lv >= UPG_LEVEL_MAX) return true;
    /* speed is maxed once the next level wouldn't be any faster */
    return kind == UPG_SPEED && econ_speed_for(type, lv) == 255u;
}

bool econ_can_buy_upgrade(const Run *r, uint8_t type, uint8_t kind) BB_BANKED
{
    return ((r->mods.unlocked >> type) & 1u)
        && !econ_upgrade_maxed(r, type, kind)
        && bn_cmp(&r->cash, &r->upg_price[type][kind]) >= 0;
}

bool econ_buy_upgrade(Run *r, World *w, uint8_t type, uint8_t kind) BB_BANKED
{
    if (!econ_can_buy_upgrade(r, type, kind)) return false;
    bn_sub(&r->cash, &r->cash, &r->upg_price[type][kind]);
    r->level[type][kind]++;
    bn_mul_q12(&r->upg_price[type][kind], &r->upg_price[type][kind], upg_growth[kind]);
    if (kind == UPG_POWER) calc_power(r, type);
    push_type(r, w, type);
    return true;
}

uint8_t econ_buy_ball_n(Run *r, World *w, uint8_t type, uint8_t qty) BB_BANKED
{
    uint8_t n = 0;
    while (n < qty && econ_buy_ball(r, w, type)) n++;
    return n;
}

uint8_t econ_buy_upgrade_n(Run *r, World *w, uint8_t type, uint8_t kind, uint8_t qty) BB_BANKED
{
    uint8_t n = 0;
    while (n < qty && econ_buy_upgrade(r, w, type, kind)) n++;
    return n;
}

static uint16_t mix(uint16_t h, uint16_t v)
{
    return (uint16_t)(((uint16_t)(h << 1) | (uint16_t)(h >> 15)) ^ v);
}

static uint16_t mix_n(uint16_t h, const uint16_t *p, uint8_t n)
{
    while (n--) h = mix(h, *p++);
    return h;
}

uint16_t econ_tuning_id(void) BB_BANKED
{
    uint16_t h = 0x4243u;

    h = mix_n(h, ball_price0, BALL_TYPES);
    h = mix_n(h, ball_growth, BALL_TYPES);
    h = mix_n(h, &upg_price0[0][0], UPG_KINDS * BALL_TYPES);
    h = mix_n(h, upg_growth, UPG_KINDS);
    h = mix_n(h, hp0, BRICK_SIZES);
    h = mix_n(h, reward0, BRICK_SIZES);
    h = mix(h, HP_GROWTH);
    h = mix(h, REWARD_GROWTH);
    h = mix(h, PP_GROWTH);
    return mix(h, PRESTIGE_MIN_STAGE);
}

static uint16_t mix_bn(uint16_t h, const BigNum *a)
{
    h = mix(h, (uint16_t)a->m);
    h = mix(h, (uint16_t)(a->m >> 16));
    return mix(h, a->e);
}

uint16_t econ_checksum(const Run *r) BB_BANKED
{
    uint16_t h = 0;
    uint8_t t, k;

    h = mix_bn(h, &r->cash);
    h = mix(h, r->stage);
    for (t = 0; t < BALL_TYPES; t++) {
        h = mix(h, r->bought[t]);
        for (k = 0; k < UPG_KINDS; k++) {
            h = mix(h, r->level[t][k]);
            h = mix_bn(h, &r->upg_price[t][k]);
        }
        h = mix_bn(h, &r->ball_price[t]);
        h = mix_bn(h, &r->power[t]);
    }
    h = mix(h, (uint16_t)r->diamonds);
    h = mix(h, (uint16_t)r->bricks_destroyed);
    return h;
}
