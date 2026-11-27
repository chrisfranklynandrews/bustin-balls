/*
 * Side HUD: tile columns 24-31, right of the 24x24-cell playfield. Text uses
 * palette 1 (shared with the ball sprites) so bricks keep palette 0
 * (design.md section 7).
 *
 *   row  0 CASH      row  1 value
 *   row  3 STAGE     row  4 value
 *   row  6 PP        row  7 value
 *   row  8 DIA       row  9 value
 *   row 11 BALLS     row 12 owned/cap
 *   rows 14-17 one per type: icon (corner marks = selected), name, count
 *   row 19 shop action: <BALL+ > / <BALL- > / <SPD 14> / <POW 37>
 *   row 20 its price (grey when unaffordable), the refund for BALL- ("+7"),
 *          or LOCKED / FULL / MAX / NONE
 *   row 21 bulk amount (once unlocked); selling is always one at a time
 */
#include "SMSlib.h"
#include "panel.h"
#include "game.h"
#include "gfx.h"
#include "text.h"
#include "sound.h"

#define PX 24u              /* panel's first column */
#define PW 8u               /* panel width */
#define ROW_TYPES 14u
#define ROW_ACTION 19u
#define ROW_PRICE 20u
#define ROW_BULK 21u

/* BALL- last: least wanted, and easy to land on by accident */
enum { ACT_BALL = 0, ACT_SPD, ACT_POW, ACT_SELL, ACTS };
enum { PS_PRICE = 0, PS_LOCKED, PS_FULL, PS_MAX, PS_NONE, PS_REFUND };
/* Upgrade kind of an SPD / POW action. */
#define ACT_KIND(a) ((uint8_t)((a) - ACT_SPD))

static const char * const type_name[BALL_TYPES] = { "BAS", "HVY", "PSN", "SEK" };
static const char * const act_name[ACTS] = { "BALL+", "SPD", "POW", "BALL-" };
static const uint8_t bulk_qty[4] = { 1u, 10u, 20u, 255u };
static const char * const bulk_name[4] = { "BUY x1", "BUY x10", "BUY x20", "BUY MAX" };
static BigNum refund;               /* BALL-: what selling pays, as last drawn */

static uint8_t sel_type, sel_act, bulk_sel;
static uint8_t pending;             /* purchases left in a bulk buy, one per frame */
static uint8_t repeat;              /* Button 1 hold counter */
static bool    fresh;               /* the pending buy started with a press, not a repeat */
static bool    sounded;             /* this press's buy sound has played (once per bulk buy) */
static bool    shop_dirty = true;
static uint8_t price_state;
static bool    price_afford;        /* as last drawn */
static char    price_str[BN_HUD_LEN + 1u];   /* room for a leading "+" */

static void hud_bn(uint8_t y, const BigNum *v, BigNum *shown, bool force)
{
    char buf[BN_HUD_LEN];

    if (!force && bn_cmp(shown, v) == 0) return;
    econ_format_hud(buf, v);
    text_right(PX, y, PW, buf, TEXT_NORMAL);
    *shown = *v;
}

void panel_init(void)
{
    uint8_t t;

    text_at(PX, 0, "CASH", TEXT_NORMAL);
    text_at(PX, 3, "STAGE", TEXT_NORMAL);
    text_at(PX, 6, "PP", TEXT_NORMAL);
    text_at(PX, 8, "DIA", TEXT_NORMAL);
    text_at(PX, 11, "BALLS", TEXT_NORMAL);
    for (t = 0; t < BALL_TYPES; t++)
        text_at(PX + 1u, (uint8_t)(ROW_TYPES + t), type_name[t], TEXT_NORMAL);
    shop_dirty = true;
    panel_update(true);
}

void panel_update(bool force)
{
    /* As drawn: each value is redrawn only when it changes (number
       formatting and VDP writes made a refresh cost about 50k T). */
    static BigNum shown_cash, shown_pp, shown_dia;
    static uint16_t shown_stage, shown_total, shown_cap;
    static uint16_t shown_owned[BALL_TYPES];
    static uint8_t shown_unlocked;
    char buf[12];
    uint8_t t, n;
    uint16_t total = game_owned_total();

    hud_bn(1, &run.cash, &shown_cash, force);
    hud_bn(7, &meta.pp, &shown_pp, force);
    hud_bn(9, &meta.diamonds, &shown_dia, force);
    if (force || run.stage != shown_stage) {
        shown_stage = run.stage;
        text_u16_right(PX, 4, PW, run.stage, TEXT_NORMAL);
    }

    for (t = 0; t < BALL_TYPES; t++) {
        uint8_t y = (uint8_t)(ROW_TYPES + t);
        uint8_t bit = (uint8_t)(1u << t);
        bool unlocked = (run.mods.unlocked & bit) != 0u;
        if (!force && w.owned[t] == shown_owned[t] && unlocked == ((shown_unlocked & bit) != 0u))
            continue;
        shown_owned[t] = w.owned[t];
        shown_unlocked = (uint8_t)((shown_unlocked & ~bit) | (unlocked ? bit : 0u));
        if (unlocked) text_u16_right(PX + 4u, y, 4, w.owned[t], TEXT_NORMAL);
        else text_right(PX + 4u, y, 4, "--", TEXT_DIM);
    }
    if (force || total != shown_total || run.mods.ball_cap != shown_cap) {
        shown_total = total;
        shown_cap = run.mods.ball_cap;
        n = text_u16(buf, total);
        buf[n++] = '/';
        (void)text_u16(&buf[n], run.mods.ball_cap);
        text_right(PX, 12, PW, buf, TEXT_NORMAL);
    }

    /* the selected price may have become (un)affordable */
    if (price_state == PS_PRICE && !shop_dirty) {
        const BigNum *p = (sel_act == ACT_BALL) ? &run.ball_price[sel_type]
                        : &run.upg_price[sel_type][ACT_KIND(sel_act)];
        bool afford = bn_cmp(&run.cash, p) >= 0;
        if (afford != price_afford) {
            price_afford = afford;
            text_right(PX, ROW_PRICE, PW, price_str, afford ? TEXT_NORMAL : TEXT_DIM);
        }
    }
}

void panel_reset(void)
{
    sel_type = 0;
    sel_act = 0;
    bulk_sel = 0;
    pending = 0;
    repeat = 0;
    fresh = false;
    shop_dirty = true;
}

void panel_shop_dirty(void)
{
    shop_dirty = true;
}

/* The selected item's price (or refund, *state PS_REFUND), or NULL with the
   reason in *state. */
static const BigNum *shop_price(uint8_t *state)
{
    uint8_t kind;

    *state = PS_PRICE;
    if (!((run.mods.unlocked >> sel_type) & 1u)) { *state = PS_LOCKED; return NULL; }
    if (sel_act == ACT_BALL) {
        if (game_owned_total() >= run.mods.ball_cap) { *state = PS_FULL; return NULL; }
        return &run.ball_price[sel_type];
    }
    if (sel_act == ACT_SELL) {
        if (!econ_can_sell_ball(&run, &w, sel_type)) { *state = PS_NONE; return NULL; }
        econ_sell_refund(&run, sel_type, &refund);
        *state = PS_REFUND;
        return &refund;
    }
    kind = ACT_KIND(sel_act);
    if (econ_upgrade_maxed(&run, sel_type, kind)) { *state = PS_MAX; return NULL; }
    return &run.upg_price[sel_type][kind];
}

static void draw_shop(void)
{
    static const char * const status[5] = { "", "LOCKED", "FULL", "MAX", "NONE" };
    char buf[PW + 1u];
    const BigNum *p;
    uint8_t t, i;

    for (t = 0; t < BALL_TYPES; t++)
        SMS_setTileatXY(PX, (uint8_t)(ROW_TYPES + t), gfx_icon_tile(t, t == sel_type));

    /* action row: "<BALL  >", "<SPD 14>" */
    for (i = 0; i < PW; i++) buf[i] = ' ';
    buf[0] = '<';
    buf[PW - 1u] = '>';
    for (i = 0; act_name[sel_act][i]; i++) buf[1u + i] = act_name[sel_act][i];
    if (sel_act == ACT_SPD || sel_act == ACT_POW) {
        char lv[6];
        uint8_t n = text_u16(lv, run.level[sel_type][ACT_KIND(sel_act)]);
        for (i = 0; i < n; i++) buf[(PW - 1u) - n + i] = lv[i];
    }
    buf[PW] = '\0';
    text_at(PX, ROW_ACTION, buf, TEXT_NORMAL);

    p = shop_price(&price_state);
    if (price_state == PS_REFUND) {
        /* "+" in front so a refund can't be mistaken for a price */
        price_str[0] = '+';
        econ_format_hud(&price_str[1], p);
        text_right(PX, ROW_PRICE, PW, price_str, TEXT_NORMAL);
    } else if (p) {
        econ_format_hud(price_str, p);
        price_afford = bn_cmp(&run.cash, p) >= 0;
        text_right(PX, ROW_PRICE, PW, price_str, price_afford ? TEXT_NORMAL : TEXT_DIM);
    } else {
        text_right(PX, ROW_PRICE, PW, status[price_state], TEXT_DIM);
    }

    if (bulk_sel > run.mods.bulk) bulk_sel = run.mods.bulk;
    if (sel_act == ACT_SELL) text_right(PX, ROW_BULK, PW, "SELL x1", TEXT_NORMAL);
    else if (run.mods.bulk) text_right(PX, ROW_BULK, PW, bulk_name[bulk_sel], TEXT_NORMAL);
    else text_blank(PX, ROW_BULK, PW);
    shop_dirty = false;
}

static bool buy_one(void)
{
    if (sel_act == ACT_BALL) return econ_buy_ball(&run, &w, sel_type);
    if (sel_act == ACT_SELL) return econ_sell_ball(&run, &w, sel_type);
    return econ_buy_upgrade(&run, &w, sel_type, ACT_KIND(sel_act));
}

void panel_input(uint16_t pressed, uint16_t held)
{
    if (pressed & (PORT_A_KEY_UP | PORT_A_KEY_DOWN | PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT))
        sound_play(SFX_MOVE);
    if (pressed & PORT_A_KEY_UP)    { sel_type = (uint8_t)((sel_type + BALL_TYPES - 1u) % BALL_TYPES); pending = 0; shop_dirty = true; }
    if (pressed & PORT_A_KEY_DOWN)  { sel_type = (uint8_t)((sel_type + 1u) % BALL_TYPES); pending = 0; shop_dirty = true; }
    if (pressed & PORT_A_KEY_LEFT)  { sel_act = (uint8_t)((sel_act + ACTS - 1u) % ACTS); pending = 0; shop_dirty = true; }
    if (pressed & PORT_A_KEY_RIGHT) { sel_act = (uint8_t)((sel_act + 1u) % ACTS); pending = 0; shop_dirty = true; }
    if ((pressed & PORT_A_KEY_2) && run.mods.bulk) {
        bulk_sel = (uint8_t)((bulk_sel + 1u) % (run.mods.bulk + 1u));
        shop_dirty = true;
        sound_play(SFX_MOVE);
    }

    /* Button 1 buys; held, it repeats after ~1/3 s, 6 times a second
       (frames: NTSC 20 then every 10, PAL 17 then every 8).
       Selling ignores the bulk amount, so MAX can't sell a whole type. */
    if (pressed & PORT_A_KEY_1) {
        pending = (sel_act == ACT_SELL) ? 1u : bulk_qty[bulk_sel];
        repeat = 0;
        fresh = true;
        sounded = false;
    } else if (held & PORT_A_KEY_1) {
        uint8_t start = tv_pal ? 17u : 20u;
        if (++repeat >= start) {
            repeat = (uint8_t)(start - (tv_pal ? 8u : 10u));
            if (!pending) {
                pending = (sel_act == ACT_SELL) ? 1u : bulk_qty[bulk_sel];
                sounded = false;
            }
        }
    }
}

void panel_frame(void)
{
    /* bulk buys go one purchase per frame, so a MAX buy never stalls the game */
    if (pending) {
        if (buy_one()) {
            pending--;
            if (!sounded) sound_play(sel_act == ACT_SELL ? SFX_SELL : SFX_BUY);
            sounded = true;
        } else {
            if (fresh) sound_play(SFX_DENY);    /* held repeats fail quietly */
            pending = 0;
        }
        fresh = false;
        if (!pending) shop_dirty = true;
    }
    if (shop_dirty && !pending) draw_shop();
}
