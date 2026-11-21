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

uint8_t autoplay_step(Run *r, World *w, uint8_t max_buys)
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
