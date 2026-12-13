#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 1 (see src/spark/Makefile). */
#pragma codeseg BANK1
#pragma constseg BANK1
#endif
#include "prestige.h"

/* ===================== Tuning tables (placeholders) =====================
 * Prices are whole PP / diamonds; growth is Q4.12 (4096 = x1.0).
 */
static const uint16_t pu_price0[PU_COUNT] = { 1u, 1u, 5u, 2u, 3u, 5u };
static const uint16_t pu_growth[PU_COUNT] = { 6554u, 6554u, 8192u, 7373u, 8192u, 20480u };
                                         /* x1.6   x1.6   x2.0   x1.8   x2.0   x5.0 */
static const uint8_t  pu_max[PU_COUNT]    = { 255u, 255u, 20u, 20u, 9u, 3u };

#define DAMAGE_PER_LEVEL 5120u   /* x1.25 */
#define CASH_PER_LEVEL   5120u   /* x1.25 */
#define HEADSTART_STEP   5u      /* stages per level */
#define START_BALLS_STEP 2u

/* Diamond shop */
static const uint16_t unlock_price[BALL_TYPES] = { 0u, 25u, 75u, 150u };
#define STAR_PRICE0   25u
#define STAR_GROWTH   6144u      /* x1.5 per star */
#define STAR_EFFECT   6144u      /* x1.5 damage per star */
#define STAR_MAX      255u
/* PRESTIGE_MIN_STAGE and PP_GROWTH (the PP formula) are in economy.h: stage
   values cache the PP gain per stage. */

/* ======================================================================== */

void meta_init(Meta *m) BB_BANKED
{
    uint8_t i;

    bn_zero(&m->pp);
    bn_zero(&m->diamonds);
    for (i = 0; i < PU_COUNT; i++) m->level[i] = 0;
    for (i = 0; i < BALL_TYPES; i++) m->stars[i] = 0;
    m->unlocked = (uint8_t)(1u << BALL_BASIC);
    m->prestiges = 0;
    m->best_stage = 0;
    meta_refresh(m);
}

void meta_refresh(Meta *m) BB_BANKED
{
    uint8_t i;

    for (i = 0; i < PU_COUNT; i++) econ_grown(&m->up_price[i], pu_price0[i], pu_growth[i], m->level[i]);
    for (i = 0; i < BALL_TYPES; i++) {
        econ_grown(&m->star_price[i], STAR_PRICE0, STAR_GROWTH, m->stars[i]);
        econ_grown(&m->star_mult[i], 1u, STAR_EFFECT, m->stars[i]);
    }
    econ_grown(&m->dmg_mult, 1u, DAMAGE_PER_LEVEL, m->level[PU_DAMAGE]);
    econ_grown(&m->cash_mult, 1u, CASH_PER_LEVEL, m->level[PU_CASH]);
}

void prestige_points(uint16_t stage, BigNum *out) BB_BANKED
{
    if (stage < PRESTIGE_MIN_STAGE) bn_zero(out);
    else econ_grown(out, 1u, PP_GROWTH, (uint16_t)(stage - PRESTIGE_MIN_STAGE));
}

void meta_mods(const Meta *m, RunMods *out) BB_BANKED
{
    uint16_t cap;
    uint8_t t;

    for (t = 0; t < BALL_TYPES; t++) econ_mul_fixed(&out->power_mult[t], &m->dmg_mult, &m->star_mult[t]);
    out->cash_mult = m->cash_mult;
    cap = (uint16_t)(BALL_CAP_START + (uint16_t)m->level[PU_CAPACITY] * BALL_CAP_STEP);
    out->ball_cap = cap > OWNED_MAX ? OWNED_MAX : cap;
    out->unlocked = m->unlocked;
    out->start_stage = (uint16_t)(1u + (uint16_t)m->level[PU_HEADSTART] * HEADSTART_STEP);
    out->start_balls = (uint8_t)(1u + m->level[PU_START_BALLS] * START_BALLS_STEP);
    out->bulk = m->level[PU_BULK];
}

void meta_start_run(const Meta *m, Run *r, World *w) BB_BANKED
{
    RunMods mods;
    meta_mods(m, &mods);
    econ_new_run(r, w, &mods);
}

void meta_reapply(const Meta *m, Run *r, World *w) BB_BANKED
{
    uint16_t start = r->mods.start_stage;   /* the run already started */
    meta_mods(m, &r->mods);
    r->mods.start_stage = start;
    /* only power and paid rewards depend on the modifiers; a full
       econ_refresh steps every price and stage (seconds late in a run) */
    econ_refresh_light(r, w);
}

void meta_bank(Meta *m, Run *r) BB_BANKED
{
    if (r->diamonds) {
        BigNum d;
        econ_fixed(&d, r->diamonds);
        bn_add(&m->diamonds, &m->diamonds, &d);
        r->diamonds = 0;
    }
}

bool meta_can_prestige(const Run *r) BB_BANKED
{
    return r->stage >= PRESTIGE_MIN_STAGE;
}

bool meta_end_run(Meta *m, Run *r, World *w) BB_BANKED
{
    if (!meta_can_prestige(r)) return false;
    econ_collect(r, w);
    meta_bank(m, r);
    bn_add(&m->pp, &m->pp, &r->pp_gain);
    if (r->stage > m->best_stage) m->best_stage = r->stage;
    m->prestiges++;
    return true;
}

void meta_prestige(Meta *m, Run *r, World *w) BB_BANKED
{
    if (meta_end_run(m, r, w)) meta_start_run(m, r, w);
}

bool meta_upgrade_maxed(const Meta *m, uint8_t pu) BB_BANKED
{
    if (m->level[pu] >= pu_max[pu]) return true;
    /* capacity stops being useful once it reaches OWNED_MAX */
    return pu == PU_CAPACITY
        && BALL_CAP_START + (uint16_t)m->level[pu] * BALL_CAP_STEP >= OWNED_MAX;
}

void meta_upgrade_price(const Meta *m, uint8_t pu, BigNum *out) BB_BANKED
{
    *out = m->up_price[pu];
}

bool meta_buy_upgrade(Meta *m, uint8_t pu) BB_BANKED
{
    BigNum price;

    if (meta_upgrade_maxed(m, pu)) return false;
    meta_upgrade_price(m, pu, &price);
    if (bn_cmp(&m->pp, &price) < 0) return false;
    bn_sub(&m->pp, &m->pp, &price);
    m->level[pu]++;
    /* step the cached values one level, as meta_refresh would */
    bn_mul_q12(&m->up_price[pu], &m->up_price[pu], pu_growth[pu]);
    if (pu == PU_DAMAGE) bn_mul_q12(&m->dmg_mult, &m->dmg_mult, DAMAGE_PER_LEVEL);
    if (pu == PU_CASH) bn_mul_q12(&m->cash_mult, &m->cash_mult, CASH_PER_LEVEL);
    return true;
}

void meta_unlock_price(uint8_t type, BigNum *out) BB_BANKED
{
    econ_fixed(out, unlock_price[type]);
}

bool meta_buy_unlock(Meta *m, uint8_t type) BB_BANKED
{
    BigNum price;

    if ((m->unlocked >> type) & 1u) return false;
    meta_unlock_price(type, &price);
    if (bn_cmp(&m->diamonds, &price) < 0) return false;
    bn_sub(&m->diamonds, &m->diamonds, &price);
    m->unlocked |= (uint8_t)(1u << type);
    return true;
}

void meta_star_price(const Meta *m, uint8_t type, BigNum *out) BB_BANKED
{
    *out = m->star_price[type];
}

bool meta_buy_star(Meta *m, uint8_t type) BB_BANKED
{
    BigNum price;

    if (!((m->unlocked >> type) & 1u) || m->stars[type] >= STAR_MAX) return false;
    meta_star_price(m, type, &price);
    if (bn_cmp(&m->diamonds, &price) < 0) return false;
    bn_sub(&m->diamonds, &m->diamonds, &price);
    m->stars[type]++;
    bn_mul_q12(&m->star_price[type], &m->star_price[type], STAR_GROWTH);
    bn_mul_q12(&m->star_mult[type], &m->star_mult[type], STAR_EFFECT);
    return true;
}

static uint16_t mix(uint16_t h, uint16_t v)
{
    return (uint16_t)(((uint16_t)(h << 1) | (uint16_t)(h >> 15)) ^ v);
}

uint16_t meta_tuning_id(void) BB_BANKED
{
    uint16_t h = 0x5050u;
    uint8_t i;

    for (i = 0; i < PU_COUNT; i++) h = mix(mix(h, pu_price0[i]), pu_growth[i]);
    h = mix(h, DAMAGE_PER_LEVEL);
    h = mix(h, CASH_PER_LEVEL);
    h = mix(h, STAR_PRICE0);
    h = mix(h, STAR_GROWTH);
    return mix(h, STAR_EFFECT);
}

uint16_t meta_checksum(const Meta *m) BB_BANKED
{
    uint16_t h = 0;
    uint8_t i;

    h = mix(h, (uint16_t)m->pp.m); h = mix(h, (uint16_t)(m->pp.m >> 16)); h = mix(h, m->pp.e);
    h = mix(h, (uint16_t)m->diamonds.m); h = mix(h, (uint16_t)(m->diamonds.m >> 16)); h = mix(h, m->diamonds.e);
    for (i = 0; i < PU_COUNT; i++) h = mix(h, m->level[i]);
    for (i = 0; i < BALL_TYPES; i++) h = mix(h, m->stars[i]);
    h = mix(h, m->unlocked);
    h = mix(h, m->prestiges);
    h = mix(h, m->best_stage);
    return h;
}
