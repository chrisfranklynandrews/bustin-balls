#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 0 (see src/spark/Makefile). */
#pragma codeseg BANK0
#pragma constseg BANK0
#endif
#include "autoplay.h"

/* Option encoding: 0..3 = ball of type t; 4 + t*2 + kind = upgrade. */
#define OPT_NONE 0xFFu

static uint8_t cheapest_affordable(const Run *r, const World *w)
{
    const BigNum *best_price = 0;
    uint8_t best = OPT_NONE, t, k;

    for (t = 0; t < BALL_TYPES; t++) {
        if (econ_can_buy_ball(r, w, t) && (!best_price || bn_cmp(&r->ball_price[t], best_price) < 0)) {
            best = t;
            best_price = &r->ball_price[t];
        }
        for (k = 0; k < UPG_KINDS; k++) {
            if (econ_can_buy_upgrade(r, t, k) && (!best_price || bn_cmp(&r->upg_price[t][k], best_price) < 0)) {
                best = (uint8_t)(BALL_TYPES + t * UPG_KINDS + k);
                best_price = &r->upg_price[t][k];
            }
        }
    }
    return best;
}

uint8_t autoplay_meta(Meta *m) BB_BANKED
{
    BigNum price, best_price;
    uint8_t n = 0, i, best;

    for (;;) {                                   /* prestige shop */
        best = 0xFFu;
        for (i = 0; i < PU_COUNT; i++) {
            if (meta_upgrade_maxed(m, i)) continue;
            meta_upgrade_price(m, i, &price);
            if (bn_cmp(&price, &m->pp) <= 0 && (best == 0xFFu || bn_cmp(&price, &best_price) < 0)) {
                best = i;
                best_price = price;
            }
        }
        if (best == 0xFFu || !meta_buy_upgrade(m, best)) break;
        n++;
    }
    for (;;) {                                   /* diamond shop */
        best = 0xFFu;
        for (i = 0; i < BALL_TYPES; i++) {       /* unlocks first */
            if ((m->unlocked >> i) & 1u) continue;
            meta_unlock_price(i, &price);
            if (best == 0xFFu || bn_cmp(&price, &best_price) < 0) { best = i; best_price = price; }
        }
        if (best != 0xFFu) {
            if (!meta_buy_unlock(m, best)) break;    /* can't afford the next type yet: save up */
            n++;
            continue;
        }
        for (i = 0; i < BALL_TYPES; i++) {       /* then stars */
            meta_star_price(m, i, &price);
            if (bn_cmp(&price, &m->diamonds) <= 0 && (best == 0xFFu || bn_cmp(&price, &best_price) < 0)) {
                best = i;
                best_price = price;
            }
        }
        if (best == 0xFFu || !meta_buy_star(m, best)) break;
        n++;
    }
    return n;
}

uint8_t autoplay_step(Run *r, World *w, uint8_t max_buys) BB_BANKED
{
    uint8_t n = 0, opt;

    while (n < max_buys && (opt = cheapest_affordable(r, w)) != OPT_NONE) {
        if (opt < BALL_TYPES) {
            (void)econ_buy_ball(r, w, opt);
        } else {
            opt = (uint8_t)(opt - BALL_TYPES);
            (void)econ_buy_upgrade(r, w, (uint8_t)(opt / UPG_KINDS), (uint8_t)(opt % UPG_KINDS));
        }
        n++;
    }
    return n;
}
