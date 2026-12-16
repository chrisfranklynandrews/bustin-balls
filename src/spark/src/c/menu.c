/*
 * Pause menu (port of src/sms/menu.c, release pages only - no DEBUG page
 * on Spark yet). Drawing is spread across frames: rows are marked dirty
 * and at most ROWS_PER_FRAME are redrawn per frame (in VBlank), and big
 * numbers ("slots") are formatted at most one per frame (CPU part).
 *
 * The window background is solid black tiles on the main layer over the
 * field (gfx_menu_bg); text and icons are foreground-layer writes over
 * it (their transparent pixels show the black), so balls are hidden
 * while open (gfx_hide_balls) - sprites draw in front of layer 0.
 * Column 23 of the window stays blank as a gap before the side panel.
 */
#include <spark/input.h>
#include <spark/text.h>
#include <spark/video.h>

#include "menu.h"
#include "panel.h"
#include "game.h"
#include "gfx.h"
#include "text.h"
#include "savegame.h"
#include "sound.h"
#include "flash.h"

/* Spark bank 1 (SMS bank 2): see menu.h. */
#pragma codeseg BANK1
#pragma constseg BANK1

#define MW 24u                  /* menu width: the playfield's columns */
#define MX GFX_FIELD_X
#define MY GFX_FIELD_Y
/* 1 row a frame: rows are composed in RAM and DMA'd (cheap), but slot
   formatting shares the frame, and one row a frame keeps the VBlank
   window comfortably clear beside the field/panel draws. */
#define ROWS_PER_FRAME 1u
#define ALL_ROWS 0x00FFFFFFuL
#define ROW_BALANCE 2u
#define ROW_ITEMS 4u
#define ROW_HINT 23u
#define PRICE_X 15u
#define PRICE_W 8u
#define REFRESH_FRAMES 30u

/* Slots 0..5: the page's item prices; SLOT_BALANCE: the page's currency. */
#define SLOTS 8u
#define SLOT_BALANCE 7u
#define STAR_LIMIT 255u

enum { PG_PRESTIGE = 0, PG_UPGRADES, PG_DIAMONDS, PG_OPTIONS, PG_GLOSSARY, PG_HELP,
       PAGES };
enum { OPT_SOUND = 0, OPT_VOLUME, OPT_FLASHES, OPT_RESET, OPT_ITEMS };
/* Options page rows under the items: the RESET GAME confirmation. */
#define ROW_OPT_INFO (ROW_ITEMS + OPT_ITEMS + 1u)

static const char *const page_title[PAGES] = { "PRESTIGE", "UPGRADES", "DIAMONDS", "OPTIONS", "GLOSSARY", "HELP" };
static const uint8_t page_items[PAGES] = { 1u, PU_COUNT, BALL_TYPES, OPT_ITEMS, 1u, 1u };
static const char *const volume_name[SOUND_LEVELS] = { "LOW", "MED", "HIGH" };

static const char *const pu_name[PU_COUNT] = {
    "DAMAGE", "CASH", "HEAD START", "START BALLS", "CAPACITY", "BULK BUY",
};
static const char *const pu_desc[PU_COUNT][2] = {
    { "X1.25 DAMAGE PER LEVEL", "ALL BALL TYPES" },
    { "X1.25 CASH PER LEVEL", "FROM EVERY BRICK" },
    { "START 5 STAGES LATER", "FROM THE NEXT RUN" },
    { "+2 FREE BASIC BALLS", "FROM THE NEXT RUN" },
    { "+25 MAX BALLS A LEVEL", "UP TO 256" },
    { "BUY X10, X20, THEN MAX", "BUTTON B IN THE PANEL" },
};


static bool     is_open, between, confirm, mods_dirty;
static uint8_t  page, cursor, refresh;
/* Deferred VRAM work: menu_open/menu_close run in the CPU part, but VRAM
 * writes land only in VBlank, so menu_draw (the VBlank part) does them:
 * on open the window background and hidden balls, on close the window's
 * foreground text and icons, a few rows a frame. */
static uint8_t  s_bg_pending;
static uint8_t  s_clear_rows;
#define CLEAR_ROWS_PER_FRAME 6u
static uint16_t shown_stage;
static uint32_t rows_dirty;
static uint8_t  slot_stale, slot_ok;
static uint8_t  save_notice_shown;
static BigNum   slot_val[SLOTS];
static char     slot_str[SLOTS][BN_HUD_LEN];

#define BIT(n) ((uint8_t)(1u << (n)))

bool menu_is_open(void) __banked { return is_open; }
bool menu_between_runs(void) __banked { return between; }
uint8_t menu_page(void) __banked { return page; }

static bool type_unlocked(uint8_t t) { return (meta.unlocked >> t) & 1u; }

/* ---- slots: the numbers each page shows ---- */

static bool slot_value(uint8_t s, BigNum *out)
{
    if (s == SLOT_BALANCE) {
        if (page == PG_PRESTIGE || page == PG_UPGRADES) { *out = meta.pp; return true; }
        if (page == PG_DIAMONDS) { *out = meta.diamonds; return true; }
        return false;
    }
    switch (page) {
    case PG_PRESTIGE:
        if (s != 0u || between) return false;
        *out = run.pp_gain;
        return true;
    case PG_UPGRADES:
        if (s >= PU_COUNT || meta_upgrade_maxed(&meta, s)) return false;
        meta_upgrade_price(&meta, s, out);
        return true;
    case PG_DIAMONDS:
        if (s >= BALL_TYPES) return false;
        if (!type_unlocked(s)) { meta_unlock_price(s, out); return true; }
        if (meta.stars[s] >= STAR_LIMIT) return false;
        meta_star_price(&meta, s, out);
        return true;
    default:
        return false;
    }
}

static uint8_t slot_row(uint8_t s)
{
    if (s == SLOT_BALANCE) return ROW_BALANCE;
    if (page == PG_PRESTIGE) return 6u;
    return (uint8_t)(ROW_ITEMS + s);
}

static uint32_t item_rows(void)
{
    return (((uint32_t)1u << page_items[page]) - 1u) << ROW_ITEMS;
}

static void format_one_slot(void)
{
    uint8_t s;
    BigNum old;

    for (s = 0u; s < SLOTS; s++)
        if (slot_stale & BIT(s)) break;
    if (s == SLOTS) return;
    slot_stale &= (uint8_t)~BIT(s);
    old = slot_val[s];
    if (slot_value(s, &slot_val[s])) {
        econ_format_hud(slot_str[s], &slot_val[s]);
        slot_ok |= BIT(s);
    } else {
        slot_ok &= (uint8_t)~BIT(s);
    }
    rows_dirty |= (uint32_t)1u << slot_row(s);
    /* a new balance changes which prices are affordable */
    if (s == SLOT_BALANCE && bn_cmp(&old, &slot_val[s]) != 0 && page != PG_PRESTIGE)
        rows_dirty |= item_rows();
}

/*
 * Rows are composed in rowbuf (tilemap entries) and DMA'd in one copy,
 * so a redrawn row never costs per-character port writes (145 cycles a
 * byte through spark_text_print) - the SMS design, kept for the same
 * reason. Column 23 stays blank as a gap before the side panel.
 */
#define MW_USE 23u                  /* usable columns 0..22 */
#define VAL_X 11u                   /* right-aligned values: columns 11..22 */
#define VAL_W 12u

static uint8_t s_rowbuf[MW_USE * 2u];

static void rb_clear(void)
{
    uint8_t i;
    uint8_t attr = (uint8_t)SPARK_TEXT_ATTRIBUTES;
    for (i = 0u; i < MW_USE; i++) {
        s_rowbuf[i * 2u] = 32u; /* space */
        s_rowbuf[i * 2u + 1u] = attr;
    }
}

static void rb_text(uint8_t x, const char *s, uint8_t style)
{
    uint8_t attr = text_style_attr(style);
    while (*s && x < MW_USE) {
        s_rowbuf[x * 2u] = (uint8_t)*s++;
        s_rowbuf[x * 2u + 1u] = attr;
        x = (uint8_t)(x + 1u);
    }
}

/* s right-aligned in the `width` columns starting at x (cut to width).
   Too wide: keep the tail, not the head - a big number's magnitude is in
   its exponent (e.g. 1.23e19737), which a head cut would drop. */
static void rb_right(uint8_t x, uint8_t width, const char *s, uint8_t style)
{
    uint8_t n = 0;
    while (s[n]) n++;
    if (n > width) {
        s += (uint8_t)(n - width);
        n = width;
    }
    rb_text((uint8_t)(x + width - n), s, style);
}

static void rb_u16_right(uint8_t x, uint8_t width, uint16_t v, uint8_t style)
{
    char buf[6];
    (void)text_u16(buf, v);
    rb_right(x, width, buf, style);
}

/* Price of slot s in the price columns: grey if `balance` can't pay, `none`
   if the slot has no number (maxed). Nothing until the slot is formatted. */
static void rb_price(uint8_t s, const BigNum *balance, const char *none)
{
    if (slot_stale & BIT(s)) return;
    if (slot_ok & BIT(s))
        rb_right(PRICE_X, PRICE_W, slot_str[s],
                 bn_cmp(balance, &slot_val[s]) >= 0 ? TEXT_NORMAL : TEXT_DIM);
    else
        rb_right(PRICE_X, PRICE_W, none, TEXT_DIM);
}

static void rb_cursor(uint8_t item)
{
    if (item == cursor) rb_text(0, ">", TEXT_NORMAL);
}

/* ---- rows ---- */

static void row_title(void)
{
    uint8_t n = 0;
    while (page_title[page][n]) n++;
    rb_text(0, "<", TEXT_NORMAL);
    rb_text((uint8_t)((MW_USE - n) / 2u), page_title[page], TEXT_NORMAL);
    rb_text(MW_USE - 1u, ">", TEXT_NORMAL);
}

static void row_prestige(uint8_t y)
{
    bool can = meta_can_prestige(&run);

    switch (y) {
    case 4:
        rb_text(1, between ? "NEXT RUN" : "RUN", TEXT_NORMAL);
        rb_u16_right(VAL_X, VAL_W, (uint16_t)(meta.prestiges + 1u), TEXT_NORMAL);
        break;
    case 5:
        if (between) break;
        rb_text(1, "STAGE", TEXT_NORMAL);
        rb_u16_right(VAL_X, VAL_W, run.stage, TEXT_NORMAL);
        break;
    case 6:
        if (between) break;
        rb_text(1, "PP GAIN", can ? TEXT_NORMAL : TEXT_DIM);
        if (slot_ok & BIT(0)) rb_right(VAL_X, VAL_W, slot_str[0], can ? TEXT_NORMAL : TEXT_DIM);
        break;
    case 7:
        rb_text(1, "BEST STAGE", TEXT_NORMAL);
        rb_u16_right(VAL_X, VAL_W, meta.best_stage, TEXT_NORMAL);
        break;
    case 9:
        if (between) rb_text(1, "RUN ENDED", TEXT_NORMAL);
        else if (can) { rb_cursor(0); rb_text(1, "PRESTIGE NOW", TEXT_NORMAL); }
        else rb_text(1, "PRESTIGE AT STAGE 25", TEXT_DIM);
        break;
    case 10:
        if (between) rb_text(1, "SPEND PP AND DIAMONDS,", TEXT_NORMAL);
        else if (confirm) rb_text(1, "PRESS A AGAIN TO END", TEXT_NORMAL);
        break;
    case 11:
        if (between) rb_text(1, "THEN CLOSE THE MENU", TEXT_NORMAL);
        else if (confirm) rb_text(1, "THIS RUN", TEXT_NORMAL);
        break;
    default:
        break;
    }
}

static void row_upgrades(uint8_t y)
{
    uint8_t i;

    if (y >= ROW_ITEMS && y < ROW_ITEMS + PU_COUNT) {
        i = (uint8_t)(y - ROW_ITEMS);
        rb_cursor(i);
        rb_text(1, pu_name[i], TEXT_NORMAL);
        rb_u16_right(12, 3, meta.level[i], TEXT_NORMAL);
        rb_price(i, &meta.pp, "MAX");
    } else if (y == ROW_ITEMS + PU_COUNT + 1u || y == ROW_ITEMS + PU_COUNT + 2u) {
        rb_text(1, pu_desc[cursor][y - (ROW_ITEMS + PU_COUNT + 1u)], TEXT_DIM);
    }
}

static void row_diamonds(uint8_t y)
{
    uint8_t t;

    if (y >= ROW_ITEMS && y < ROW_ITEMS + BALL_TYPES) {
        uint16_t icon;
        t = (uint8_t)(y - ROW_ITEMS);
        rb_cursor(t);
        icon = (uint16_t)(TILE_ICON_BASE_SPRK + t * 2u);
        s_rowbuf[2u] = SPARK_TILE_LOW(icon);
        s_rowbuf[3u] = spark_tile_entry_attributes(icon, GFX_PAL_BANK_ICON, 0u);
        rb_text(3, bb_type_name[t], TEXT_NORMAL);
        if (type_unlocked(t)) {
            rb_text(7, "STAR", TEXT_NORMAL);
            rb_u16_right(12, 3, meta.stars[t], TEXT_NORMAL);
        } else {
            rb_text(7, "UNLOCK", TEXT_NORMAL);
        }
        rb_price(t, &meta.diamonds, "MAX");
    } else if (y == ROW_ITEMS + BALL_TYPES + 1u) {
        rb_text(1, type_unlocked(cursor) ? "STAR: X1.5 DAMAGE" : "UNLOCK THIS BALL TYPE", TEXT_DIM);
    } else if (y == ROW_ITEMS + BALL_TYPES + 2u) {
        rb_text(1, type_unlocked(cursor) ? "FOR THIS BALL TYPE" : "TO BUY IT IN RUNS", TEXT_DIM);
    }
}

/* 0 none, 1 a failed write is dirty, 2 the boot save is unreadable. */
static uint8_t save_notice(void)
{
    if (savegame_unreadable()) return 2u;
    if (savegame_write_dirty()) return 1u;
    return 0u;
}

static void row_options(uint8_t y)
{
    switch (y) {
    case ROW_ITEMS + OPT_SOUND:
        rb_cursor(OPT_SOUND);
        rb_text(1, "SOUND", TEXT_NORMAL);
        rb_right(PRICE_X, PRICE_W, sound_enabled ? "ON" : "OFF", TEXT_NORMAL);
        break;
    case ROW_ITEMS + OPT_VOLUME:
        rb_cursor(OPT_VOLUME);
        rb_text(1, "VOLUME", sound_enabled ? TEXT_NORMAL : TEXT_DIM);
        rb_right(PRICE_X, PRICE_W, volume_name[sound_volume], sound_enabled ? TEXT_NORMAL : TEXT_DIM);
        break;
    case ROW_ITEMS + OPT_FLASHES:
        rb_cursor(OPT_FLASHES);
        rb_text(1, "SCREEN FLASHES", TEXT_NORMAL);
        rb_right(PRICE_X, PRICE_W, flash_on ? "ON" : "OFF", TEXT_NORMAL);
        break;
    case ROW_ITEMS + OPT_RESET:
        rb_cursor(OPT_RESET);
        rb_text(1, "RESET GAME", TEXT_NORMAL);
        break;
    case ROW_OPT_INFO:
        if (confirm) rb_text(1, "PRESS A AGAIN TO ERASE", TEXT_NORMAL);
        else if (savegame_unreadable()) rb_text(1, "SAVE UNREADABLE", TEXT_DIM);
        else if (savegame_write_dirty()) rb_text(1, "SAVE ERROR", TEXT_DIM);
        break;
    case ROW_OPT_INFO + 1u:
        if (confirm) rb_text(1, "ALL PROGRESS", TEXT_NORMAL);
        else if (savegame_unreadable()) rb_text(1, "OLD SAVE KEPT", TEXT_DIM);
        else if (savegame_write_dirty()) rb_text(1, "RETRYING", TEXT_DIM);
        break;
    default:
        break;
    }
}

/* Glossary page: the abbreviations on screen, from row ROW_GLOSSARY. Rows
   are drawn from column 1 (22 columns). */
#define ROW_GLOSSARY 3u
static const char *const glossary[] = {
    "PP    PRESTIGE POINTS",
    "DIA   DIAMONDS",
    "BAS   BASIC BALL",
    "HVY   HEAVY BALL",
    "PSN   POISON BALL",
    "SEK   SEEKING BALL",
    "SPD   SPEED UPGRADE",
    "POW   POWER UPGRADE",
    "BALL+ BUY A BALL",
    "BALL- SELL A BALL",
    "x10   BUY 10 AT ONCE",
    "",
    "NUMBERS",
    "K THOUSAND  M MILLION",
    "B BILLION   T TRILLION",
    "q 10^15     Q 10^18",
    "s 10^21     S 10^24",
    "1.2e30 = 1.2 X 10^30",
};
#define GLOSSARY_ROWS (sizeof glossary / sizeof glossary[0])

static void row_glossary(uint8_t y)
{
    if (y >= ROW_GLOSSARY && y < ROW_GLOSSARY + GLOSSARY_ROWS)
        rb_text(1, glossary[y - ROW_GLOSSARY], y == ROW_GLOSSARY + 12u ? TEXT_DIM : TEXT_NORMAL);
}

/* Help page: what the game is and how to play it. Shown first at every
   boot and after RESET GAME, as nothing on screen says Start opens the menu.
   Drawn like the glossary: from row ROW_GLOSSARY, column 1 (22 columns). */
static const char *const help[] = {
    "PRESS START TO OPEN",
    "THIS MENU AT ANY TIME:",
    "UPGRADES, DIAMONDS,",
    "PRESTIGE AND OPTIONS.",
    "",
    "THE GAME PLAYS ITSELF.",
    "BRICKS PAY CASH: SPEND",
    "IT IN THE SIDE PANEL.",
    "",
    "UP/DOWN    BALL TYPE",
    "LEFT/RIGHT WHAT TO BUY",
    "BUTTON A   BUY (HOLD)",
    "BUTTON B   BULK AMOUNT",
    "",
    "DIAMOND BRICKS UNLOCK",
    "NEW BALL TYPES.",
    "PRESTIGE FROM STAGE 25",
    "FOR LASTING UPGRADES.",
};
#define HELP_ROWS (sizeof help / sizeof help[0])

static void row_help(uint8_t y)
{
    if (y >= ROW_GLOSSARY && y < ROW_GLOSSARY + HELP_ROWS)
        rb_text(1, help[y - ROW_GLOSSARY], TEXT_NORMAL);
}

static void enter_page(uint8_t p);

/* RESET GAME: a new game from nothing; the options stay. The menu stays
   open on HELP, as for a new game at boot. */
static void reset_game(void)
{
    savegame_reset();
    panel_reset();                          /* a bulk buy may still be queued */
    meta_init(&meta);
    between = false;
    mods_dirty = false;
    meta_start_run(&meta, &run, &w);
    sound_play(SFX_STAGE);
    savegame_write(false);
    panel_shop_dirty();
    panel_update(true);                     /* the panel shows beside the menu */
    enter_page(PG_HELP);                    /* a new game: how to play (closing redraws) */
}

static void draw_menu_row(uint8_t y)
{
    rb_clear();
    if (y == 0u) {
        row_title();
    } else if (y == ROW_HINT) {
        uint8_t notice = save_notice();
        if (notice == 2u) rb_text(0, "SAVE UNREADABLE", TEXT_DIM);
        else if (notice == 1u) rb_text(0, "SAVE ERROR - RETRYING", TEXT_DIM);
        else if (between) rb_text(0, "CLOSE MENU TO START RUN", TEXT_NORMAL);
        else if (page == PG_GLOSSARY || page == PG_HELP) rb_text(0, "  B:CLOSE  <>:PAGE", TEXT_DIM);
        else rb_text(0, page >= PG_OPTIONS ? "A:OK   B:CLOSE  <>:PAGE" : "A:BUY  B:CLOSE  <>:PAGE", TEXT_DIM);
    } else if (y == ROW_BALANCE) {
        static const char *const label[] = { "PP", "PP", "DIAMONDS", "", "", "" };   /* by page */
        rb_text(1, label[page], TEXT_NORMAL);
        if (slot_ok & BIT(SLOT_BALANCE)) rb_right(VAL_X, VAL_W, slot_str[SLOT_BALANCE], TEXT_NORMAL);
    } else {
        switch (page) {
        case PG_PRESTIGE: row_prestige(y); break;
        case PG_UPGRADES: row_upgrades(y); break;
        case PG_DIAMONDS: row_diamonds(y); break;
        case PG_OPTIONS:  row_options(y); break;
        case PG_GLOSSARY: row_glossary(y); break;
        default:          row_help(y); break;
        }
    }
    spark_vram_copy(SPARK_VRAM_TILEMAP_ENTRY(SPARK_LAYER_FOREGROUND, MX, (uint8_t)(MY + y)),
                    s_rowbuf, 0u, (uint16_t)(MW_USE * 2u));
}

static void draw_some_rows(void)
{
    uint8_t y, n = 0;

    for (y = 0u; y < 24u && n < ROWS_PER_FRAME; y++) {
        if (rows_dirty & ((uint32_t)1u << y)) {
            rows_dirty &= ~((uint32_t)1u << y);
            draw_menu_row(y);
            n = (uint8_t)(n + 1u);
        }
    }
}

/* ---- control ---- */

static void enter_page(uint8_t p)
{
    page = p;
    cursor = 0;
    confirm = false;
    rows_dirty = ALL_ROWS;
    slot_stale = 0xFFu;
    slot_ok = 0u; /* the last page's formatted values are not this page's */
    shown_stage = run.stage;
    save_notice_shown = save_notice();
}

static void open_page(uint8_t p)
{
    is_open = true;
    refresh = 0;
    s_bg_pending = 1u;      /* drawn by menu_draw, in VBlank */
    s_clear_rows = 0u;
    panel_cancel_pending(); /* a bulk buy must not run against a later run */
    enter_page(p);
}

void menu_open(void) __banked
{
    open_page(page);
}

void menu_close(void) __banked
{
    is_open = false;
    confirm = false;
    s_bg_pending = 0u;
    s_clear_rows = 24u;     /* clear the text window, in VBlank */
    if (between) {
        between = false;
        meta_start_run(&meta, &run, &w);    /* with everything just bought */
        gfx_shake(GFX_SHAKE_STAGE);
    } else if (mods_dirty) {
        meta_reapply(&meta, &run, &w);
    }
    mods_dirty = false;
    savegame_write(false);
    panel_shop_dirty();
    /* Forces a panel refresh in one go: four bignum formats at most, a
     * one-frame hitch after a long run - accepted (the panel then redraws
     * over its own row budget). */
    panel_update(true);
    gfx_request_redraw(&w);
}

void menu_open_help(void) __banked
{
    open_page(PG_HELP);
}

void menu_open_between(void) __banked
{
    open_page(PG_HELP);                 /* like every boot; UPGRADES is a page away */
    between = true;
}

/* Something was bought: prices, balance and affordability change. */
static void bought(uint8_t item)
{
    sound_play(SFX_BUY);
    mods_dirty = true;
    slot_stale |= (uint8_t)(BIT(item) | BIT(SLOT_BALANCE));
    rows_dirty |= item_rows() | ((uint32_t)1u << ROW_BALANCE);
    savegame_write(between);            /* permanent progress: keep it at once */
}

static void activate(void)
{
    switch (page) {
    case PG_PRESTIGE:
        if (between || !meta_can_prestige(&run)) { sound_play(SFX_DENY); return; }
        if (!confirm) {
            confirm = true;
            sound_play(SFX_MOVE);
            rows_dirty |= ((uint32_t)1u << 10) | ((uint32_t)1u << 11);
            return;
        }
        (void)meta_end_run(&meta, &run, &w);
        sound_play(SFX_PRESTIGE);
        flash_start();
        between = true;
        savegame_write(true);               /* PP banked: survives a power-off in the shop */
        enter_page(PG_UPGRADES);            /* straight to spending the PP */
        return;
    case PG_UPGRADES:
        if (meta_buy_upgrade(&meta, cursor)) bought(cursor);
        else sound_play(SFX_DENY);
        return;
    case PG_DIAMONDS:
        if (type_unlocked(cursor) ? meta_buy_star(&meta, cursor) : meta_buy_unlock(&meta, cursor)) {
            bought(cursor);
            rows_dirty |= (uint32_t)0xFu << (ROW_ITEMS + BALL_TYPES);   /* description */
        } else {
            sound_play(SFX_DENY);
        }
        return;
    case PG_GLOSSARY:
    case PG_HELP:
        return;                                 /* nothing to pick */
    case PG_OPTIONS:
        if (cursor != OPT_RESET && confirm) {   /* never leave the warning armed */
            confirm = false;
            rows_dirty |= (uint32_t)3u << ROW_OPT_INFO;
        }
        if (cursor == OPT_SOUND) {
            sound_enabled = !sound_enabled;
            rows_dirty |= item_rows();          /* VOLUME greys out with it */
        } else if (cursor == OPT_VOLUME) {
            if (!sound_enabled) { sound_play(SFX_DENY); return; }
            sound_set_volume((uint8_t)((sound_volume + 1u) % SOUND_LEVELS));
        } else if (cursor == OPT_FLASHES) {
            flash_on = !flash_on;
        } else if (!confirm) {
            confirm = true;
            sound_play(SFX_MOVE);
            rows_dirty |= (uint32_t)3u << ROW_OPT_INFO;
            return;
        } else {
            reset_game();
            return;
        }
        options_save();
        sound_play(SFX_MOVE);                   /* at the new setting */
        rows_dirty |= (uint32_t)1u << (ROW_ITEMS + cursor);
        return;
    default:
        return;
    }
}

/* Values that change while the menu is open (the game keeps running). */
static void refresh_live(void)
{
    if (page == PG_PRESTIGE && !between) {
        rows_dirty |= (uint32_t)0x2F0u;             /* rows 4-7 and 9 */
        if (run.stage != shown_stage) {             /* reformat only when it changes */
            shown_stage = run.stage;
            slot_stale |= BIT(0);
        }
    } else if (page == PG_DIAMONDS) {
        slot_stale |= BIT(SLOT_BALANCE);            /* diamonds bank during the run */
    }
}

void menu_input(uint16_t pressed) __banked
{
    uint8_t old = cursor;

    if (pressed & BTN_B) { menu_close(); return; }
    if (pressed & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT))
        sound_play(SFX_MOVE);
    if (pressed & BTN_LEFT)  enter_page((uint8_t)((page + PAGES - 1u) % PAGES));
    if (pressed & BTN_RIGHT) enter_page((uint8_t)((page + 1u) % PAGES));
    if (pressed & BTN_UP)   cursor = (uint8_t)((cursor + page_items[page] - 1u) % page_items[page]);
    if (pressed & BTN_DOWN) cursor = (uint8_t)((cursor + 1u) % page_items[page]);
    if (cursor != old) {
        confirm = false;
        /* old and new cursor rows, and the description under the items */
        rows_dirty |= ((uint32_t)1u << (ROW_ITEMS + old)) | ((uint32_t)1u << (ROW_ITEMS + cursor))
                    | ((uint32_t)3u << (ROW_ITEMS + page_items[page] + 1u));
    }
    if (pressed & BTN_A) activate();
}

void menu_cpu(void) __banked
{
    uint8_t notice = save_notice();

    if (notice != save_notice_shown) {
        save_notice_shown = notice;
        rows_dirty |= (uint32_t)1u << ROW_HINT;
        if (page == PG_OPTIONS) rows_dirty |= (uint32_t)3u << ROW_OPT_INFO;
    }
    if (++refresh >= REFRESH_FRAMES) {
        refresh = 0;
        refresh_live();
    }
    format_one_slot();
}

void menu_draw(void) __banked
{
    if (s_bg_pending) {
        s_bg_pending = 0u;
        gfx_menu_bg();
        gfx_hide_balls();
    }
    if (s_clear_rows > 0u) {
        uint8_t n = 0u;
        while (n < CLEAR_ROWS_PER_FRAME && s_clear_rows > 0u) {
            spark_tilemap_fill(SPARK_LAYER_FOREGROUND, MX,
                               (uint8_t)(MY + 24u - s_clear_rows), MW_USE, 1u,
                               32u, SPARK_TEXT_ATTRIBUTES);
            s_clear_rows--;
            n = (uint8_t)(n + 1u);
        }
    }
    if (is_open) draw_some_rows();
}
