/*
 * Pause menu. Drawing is spread across frames: rows are marked dirty and at
 * most ROWS_PER_FRAME are redrawn per frame, and big numbers ("slots") are
 * formatted at most one per frame (formatting a large number can take more
 * than a frame, design.md section 4).
 */
#include "SMSlib.h"
#include "menu.h"
#include "panel.h"
#include "game.h"
#include "gfx.h"
#include "text.h"
#include "savegame.h"
#include "sound.h"
#include "flash.h"

#define MW 24u                  /* menu width: the playfield's columns */
#define ROWS_PER_FRAME 3u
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
#ifdef BB_DEBUG                         /* the debug ROM only (make DEBUG=1) */
       PG_DEBUG,
#endif
       PAGES };
enum { OPT_SOUND = 0, OPT_VOLUME, OPT_FLASHES, OPT_RESET, OPT_ITEMS };
/* Options page rows under the items: the RESET GAME confirmation. */
#define ROW_OPT_INFO (ROW_ITEMS + OPT_ITEMS + 1u)
#ifdef BB_DEBUG
enum { DBG_AUTOBUY = 0, DBG_PROFILER, DBG_NEXT, DBG_BALLS, DBG_CASH, DBG_DIAMONDS, DBG_PP,
       DBG_SAVE, DBG_CORRUPT, DBG_ERASE, DBG_ITEMS };
static uint8_t dbg_done = 0xFFu;    /* save item last used, marked DONE */
/* Debug page info rows, below the items. */
#define ROW_DBG_INFO (ROW_ITEMS + DBG_ITEMS + 1u)
#endif

#ifdef BB_DEBUG
static const char * const page_title[PAGES] = { "PRESTIGE", "UPGRADES", "DIAMONDS", "OPTIONS", "GLOSSARY", "HELP", "DEBUG" };
static const uint8_t page_items[PAGES] = { 1u, PU_COUNT, BALL_TYPES, OPT_ITEMS, 1u, 1u, DBG_ITEMS };
#else
static const char * const page_title[PAGES] = { "PRESTIGE", "UPGRADES", "DIAMONDS", "OPTIONS", "GLOSSARY", "HELP" };
static const uint8_t page_items[PAGES] = { 1u, PU_COUNT, BALL_TYPES, OPT_ITEMS, 1u, 1u };
#endif
static const char * const volume_name[SOUND_LEVELS] = { "LOW", "MED", "HIGH" };

static const char * const pu_name[PU_COUNT] = {
    "DAMAGE", "CASH", "HEAD START", "START BALLS", "CAPACITY", "BULK BUY",
};
static const char * const pu_desc[PU_COUNT][2] = {
    { "X1.25 DAMAGE PER LEVEL", "ALL BALL TYPES" },
    { "X1.25 CASH PER LEVEL", "FROM EVERY BRICK" },
    { "START 5 STAGES LATER", "FROM THE NEXT RUN" },
    { "+2 FREE BASIC BALLS", "FROM THE NEXT RUN" },
    { "+25 MAX BALLS A LEVEL", "UP TO 256" },
    { "BUY X10, X20, THEN MAX", "BUTTON 2 IN THE PANEL" },
};
static const char * const type_name[BALL_TYPES] = { "BAS", "HVY", "PSN", "SEK" };

static bool     is_open, between, confirm, mods_dirty;
static uint8_t  page, cursor, refresh;
static uint16_t shown_stage;
static uint32_t rows_dirty;
static uint8_t  slot_stale, slot_ok;
static BigNum   slot_val[SLOTS];
static char     slot_str[SLOTS][BN_HUD_LEN];

#define BIT(n) ((uint8_t)(1u << (n)))

bool menu_is_open(void) BB_BANKED      { return is_open; }
bool menu_between_runs(void) BB_BANKED { return between; }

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

    for (s = 0; s < SLOTS; s++)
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
 * Rows are composed in rowbuf (name-table entries) and written with one
 * tile-map copy, so a redrawn row never shows half-drawn or blank on screen
 * (writes land during active display). Column 23 stays blank as a gap
 * before the side panel.
 */
#define MW_USE 23u                  /* usable columns 0..22 */
#define VAL_X 11u                   /* right-aligned values: columns 11..22 */
#define VAL_W 12u

static uint16_t rowbuf[MW];

static void rb_clear(void)
{
    uint8_t i;
    for (i = 0; i < MW; i++) rowbuf[i] = TILE_BLANK | TILE_USE_SPRITE_PALETTE;
}

static void rb_text(uint8_t x, const char *s, uint8_t style)
{
    uint16_t base = (uint16_t)(style == TEXT_DIM ? TEXT_OFFSET_DIM : TEXT_OFFSET_NORMAL);
    while (*s && x < MW_USE) rowbuf[x++] = (uint16_t)(base + (uint8_t)*s++);
}

/* s right-aligned in the `width` columns starting at x (cut to width). */
static void rb_right(uint8_t x, uint8_t width, const char *s, uint8_t style)
{
    uint8_t n = 0;
    while (s[n]) n++;
    if (n > width) n = width;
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
        else if (confirm) rb_text(1, "PRESS 1 AGAIN TO END", TEXT_NORMAL);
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
        t = (uint8_t)(y - ROW_ITEMS);
        rb_cursor(t);
        rowbuf[1] = gfx_icon_tile(t, false);
        rb_text(3, type_name[t], TEXT_NORMAL);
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
        if (confirm) rb_text(1, "PRESS 1 AGAIN TO ERASE", TEXT_NORMAL);
        break;
    case ROW_OPT_INFO + 1u:
        if (confirm) rb_text(1, "ALL PROGRESS", TEXT_NORMAL);
        break;
    default:
        break;
    }
}

/* Glossary page: the abbreviations on screen, from row ROW_GLOSSARY. Rows
   are drawn from column 1 (22 columns). */
#define ROW_GLOSSARY 3u
static const char * const glossary[] = {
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
   boot and after RESET GAME, as nothing on screen says Pause opens the menu.
   Drawn like the glossary: from row ROW_GLOSSARY, column 1 (22 columns). */
static const char * const help[] = {
    "PRESS PAUSE TO OPEN",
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
    "BUTTON 1   BUY (HOLD)",
    "BUTTON 2   BULK AMOUNT",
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

#ifdef BB_DEBUG
/* Debug: +100 to a fixed-point economy value (cash, diamonds or PP). */
static void debug_add(BigNum *v)
{
    BigNum hundred;

    econ_fixed(&hundred, 100u);
    bn_add(v, v, &hundred);
}

static void row_debug(uint8_t y)
{
    switch (y) {
    case ROW_ITEMS + DBG_AUTOBUY:
        rb_cursor(DBG_AUTOBUY);
        rb_text(1, "AUTO BUY", TEXT_NORMAL);
        rb_right(PRICE_X, PRICE_W, autobuy ? "ON" : "OFF", TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_PROFILER:
        rb_cursor(DBG_PROFILER);
        rb_text(1, "PROFILER", TEXT_NORMAL);
        rb_right(PRICE_X, PRICE_W, profiler ? "ON" : "OFF", TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_NEXT:
        rb_cursor(DBG_NEXT);
        rb_text(1, "NEXT STAGE", between ? TEXT_DIM : TEXT_NORMAL);
        rb_u16_right(PRICE_X, PRICE_W, run.stage, between ? TEXT_DIM : TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_BALLS:
        rb_cursor(DBG_BALLS);
        rb_text(1, "+10 FREE BALLS", between ? TEXT_DIM : TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_CASH:
        rb_cursor(DBG_CASH);
        rb_text(1, "CASH X10", between ? TEXT_DIM : TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_DIAMONDS:
        rb_cursor(DBG_DIAMONDS);
        rb_text(1, "+100 DIAMONDS", TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_PP:
        rb_cursor(DBG_PP);
        rb_text(1, "+100 PP", TEXT_NORMAL);
        break;
    case ROW_ITEMS + DBG_SAVE:
    case ROW_ITEMS + DBG_CORRUPT:
    case ROW_ITEMS + DBG_ERASE: {
        static const char * const name[3] = { "SAVE NOW", "CORRUPT SAVE", "ERASE SAVES" };
        uint8_t item = (uint8_t)(y - ROW_ITEMS);
        rb_cursor(item);
        rb_text(1, name[item - DBG_SAVE], TEXT_NORMAL);
        /* after corrupt/erase saving stops (savegame.h): reset to test it */
        if (item == dbg_done)
            rb_right(PRICE_X, PRICE_W, item == DBG_SAVE ? "DONE" : "RESET", TEXT_NORMAL);
        break;
    }
    case ROW_DBG_INFO:
        rb_text(1, "REAL BALLS", TEXT_NORMAL);
        rb_u16_right(PRICE_X, PRICE_W, w.nballs, TEXT_NORMAL);
        break;
    case ROW_DBG_INFO + 1u:
        rb_text(1, "OWNED BALLS", TEXT_NORMAL);
        rb_u16_right(PRICE_X, PRICE_W, game_owned_total(), TEXT_NORMAL);
        break;
    case ROW_DBG_INFO + 2u:                 /* detected at boot */
        rb_text(1, "TV SYSTEM", TEXT_NORMAL);
        rb_right(PRICE_X, PRICE_W, tv_pal ? "PAL" : "NTSC", TEXT_NORMAL);
        break;
    default:
        break;
    }
}
#endif

static void draw_menu_row(uint8_t y)
{
    rb_clear();
    if (y == 0u) {
        row_title();
    } else if (y == ROW_HINT) {
        if (between) rb_text(0, "CLOSE MENU TO START RUN", TEXT_NORMAL);
        else if (page == PG_GLOSSARY || page == PG_HELP) rb_text(0, "       2:CLOSE  <>:PAGE", TEXT_DIM);
        else rb_text(0, page >= PG_OPTIONS ? "1:OK   2:CLOSE  <>:PAGE" : "1:BUY  2:CLOSE  <>:PAGE", TEXT_DIM);
    } else if (y == ROW_BALANCE) {
        static const char * const label[] = { "PP", "PP", "DIAMONDS", "", "", "", "" };   /* by page */
        rb_text(1, label[page], TEXT_NORMAL);
        if (slot_ok & BIT(SLOT_BALANCE)) rb_right(VAL_X, VAL_W, slot_str[SLOT_BALANCE], TEXT_NORMAL);
    } else {
        switch (page) {
        case PG_PRESTIGE: row_prestige(y); break;
        case PG_UPGRADES: row_upgrades(y); break;
        case PG_DIAMONDS: row_diamonds(y); break;
        case PG_OPTIONS:  row_options(y); break;
        case PG_GLOSSARY: row_glossary(y); break;
        case PG_HELP:     row_help(y); break;
#ifdef BB_DEBUG
        default:          row_debug(y); break;
#endif
        }
    }
    SMS_loadTileMap(0, y, rowbuf, sizeof(rowbuf));
}

static void draw_some_rows(void)
{
    uint8_t y, n = 0;

    for (y = 0; y < 24u && n < ROWS_PER_FRAME; y++) {
        if (rows_dirty & ((uint32_t)1u << y)) {
            rows_dirty &= ~((uint32_t)1u << y);
            draw_menu_row(y);
            n++;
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
    shown_stage = run.stage;
}

void menu_open(void) BB_BANKED
{
    is_open = true;
    refresh = 0;
    enter_page(page);
}

void menu_close(void) BB_BANKED
{
    is_open = false;
    confirm = false;
    if (between) {
        between = false;
        meta_start_run(&meta, &run, &w);    /* with everything just bought */
    } else if (mods_dirty) {
        meta_reapply(&meta, &run, &w);
    }
    mods_dirty = false;
    savegame_write(false);
    panel_shop_dirty();
    panel_update(true);
    game_redraw_field();
}

void menu_open_help(void) BB_BANKED
{
    is_open = true;
    refresh = 0;
    enter_page(PG_HELP);
}

void menu_open_between(void) BB_BANKED
{
    is_open = true;
    between = true;
    refresh = 0;
    enter_page(PG_HELP);                /* like every boot; UPGRADES is a page away */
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
#ifdef BB_DEBUG
    default:
        sound_play(SFX_MOVE);
        if (cursor == DBG_AUTOBUY) autobuy = !autobuy;
        else if (cursor == DBG_PROFILER) {
            profiler = !profiler;
            if (!profiler) gfx_profile_colour(RGB(0, 0, 0));
        } else if (cursor == DBG_DIAMONDS) {
            debug_add(&meta.diamonds);
            panel_shop_dirty();
        } else if (cursor == DBG_PP) {
            debug_add(&meta.pp);
        } else if (cursor >= DBG_SAVE) {
            if (cursor == DBG_SAVE) savegame_write(between);
            else if (cursor == DBG_CORRUPT) savegame_corrupt_newest();
            else savegame_erase();
            if (dbg_done != 0xFFu) rows_dirty |= (uint32_t)1u << (ROW_ITEMS + dbg_done);
            dbg_done = cursor;
        } else if (between) {
            /* no run to add to */
        } else if (cursor == DBG_NEXT) {
            /* skip to the next layout: the field redraws when the menu
               closes (menu_close) */
            econ_next_stage(&run, &w);
        } else if (cursor == DBG_CASH) {
            /* x10, plus 100 so it also works from zero */
            bn_mul_u16(&run.cash, &run.cash, 10u);
            debug_add(&run.cash);
            panel_shop_dirty();
        } else {
            game_add_free_balls(10u);
            panel_shop_dirty();
            rows_dirty |= (uint32_t)3u << ROW_DBG_INFO;
        }
        rows_dirty |= (uint32_t)1u << (ROW_ITEMS + cursor);
        return;
#endif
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
#ifdef BB_DEBUG
    else if (page == PG_DEBUG) {
        rows_dirty |= (uint32_t)3u << ROW_DBG_INFO;
    }
#endif
}

void menu_frame(uint16_t pressed) BB_BANKED
{
    uint8_t old = cursor;

    if (pressed & PORT_A_KEY_2) { menu_close(); return; }
    if (pressed & (PORT_A_KEY_UP | PORT_A_KEY_DOWN | PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT))
        sound_play(SFX_MOVE);
    if (pressed & PORT_A_KEY_LEFT)  enter_page((uint8_t)((page + PAGES - 1u) % PAGES));
    if (pressed & PORT_A_KEY_RIGHT) enter_page((uint8_t)((page + 1u) % PAGES));
    if (pressed & PORT_A_KEY_UP)   cursor = (uint8_t)((cursor + page_items[page] - 1u) % page_items[page]);
    if (pressed & PORT_A_KEY_DOWN) cursor = (uint8_t)((cursor + 1u) % page_items[page]);
    if (cursor != old) {
        confirm = false;
        /* old and new cursor rows, and the description under the items */
        rows_dirty |= ((uint32_t)1u << (ROW_ITEMS + old)) | ((uint32_t)1u << (ROW_ITEMS + cursor))
                    | ((uint32_t)3u << (ROW_ITEMS + page_items[page] + 1u));
    }
    if (pressed & PORT_A_KEY_1) activate();

    if (++refresh >= REFRESH_FRAMES) {
        refresh = 0;
        refresh_live();
    }
    format_one_slot();
    draw_some_rows();
}
