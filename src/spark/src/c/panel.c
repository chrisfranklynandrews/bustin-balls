/*
 * Side HUD and run shop (port of src/sms/panel.c): tile columns 28-39,
 * right of the 24x24-cell playfield (field at x=4), rows 3-26. Text is
 * the foreground boot font (white bank 15, dim bank 2); icons are layer-0
 * tiles 256+ in their own palette bank 5 (split from the ball sprites).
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
 * active display; here panel_update (CPU) formats into caches and composes
 * rows in RAM, panel_draw (VBlank) only DMAs them.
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

/* Composes this frame's panel rows in RAM (CPU part, called by
   panel_update); panel_draw only DMAs them in VBlank. */
static void panel_prepare(void);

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
    panel_prepare();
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
uint8_t panel_bulk_sel(void) __banked { return bulk_sel; }
uint8_t panel_pending(void) __banked { return pending; }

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

/* Panel rows are composed in RAM during the CPU part (panel_prepare, called
 * from panel_update) and only DMA'd in VBlank (panel_draw): per-character
 * port writes (~430 cycles a character, ~145 a byte at the port) and even
 * composing loops in VBlank ate the window once several real balls were
 * live, which made a late DMA miss the VBlank and skip a frame. */
#define PANEL_ROWS_PER_FRAME 2u
#define PROW_QUEUE 2u

static uint8_t s_qdata[PROW_QUEUE][PW * 2u];
static uint8_t s_qrow[PROW_QUEUE];
static uint8_t s_qcount;

/* The row being composed is s_qdata[s_qcount], addressed directly (as the
 * menu's rb_* helpers address their static row buffer): holding it in a
 * pointer variable while prow_text walks a string miscompiles on SDCC
 * 4.6.0 - the string pointer lives in IY and addressing the pointer
 * variable clobbers it, so every character after the first reads the
 * pointer's high byte (docs/sdcc-bugs/ "IY pointer clobber"). */
#define PROW s_qdata[s_qcount]

static void prow_clear(void)
{
    uint8_t i;
    uint8_t attr = (uint8_t)SPARK_TEXT_ATTRIBUTES;
    for (i = 0u; i < PW; i++) {
        PROW[i * 2u] = 32u; /* space */
        PROW[i * 2u + 1u] = attr;
    }
}

static void prow_text(uint8_t x, const char *s, uint8_t style)
{
    uint8_t attr = text_style_attr(style);
    while (*s && x < PW) {
        PROW[x * 2u] = (uint8_t)*s++;
        PROW[x * 2u + 1u] = attr;
        x = (uint8_t)(x + 1u);
    }
}

static void prow_right(uint8_t x, uint8_t width, const char *s, uint8_t style)
{
    uint8_t n = 0;
    while (s[n]) n++;
    if (n > width) {
        s += (uint8_t)(n - width);
        n = width;
    }
    prow_text((uint8_t)(x + width - n), s, style);
}

static void prow_flush(uint8_t r)
{
    s_qrow[s_qcount] = r;
    s_qcount = (uint8_t)(s_qcount + 1u);
}

/* A ball-type row: icon (corner marks when selected), name and owned
   count, composed whole so a label or count redraw keeps the icon. */
static void compose_type_row(uint8_t t, uint8_t r)
{
    uint16_t icon = (uint16_t)(TILE_ICON_BASE_SPRK + t * 2u + (t == sel_type ? 1u : 0u));
    bool unlocked = (run.mods.unlocked & (uint8_t)(1u << t)) != 0u;


    prow_clear();
    PROW[0] = SPARK_TILE_LOW(icon);
    PROW[1] = spark_tile_entry_attributes(icon, GFX_PAL_BANK_ICON, 0u);
    prow_text(1u, bb_type_name[t], TEXT_NORMAL);
    prow_right(7u, 5u, row_owned[t], unlocked ? TEXT_NORMAL : TEXT_DIM);
    prow_flush(r);
}

static void compose_action_row(void)
{
    char buf[PW + 1u];
    uint8_t i;

    /* "<BALL+    >", "<SPD 14   >" (level right-aligned) */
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

    prow_clear();
    prow_text(0u, buf, TEXT_NORMAL);
    prow_flush(ROW_ACTION);
}

static void compose_price_row(void)
{
    static const char *const status[5] = { "", "LOCKED", "FULL", "MAX", "NONE" };

    /* price_str/state/afford were formatted in panel_update (CPU work). */

    prow_clear();
    if (price_state == PS_REFUND) {
        /* "+" in front so a refund can't be mistaken for a price */
        prow_right(0u, PW, price_str, TEXT_NORMAL);
    } else if (price_state == PS_PRICE) {
        prow_right(0u, PW, price_str, price_afford ? TEXT_NORMAL : TEXT_DIM);
    } else {
        prow_right(0u, PW, status[price_state], TEXT_DIM);
    }
    prow_flush(ROW_PRICE);
}

static void compose_bulk_row(void)
{
    if (bulk_sel > run.mods.bulk) bulk_sel = run.mods.bulk;

    prow_clear();
    if (sel_act == ACT_SELL) prow_right(0u, PW, "SELL x1", TEXT_NORMAL);
    else if (run.mods.bulk) prow_right(0u, PW, bulk_name[bulk_sel], TEXT_NORMAL);
    prow_flush(ROW_BULK);
}

static void compose_label_row(uint8_t r)
{

    prow_clear();
    switch (r) {
    case 0u: prow_text(0u, "CASH", TEXT_NORMAL); break;
    case 3u: prow_text(0u, "STAGE", TEXT_NORMAL); break;
    case 6u: prow_text(0u, "PP", TEXT_NORMAL); break;
    case 8u: prow_text(0u, "DIA", TEXT_NORMAL); break;
    case 11u: prow_text(0u, "BALLS", TEXT_NORMAL); break;
    default: break;
    }
    prow_flush(r);
}

static void panel_prepare(void)
{
    static const uint8_t label_rows[5] = { 0u, 3u, 6u, 8u, 11u };
    uint8_t max_rows, used = 0u;
    uint8_t t, i;

    if (shop_dirty && !pending) {
        /* Spread the whole shop redraw over the normal row budget. */
        shop_dirty = false;
        hud_dirty |= ROWBIT(ROW_ACTION) | ROWBIT(ROW_BULK) | ROWBIT(ROW_PRICE);
        for (t = 0u; t < BALL_TYPES; t++)
            hud_dirty |= ROWBIT((uint8_t)(ROW_TYPES + t));
    }
    if (s_qcount >= PROW_QUEUE) return;
    max_rows = gfx_sweep_active() ? 1u : PANEL_ROWS_PER_FRAME;
    if (max_rows > (uint8_t)(PROW_QUEUE - s_qcount))
        max_rows = (uint8_t)(PROW_QUEUE - s_qcount);

    if (used < max_rows && (hud_dirty & ROWBIT(1u))) { prow_clear(); prow_right(0u, PW, row_cash, TEXT_NORMAL); prow_flush(1u); hud_dirty &= ~ROWBIT(1u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(4u))) { prow_clear(); prow_right(0u, PW, row_stage, TEXT_NORMAL); prow_flush(4u); hud_dirty &= ~ROWBIT(4u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(7u))) { prow_clear(); prow_right(0u, PW, row_pp, TEXT_NORMAL); prow_flush(7u); hud_dirty &= ~ROWBIT(7u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(9u))) { prow_clear(); prow_right(0u, PW, row_dia, TEXT_NORMAL); prow_flush(9u); hud_dirty &= ~ROWBIT(9u); used++; }
    if (used < max_rows && (hud_dirty & ROWBIT(12u))) { prow_clear(); prow_right(0u, PW, row_total, TEXT_NORMAL); prow_flush(12u); hud_dirty &= ~ROWBIT(12u); used++; }
    /* The shop's price/action/bulk rows go before the type rows: on a
     * selection change the type rows carry the new cursor, and drawing
     * them first left the old price/action beside it for a couple of
     * frames (at 2 rows a frame, the four type rows went first). */
    if (used < max_rows && (hud_dirty & ROWBIT(ROW_PRICE))) {
        compose_price_row();
        hud_dirty &= ~ROWBIT(ROW_PRICE);
        used++;
    }
    if (used < max_rows && (hud_dirty & ROWBIT(ROW_ACTION))) {
        compose_action_row();
        hud_dirty &= ~ROWBIT(ROW_ACTION);
        used++;
    }
    if (used < max_rows && (hud_dirty & ROWBIT(ROW_BULK))) {
        compose_bulk_row();
        hud_dirty &= ~ROWBIT(ROW_BULK);
        used++;
    }
    for (t = 0u; t < BALL_TYPES; t++) {
        uint8_t r = (uint8_t)(ROW_TYPES + t);
        uint32_t bit = ROWBIT(r);
        if (used < max_rows && ((hud_dirty | label_dirty) & bit)) {
            compose_type_row(t, r);
            hud_dirty &= ~bit;
            label_dirty &= ~bit;
            used++;
        }
    }
    for (i = 0u; i < 5u && used < max_rows; i++) {
        uint8_t r = label_rows[i];
        if (label_dirty & ROWBIT(r)) {
            compose_label_row(r);
            label_dirty &= ~ROWBIT(r);
            used++;
        }
    }
}

void panel_draw(void) __banked
{
    uint8_t i;

    for (i = 0u; i < s_qcount; i++) {
        spark_vram_copy(SPARK_VRAM_TILEMAP_ENTRY(SPARK_LAYER_FOREGROUND, PX, (uint8_t)(PY + s_qrow[i])),
                        s_qdata[i], 0u, (uint16_t)(PW * 2u));
    }
    s_qcount = 0u;
}

static bool buy_one(void)
{
    if (sel_act == ACT_BALL) return econ_buy_ball(&run, &w, sel_type);
    if (sel_act == ACT_SELL) return econ_sell_ball(&run, &w, sel_type);
    return econ_buy_upgrade(&run, &w, sel_type, ACT_KIND(sel_act));
}

void panel_input(uint16_t pressed, uint16_t held) __banked
{
    bool type_prev = (pressed & (BTN_UP | BTN_L)) != 0u;
    bool type_next = (pressed & (BTN_DOWN | BTN_R)) != 0u;
    bool act_prev = (pressed & BTN_LEFT) != 0u;
    bool act_next = (pressed & BTN_RIGHT) != 0u;
    int8_t type_step = 0;
    int8_t act_step = 0;

    /* L/R are shoulder-button aliases for Up/Down. Aliases for the same
       direction move once; opposing directions cancel completely, so a
       no-op chord neither cancels a bulk buy nor redraws the shop. */
    if (type_prev && !type_next) type_step = -1;
    else if (type_next && !type_prev) type_step = 1;
    if (act_prev && !act_next) act_step = -1;
    else if (act_next && !act_prev) act_step = 1;

    /* bulk_sel indexes bulk_qty/bulk_name below, before any compose-time
     * clamp runs (and panel_input precedes panel_update in a frame):
     * keep it in range here; compose_bulk_row's clamp stays as a backstop. */
    if (bulk_sel > run.mods.bulk) bulk_sel = run.mods.bulk;
    if (type_step != 0 || act_step != 0)
        sound_play(SFX_MOVE);
    if (type_step < 0) {
        sel_type = (uint8_t)((sel_type + BALL_TYPES - 1u) % BALL_TYPES);
        pending = 0;
        shop_dirty = true;
    } else if (type_step > 0) {
        sel_type = (uint8_t)((sel_type + 1u) % BALL_TYPES);
        pending = 0;
        shop_dirty = true;
    }
    if (act_step < 0) {
        sel_act = (uint8_t)((sel_act + ACTS - 1u) % ACTS);
        pending = 0;
        shop_dirty = true;
    } else if (act_step > 0) {
        sel_act = (uint8_t)((sel_act + 1u) % ACTS);
        pending = 0;
        shop_dirty = true;
    }
    if ((pressed & (BTN_B | BTN_X)) && run.mods.bulk) {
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
