/*
 * save.c - save games, see save.h. Runs only when saving or loading, so it
 * lives in a ROM bank on SMS (Makefile SMS_BANK2_SRC).
 */
#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 1 (see src/spark/Makefile). */
#pragma codeseg BANK1
#pragma constseg BANK1
#endif
#include "save.h"
#include "levels.h"
#include <string.h>

#define MAGIC0 'B'
#define MAGIC1 'B'
#define HEADER 6u                               /* magic x2, version, 0, seq */
#define TUNING_BYTES 4u                         /* econ and meta tuning ids */
#define SUM_AT (SAVE_SLOT_SIZE - 2u)            /* checksum position */

/* Payload size, for the room check below. */
#define BN_BYTES 6u
#define META_BYTES (2u * BN_BYTES + PU_COUNT + BALL_TYPES + 1u + 2u + 2u \
                    + BN_BYTES * (PU_COUNT + 2u * BALL_TYPES + 2u))
#define RUN_BYTES  (1u + 2u + 2u + BN_BYTES + BALL_TYPES * UPG_KINDS + BALL_TYPES * 2u + 4u + 4u \
                    + BALL_TYPES * 2u)
/* Cached values that are slow to recompute (see save.h). */
#define CACHE_BYTES (BN_BYTES * (2u * BRICK_SIZES + 1u + BALL_TYPES * (2u + PRICE_CKPTS + UPG_KINDS)))
_Static_assert(HEADER + TUNING_BYTES + META_BYTES + RUN_BYTES + CACHE_BYTES <= SUM_AT, "save slot too small");

/* ---- byte writer / reader (little-endian) ---- */
static uint8_t *wp;
static const uint8_t *rp;

static void put8(uint8_t v)   { *wp++ = v; }
static void put16(uint16_t v) { put8((uint8_t)v); put8((uint8_t)(v >> 8)); }
static void put32(uint32_t v) { put16((uint16_t)v); put16((uint16_t)(v >> 16)); }
static void put_bn(const BigNum *a) { put32(a->m); put16(a->e); }

static uint8_t get8(void)   { return *rp++; }
static uint16_t get16(void) { uint16_t lo = get8(); return (uint16_t)(lo | (uint16_t)((uint16_t)get8() << 8)); }
static uint32_t get32(void) { uint32_t lo = get16(); return lo | ((uint32_t)get16() << 16); }
static void get_bn(BigNum *a) { a->m = get32(); a->e = get16(); }

/*
 * Fletcher-16 with mod-256 sums over n bytes. Not the classic mod-255 one:
 * that treats 0x00 and 0xFF as the same byte, the typical way SRAM fails,
 * and its compares cost about 400 T a byte on Z80. Mod-256 catches every
 * single-byte change and is a plain 8-bit add.
 */
static uint16_t fletcher(const uint8_t *p, uint16_t n)
{
    uint8_t s1 = 0, s2 = 0;
    const uint8_t *end = p + n;

    while (p != end) {
        s1 = (uint8_t)(s1 + *p++);
        s2 = (uint8_t)(s2 + s1);
    }
    return (uint16_t)(((uint16_t)s2 << 8) | s1);
}

/* The cached prices and stage values, in one fixed order. */
static void put_cache(const Run *r)
{
    uint8_t i, k;

    for (i = 0; i < BRICK_SIZES; i++) { put_bn(&r->hp[i]); put_bn(&r->reward[i]); }
    put_bn(&r->pp_gain);
    for (i = 0; i < BALL_TYPES; i++) {
        put_bn(&r->ball_price[i]);
        put_bn(&r->last_paid[i]);
        for (k = 0; k < PRICE_CKPTS; k++) put_bn(&r->price_ckpt[i][k]);
        for (k = 0; k < UPG_KINDS; k++) put_bn(&r->upg_price[i][k]);
    }
}

static void get_cache(Run *r)
{
    uint8_t i, k;

    for (i = 0; i < BRICK_SIZES; i++) { get_bn(&r->hp[i]); get_bn(&r->reward[i]); }
    get_bn(&r->pp_gain);
    for (i = 0; i < BALL_TYPES; i++) {
        get_bn(&r->ball_price[i]);
        get_bn(&r->last_paid[i]);
        for (k = 0; k < PRICE_CKPTS; k++) get_bn(&r->price_ckpt[i][k]);
        for (k = 0; k < UPG_KINDS; k++) get_bn(&r->upg_price[i][k]);
    }
}

void save_pack(uint8_t *buf, uint16_t seq, const Meta *m, const Run *r, const World *w,
               uint8_t flags) BB_BANKED
{
    uint16_t sum;
    uint8_t i, k;

    memset(buf, 0, SAVE_SLOT_SIZE);
    wp = buf;
    put8(MAGIC0);
    put8(MAGIC1);
    put8(SAVE_VERSION);
    put8(0);
    put16(seq);

    put16(econ_tuning_id());
    put16(meta_tuning_id());
    put_bn(&m->pp);
    put_bn(&m->diamonds);
    for (i = 0; i < PU_COUNT; i++) put8(m->level[i]);
    for (i = 0; i < BALL_TYPES; i++) put8(m->stars[i]);
    put8(m->unlocked);
    put16(m->prestiges);
    put16(m->best_stage);
    for (i = 0; i < PU_COUNT; i++) put_bn(&m->up_price[i]);
    for (i = 0; i < BALL_TYPES; i++) { put_bn(&m->star_price[i]); put_bn(&m->star_mult[i]); }
    put_bn(&m->dmg_mult);
    put_bn(&m->cash_mult);

    put8(flags);
    put16(r->mods.start_stage);
    put16(r->stage);
    put_bn(&r->cash);
    for (i = 0; i < BALL_TYPES; i++)
        for (k = 0; k < UPG_KINDS; k++) put8(r->level[i][k]);
    for (i = 0; i < BALL_TYPES; i++) put16(r->bought[i]);
    put32(r->diamonds);
    put32(r->bricks_destroyed);
    for (i = 0; i < BALL_TYPES; i++) put16(w->owned[i]);
    put_cache(r);

    sum = fletcher(buf, SUM_AT);
    buf[SUM_AT] = (uint8_t)sum;
    buf[SUM_AT + 1u] = (uint8_t)(sum >> 8);
}

bool save_valid(const uint8_t *buf, uint16_t *seq) BB_BANKED
{
    uint16_t sum = (uint16_t)(buf[SUM_AT] | (uint16_t)((uint16_t)buf[SUM_AT + 1u] << 8));

    if (buf[0] != MAGIC0 || buf[1] != MAGIC1 || buf[2] != SAVE_VERSION) return false;
    if (fletcher(buf, SUM_AT) != sum) return false;
    *seq = (uint16_t)(buf[4] | (uint16_t)((uint16_t)buf[5] << 8));
    return true;
}

uint8_t save_newest(const uint8_t *slot0, const uint8_t *slot1, uint16_t *seq) BB_BANKED
{
    uint16_t s0, s1;
    bool v0 = save_valid(slot0, &s0);
    bool v1 = save_valid(slot1, &s1);

    if (v0 && v1) {
        /* newer = ahead by less than half the range (wraps at 65536) */
        if ((int16_t)(s1 - s0) > 0) { *seq = s1; return 1u; }
        *seq = s0;
        return 0u;
    }
    if (v0) { *seq = s0; return 0u; }
    if (v1) { *seq = s1; return 1u; }
    return SAVE_SLOTS;
}

uint8_t save_unpack(const uint8_t *buf, Meta *m, Run *r, World *w) BB_BANKED
{
    uint16_t start, stage;
    uint16_t owned[BALL_TYPES];
    uint8_t i, k, flags;
    bool econ_same, meta_same;

    rp = buf + HEADER;
    econ_same = get16() == econ_tuning_id();
    meta_same = get16() == meta_tuning_id();
    get_bn(&m->pp);
    get_bn(&m->diamonds);
    for (i = 0; i < PU_COUNT; i++) m->level[i] = get8();
    for (i = 0; i < BALL_TYPES; i++) m->stars[i] = get8();
    m->unlocked = (uint8_t)(get8() | (1u << BALL_BASIC));
    m->prestiges = get16();
    m->best_stage = get16();
    for (i = 0; i < PU_COUNT; i++) get_bn(&m->up_price[i]);
    for (i = 0; i < BALL_TYPES; i++) { get_bn(&m->star_price[i]); get_bn(&m->star_mult[i]); }
    get_bn(&m->dmg_mult);
    get_bn(&m->cash_mult);
    if (!meta_same) meta_refresh(m);        /* tuning changed: slow, once */

    flags = get8();
    if (flags & SAVE_BETWEEN_RUNS) {
        /* No run was going: a placeholder run from stage 1, which is cheap.
           The shop starts the real one on close; building it here at the
           head start would freeze the boot for a run nobody plays. */
        RunMods mods;
        meta_mods(m, &mods);
        mods.start_stage = 1u;
        econ_new_run(r, w, &mods);
        return flags;
    }

    /* the run, at its saved stage with fresh bricks; prices and stage values
       come from the cache, so nothing slow is recomputed */
    start = get16();
    stage = get16();
    meta_mods(m, &r->mods);
    r->mods.start_stage = start ? start : 1u;
    r->stage = stage ? stage : 1u;
    get_bn(&r->cash);
    for (i = 0; i < BALL_TYPES; i++)
        for (k = 0; k < UPG_KINDS; k++) r->level[i][k] = get8();
    for (i = 0; i < BALL_TYPES; i++) r->bought[i] = get16();
    r->diamonds = get32();
    r->bricks_destroyed = get32();
    for (i = 0; i < BALL_TYPES; i++) owned[i] = get16();
    get_cache(r);

    world_clear_balls(w);
    level_load_stage(&w->field, r->stage);
    world_new_stage(w);
    for (i = 0; i < BALL_TYPES; i++) {
        world_set_owned(w, i, owned[i]);
        /* bought balls are a subset of owned ones (selling relies on it) */
        if (r->bought[i] > w->owned[i]) r->bought[i] = w->owned[i];
    }
    if (w->nballs == 0u) world_set_owned(w, BALL_BASIC, 1u);   /* never an empty run */
    if (econ_same) econ_refresh_light(r, w);
    else econ_refresh(r, w);                /* tuning changed: slow (seconds), once */
    return flags;
}
