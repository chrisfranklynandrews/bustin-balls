/*
 * Side HUD and run shop (port of src/sms/panel.c): tile columns 28-39,
 * right of the 24x24-cell playfield (field at x=4), rows 3-26. Text is
 * the foreground boot font (white bank 15, dim bank 2); icons are layer-0
 * tiles 256+ in the sprite palette bank, as SMS palette 1.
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
 * (rows relative to the panel origin y=3)
 *
 * SMS formats and draws in one pass because its VDP accepts writes during
 * active display; here panel_update (CPU) formats into caches and queues
 * rows, panel_draw (VBlank) prints them.
 */
#include <spark/input.h>
#include <spark/text.h>
#include <spark/video.h>

#include "panel.h"
#include "game.h"
#include "gfx.h"
#include "text.h"
#include "sound.h"

/* Spark bank 1 (with the menu): see panel.h. */
#pragma codeseg BANK1
#pragma constseg BANK1

#define PX 28u              /* panel's first column */
#define PY 3u               /* panel's first row */
#define PW 12u              /* panel width */
#define ROW_TYPES 14u
#define ROW_ACTION 19u
#define ROW_PRICE 20u
#define ROW_BULK 21u

/* BALL- last: least wanted, and easy to land on by accident */
enum { ACT_BALL = 0, ACT_SPD, ACT_POW, ACT_SELL, ACTS };
enum { PS_PRICE = 0, PS_LOCKED, PS_FULL, PS_MAX, PS_NONE, PS_REFUND };
/* Upgrade kind of an SPD / POW action. */
#define ACT_KIND(a) ((uint8_t)((a) - ACT_SPD))

static const char *const act_name[ACTS] = { "BALL+", "SPD", "POW", "BALL-" };
static const uint8_t bulk_qty[4] = { 1u, 10u, 20u, 255u };
static const char *const bulk_name[4] = { "BUY x1", "BUY x10", "BUY x20", "BUY MAX" };
static BigNum refund;               /* BALL-: what selling pays, as last drawn */

static uint8_t sel_type, sel_act, bulk_sel;
static uint8_t pending;             /* purchases left in a bulk buy, one per frame */
static uint8_t repeat;              /* Button A hold counter */
static bool    fresh;               /* the pending buy started with a press, not a repeat */
static bool    sounded;             /* this press's buy sound has played (once per bulk buy) */
static bool    shop_dirty;
static uint8_t price_state;
static bool    price_afford;        /* as last drawn */
static char    price_str[BN_HUD_LEN + 1u];   /* room for a leading "+" */

static const BigNum *shop_price(uint8_t *state);

/* HUD value caches: formatting happens in panel_update (CPU part), the
   strings are printed by panel_draw (VBlank part) when their row is queued. */
static BigNum   shown_cash, shown_pp, shown_dia;
static uint16_t shown_stage, shown_total, shown_cap;
static uint16_t shown_owned[BALL_TYPES];
static uint8_t  shown_unlocked;
static char     row_cash[BN_HUD_LEN], row_pp[BN_HUD_LEN], row_dia[BN_HUD_LEN];
static char     row_stage[6], row_total[12];
static char     row_owned[BALL_TYPES][6];
static uint32_t hud_dirty;          /* bit per panel-relative row */
/* Label rows still to print (bit per panel-relative row), staged under
 * the same per-frame budget as the values. */
static uint32_t label_dirty;

#define ROWBIT(r) ((uint32_t)1u << (r))

static void queue_row(uint8_t r)
{
    hud_dirty |= ROWBIT(r);
}

void panel_init(void) __banked
{
    uint8_t t;

    shop_dirty = true;
    label_dirty = ROWBIT(0u) | ROWBIT(3u) | ROWBIT(6u) | ROWBIT(8u) | ROWBIT(11u);
    for (t = 0u; t < BALL_TYPES; t++) label_dirty |= ROWBIT((uint8_t)(ROW_TYPES + t));
    panel_update(true);
}

void panel_update(bool force) __banked
{
    /* As drawn: each value is reformatted only when it changes (bignum
       formatting is the expensive part, and VBlank prints are budgeted). */
    uint8_t t;
    uint16_t total = game_owned_total();

    if (shop_dirty) {
        /* Selection/purchase-driven price and refund formatting is CPU
           work, never VBlank work: a late-game cache miss is expensive. */
        const BigNum *p = shop_price(&price_state);
        price_afford = false;
        if (price_state == PS_PRICE) price_afford = bn_cmp(&run.cash, p) >= 0;
        if (price_state == PS_REFUND) {
            price_str[0] = '+';
            econ_format_hud(&price_str[1], p);
        } else if (p) {
            econ_format_hud(price_str, p);
        } else {
            price_str[0] = '\0';
        }
    }

    if (force || bn_cmp(&shown_cash, &run.cash) != 0) {
        shown_cash = run.cash;
        econ_format_hud(row_cash, &run.cash);
        queue_row(1u);
    }
    if (force || bn_cmp(&shown_pp, &meta.pp) != 0) {
        shown_pp = meta.pp;
        econ_format_hud(row_pp, &meta.pp);
        queue_row(7u);
    }
    if (force || bn_cmp(&shown_dia, &meta.diamonds) != 0) {
        shown_dia = meta.diamonds;
        econ_format_hud(row_dia, &meta.diamonds);
        queue_row(9u);
    }
    if (force || run.stage != shown_stage) {
        shown_stage = run.stage;
        (void)text_u16(row_stage, run.stage);
        queue_row(4u);
    }

    for (t = 0u; t < BALL_TYPES; t++) {
        uint8_t y = (uint8_t)(ROW_TYPES + t);
        uint8_t bit = (uint8_t)(1u << t);
        bool unlocked = (run.mods.unlocked & bit) != 0u;
        if (!force && w.owned[t] == shown_owned[t] && unlocked == ((shown_unlocked & bit) != 0u))
            continue;
        shown_owned[t] = w.owned[t];
        shown_unlocked = (uint8_t)((shown_unlocked & (uint8_t)~bit) | (unlocked ? bit : 0u));
        if (unlocked)
            (void)text_u16(row_owned[t], w.owned[t]);
        else {
            row_owned[t][0] = '-';
            row_owned[t][1] = '-';
            row_owned[t][2] = '\0';
        }
        queue_row(y);
    }
    if (force || total != shown_total || run.mods.ball_cap != shown_cap) {
        uint8_t n;
        shown_total = total;
        shown_cap = run.mods.ball_cap;
        n = text_u16(row_total, total);
        row_total[n++] = '/';
        (void)text_u16(&row_total[n], run.mods.ball_cap);
        queue_row(12u);
    }

    /* the selected price may have become (un)affordable */
    if (price_state == PS_PRICE) {
        const BigNum *p = (sel_act == ACT_BALL) ? &run.ball_price[sel_type]
                        : &run.upg_price[sel_type][ACT_KIND(sel_act)];
        bool afford = bn_cmp(&run.cash, p) >= 0;
        if (afford != price_afford) {
            price_afford = afford;
            queue_row(ROW_PRICE);
        }
    }
}

void panel_reset(void) __banked
{
    sel_type = 0;
    sel_act = 0;
    bulk_sel = 0;
    pending = 0;
    repeat = 0;
    fresh = false;
    shop_dirty = true;
}

void panel_shop_dirty(void) __banked
{
    shop_dirty = true;
}

void panel_cancel_pending(void) __banked
{
    pending = 0;
    repeat = 0;
    fresh = false;
    sounded = false;
    shop_dirty = true;
}

uint8_t panel_sel_type(void) __banked { return sel_type; }
uint8_t panel_sel_act(void) __banked { return sel_act; }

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
    static const char *const status[5] = { "", "LOCKED", "FULL", "MAX", "NONE" };
    char buf[PW + 1u];
    uint8_t t, i;

    for (t = 0u; t < BALL_TYPES; t++) {
        uint16_t icon = (uint16_t)(TILE_ICON_BASE_SPRK + t * 2u + (t == sel_type ? 1u : 0u));
        gfx_set_tile(SPARK_LAYER_FOREGROUND, PX, (uint8_t)(PY + ROW_TYPES + t), icon,
                     spark_tile_entry_attributes(icon, GFX_PAL_BANK_SPRITE, 0u));
    }

    /* action row: "<BALL+    >", "<SPD 14   >" (level right-aligned) */
    for (i = 0u; i < PW; i++) buf[i] = ' ';
    buf[0] = '<';
    buf[PW - 1u] = '>';
    for (i = 0u; act_name[sel_act][i]; i++) buf[1u + i] = act_name[sel_act][i];
    if (sel_act == ACT_SPD || sel_act == ACT_POW) {
        char lv[6];
        uint8_t n = text_u16(lv, run.level[sel_type][ACT_KIND(sel_act)]);
        for (i = 0u; i < n; i++) buf[(PW - 1u) - n + i] = lv[i];
    }
    buf[PW] = '\0';
    text_at(PX, (uint8_t)(PY + ROW_ACTION), buf, TEXT_NORMAL);

    /* price_str/state/afford were formatted in panel_update (CPU work). */
    if (price_state == PS_REFUND) {
        /* "+" in front so a refund can't be mistaken for a price */
        text_right(PX, (uint8_t)(PY + ROW_PRICE), PW, price_str, TEXT_NORMAL);
    } else if (price_state == PS_PRICE) {
        text_right(PX, (uint8_t)(PY + ROW_PRICE), PW, price_str, price_afford ? TEXT_NORMAL : TEXT_DIM);
    } else {
        text_right(PX, (uint8_t)(PY + ROW_PRICE), PW, status[price_state], TEXT_DIM);
    }

    if (bulk_sel > run.mods.bulk) bulk_sel = run.mods.bulk;
    if (sel_act == ACT_SELL) text_right(PX, (uint8_t)(PY + ROW_BULK), PW, "SELL x1", TEXT_NORMAL);
    else if (run.mods.bulk) text_right(PX, (uint8_t)(PY + ROW_BULK), PW, bulk_name[bulk_sel], TEXT_NORMAL);
    else spark_tilemap_fill(SPARK_LAYER_FOREGROUND, PX, (uint8_t)(PY + ROW_BULK), PW, 1u,
                            32u, SPARK_TEXT_ATTRIBUTES);
    shop_dirty = false;
}

/* VBlank text budget: spark_text_print costs ~430 cycles a character and
   the window is 52,529 cycles shared with the field draw (a full panel
   row is 12 characters ≈ 5k cycles, a sweep row ≈ 10k), so panel text
   is capped at a couple of rows a frame (the shop counts as the whole
   budget). */
#define PANEL_ROWS_PER_FRAME 2u

static void draw_label_row(uint8_t r)
{
    switch (r) {
    case 0u: text_at(PX, PY, "CASH", TEXT_NORMAL); break;
    case 3u: text_at(PX, (uint8_t)(PY + 3u), "STAGE", TEXT_NORMAL); break;
    case 6u: text_at(PX, (uint8_t)(PY + 6u), "PP", TEXT_NORMAL); break;
    case 8u: text_at(PX, (uint8_t)(PY + 8u), "DIA", TEXT_NORMAL); break;
    case 11u: text_at(PX, (uint8_t)(PY + 11u), "BALLS", TEXT_NORMAL); break;
    default:
        text_at((uint8_t)(PX + 1u), (uint8_t)(PY + r),
                bb_type_name[(uint8_t)(r - ROW_TYPES)], TEXT_NORMAL);
        break;
    }
}

static void draw_hud_rows(uint8_t max_rows)
{
    static const uint8_t label_rows[9] = { 0u, 3u, 6u, 8u, 11u, 14u, 15u, 16u, 17u };
    uint8_t used = 0u;
    uint8_t t, i;

    if (used < max_rows && (hud_dirty & ROWBIT(1u))) { text_right(PX, (uint8_t)(PY + 1u), PW, row_cash, TEXT_NORMAL); hud_dirty &= ~ROWBIT(1u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(4u))) { text_right(PX, (uint8_t)(PY + 4u), PW, row_stage, TEXT_NORMAL); hud_dirty &= ~ROWBIT(4u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(7u))) { text_right(PX, (uint8_t)(PY + 7u), PW, row_pp, TEXT_NORMAL); hud_dirty &= ~ROWBIT(7u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(9u))) { text_right(PX, (uint8_t)(PY + 9u), PW, row_dia, TEXT_NORMAL); hud_dirty &= ~ROWBIT(9u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(12u))) { text_right(PX, (uint8_t)(PY + 12u), PW, row_total, TEXT_NORMAL); hud_dirty &= ~ROWBIT(12u); used++; }
    for (t = 0u; t < BALL_TYPES; t++) {
        uint8_t r = (uint8_t)(ROW_TYPES + t);
        if (used < max_rows && (hud_dirty & ROWBIT(r))) {
            bool unlocked = (run.mods.unlocked & (uint8_t)(1u << t)) != 0u;
            text_right((uint8_t)(PX + 7u), (uint8_t)(PY + r), 5u, row_owned[t], unlocked ? TEXT_NORMAL : TEXT_DIM);
            hud_dirty &= ~ROWBIT(r);
            used++;
        }
    }
    if (used < max_rows && (hud_dirty & ROWBIT(ROW_PRICE))) {
        /* affordability flip only (draw_shop owns the price text otherwise) */
        if (price_state == PS_PRICE)
            text_right(PX, (uint8_t)(PY + ROW_PRICE), PW, price_str, price_afford ? TEXT_NORMAL : TEXT_DIM);
        hud_dirty &= ~ROWBIT(ROW_PRICE);
        used++;
    }
    for (i = 0u; i < 9u && used < max_rows; i++) {
        uint8_t r = label_rows[i];
        if (label_dirty & ROWBIT(r)) {
            draw_label_row(r);
            label_dirty &= ~ROWBIT(r);
            used++;
        }
    }
}

void panel_draw(void) __banked
{
    if (shop_dirty && !pending) {
        draw_shop(); /* icons + three text rows: this frame's budget */
        return;
    }
    /* While the field sweep is drawing a row each frame, one panel row
       is enough to stay inside the VBlank window together. */
    draw_hud_rows(gfx_sweep_active() ? 1u : PANEL_ROWS_PER_FRAME);
}

static bool buy_one(void)
{
    if (sel_act == ACT_BALL) return econ_buy_ball(&run, &w, sel_type);
    if (sel_act == ACT_SELL) return econ_sell_ball(&run, &w, sel_type);
    return econ_buy_upgrade(&run, &w, sel_type, ACT_KIND(sel_act));
}

void panel_input(uint16_t pressed, uint16_t held) __banked
{
    if (pressed & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT))
        sound_play(SFX_MOVE);
    if (pressed & BTN_UP)    { sel_type = (uint8_t)((sel_type + BALL_TYPES - 1u) % BALL_TYPES); pending = 0; shop_dirty = true; }
    if (pressed & BTN_DOWN)  { sel_type = (uint8_t)((sel_type + 1u) % BALL_TYPES); pending = 0; shop_dirty = true; }
    if (pressed & BTN_LEFT)  { sel_act = (uint8_t)((sel_act + ACTS - 1u) % ACTS); pending = 0; shop_dirty = true; }
    if (pressed & BTN_RIGHT) { sel_act = (uint8_t)((sel_act + 1u) % ACTS); pending = 0; shop_dirty = true; }
    if ((pressed & BTN_B) && run.mods.bulk) {
        bulk_sel = (uint8_t)((bulk_sel + 1u) % (run.mods.bulk + 1u));
        shop_dirty = true;
        sound_play(SFX_MOVE);
    }

    /* Button A buys; held, it repeats after ~1/3 s, 6 times a second
       (60 Hz: 20 frames then every 10).
       Selling ignores the bulk amount, so MAX can't sell a whole type. */
    if (pressed & BTN_A) {
        pending = (sel_act == ACT_SELL) ? 1u : bulk_qty[bulk_sel];
        repeat = 0;
        fresh = true;
        sounded = false;
    } else if (held & BTN_A) {
        if (++repeat >= 20u) {
            repeat = 10u;
            if (!pending) {
                pending = (sel_act == ACT_SELL) ? 1u : bulk_qty[bulk_sel];
                sounded = false;
            }
        }
    }
}

void panel_frame(void) __banked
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
}
