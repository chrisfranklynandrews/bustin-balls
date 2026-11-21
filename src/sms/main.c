/*
 * Master System front-end, Phase 2: the real core simulation on screen.
 *
 *   Button 1: buy the cheapest affordable thing (one purchase)
 *   Button 2: toggle auto-buy (the greedy bot, on by default)
 *   Up:       debug cheat - 10 free balls (unlocked types)
 *   Down:     debug - prestige now (stage 25+); the bot spends PP and diamonds
 *   Pause:    toggle the CPU profiler band
 * Up to MAX_BALLS owned balls are all real; beyond that MAX_BALLS stay real
 * and the rest become hidden hits (Phase 3).
 *
 * Profiler: BG colour 0 turns blue while the simulation runs and red while
 * drawing. Work starts at vblank, so any band visible at the top of the
 * screen is time spent past the vblank period.
 */
#include "SMSlib.h"
#include "core.h"
#include "world.h"
#include "levels.h"
#include "gfx.h"
#include "economy.h"
#include "autoplay.h"

/* Display refresh. Emulicious defaults to NTSC; PAL detection comes later. */
#define FRAME_HZ 60u
/* Max dirty bricks redrawn per frame, to bound VRAM time. */
#define DIRTY_PER_FRAME 8u
#define HUD_Y 21u

static World w;
static Run run;
static Meta meta;
static bool profiler = true;
static bool autobuy = true;
static uint16_t sim_ticks;

static void draw_brick(uint8_t idx)
{
    const Brick *b = &w.field.bricks[idx];
    uint8_t size = b->info & BI_SIZE_MASK;
    uint8_t bw = brick_w(size), bh = brick_h(size);
    uint8_t i, j;

    for (j = 0; j < bh; j++) {
        for (i = 0; i < bw; i++) {
            uint16_t tile = (b->info & BI_ALIVE) ? gfx_brick_tile(b, i, j) : TILE_BLANK;
            SMS_setTileatXY(b->x + i, b->y + j, tile);
        }
    }
}

/* One playfield row straight from the cell map. */
static void draw_row(uint8_t y)
{
    uint8_t x;

    SMS_setNextTileatXY(0, y);
    for (x = 0; x < GRID_W; x++) {
        uint8_t idx = w.field.cells[y][x];
        if (idx == BRICK_NONE) {
            SMS_setTile(TILE_BLANK);
        } else {
            const Brick *b = &w.field.bricks[idx];
            SMS_setTile(gfx_brick_tile(b, (uint8_t)(x - b->x), (uint8_t)(y - b->y)));
        }
    }
}

/* Full refresh with the display off - only at boot. */
static void draw_all(void)
{
    uint8_t y;

    SMS_displayOff();
    field_dirty_reset(&w.field);
    for (y = 0; y < GRID_H; y++) draw_row(y);
    SMS_displayOn();
}

/*
 * Rows still to redraw in a sweep. A sweep starts when the core asks for a
 * full refresh (new stage, or the dirty queue overflowed at high ball counts)
 * and redraws SWEEP_ROWS rows per frame with the display on - no blank frames.
 * Bricks changed during the sweep are queued as normal and drawn after it.
 */
#define SWEEP_ROWS 2u
static uint8_t sweep_row = GRID_H;

static void draw_dirty(void)
{
    uint8_t n = 0, idx;

    if (w.field.redraw_all) {
        field_dirty_reset(&w.field);
        sweep_row = 0;
    }
    if (sweep_row < GRID_H) {
        for (n = 0; n < SWEEP_ROWS && sweep_row < GRID_H; n++) draw_row(sweep_row++);
        return;
    }
    while (n < DIRTY_PER_FRAME && field_take_dirty(&w.field, &idx)) {
        draw_brick(idx);
        n++;
    }
}

static void draw_balls(void)
{
    uint8_t i;

    SMS_initSprites();
    for (i = 0; i < w.nballs; i++) {
        const Ball *b = &w.balls[i];
        uint8_t px = (uint8_t)(((uint16_t)b->x >> 5) - 2u);
        uint8_t py = (uint8_t)(((uint16_t)b->y >> 5) - 2u);
        (void)SMS_addSprite(px, py, gfx_ball_sprite(b->type));
    }
}

static void print_u16(uint8_t x, uint8_t y, uint16_t v)
{
    char buf[6];
    uint8_t i = 5;
    buf[5] = '\0';
    do {
        buf[--i] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && i);
    while (i) buf[--i] = ' ';
    SMS_printatXY(x, y, buf);
}

/* Prints a big number at (x, y) padded to `width`, only if it changed since
   last time (big-number formatting is slow). `shown` caches the last value. */
static void print_bn(uint8_t x, uint8_t y, uint8_t width, const BigNum *v, BigNum *shown, bool force)
{
    char buf[BN_FMT_LEN + 1];
    uint8_t i;

    if (!force && bn_cmp(shown, v) == 0) return;
    econ_format(buf, v);
    for (i = 0; buf[i]; i++) { }
    while (i < width && i < BN_FMT_LEN) buf[i++] = ' ';    /* pad over the old value */
    buf[i] = '\0';
    SMS_printatXY(x, y, buf);
    *shown = *v;
}

/* HUD layout (rows 21-23):  CASH  1.234e56   STAGE nnnnn
                              OWNED nnnnn REAL  nnnnn  AUTO/MANUAL
                              PP 1.234e56  DIA nnnnnn   RUN nnnnn  */
static void draw_hud(void)
{
    static BigNum shown_cash, shown_pp, shown_dia;
    static bool first = true;
    uint8_t t;
    uint16_t owned = 0;

    print_bn(6, HUD_Y, BN_FMT_LEN, &run.cash, &shown_cash, first);
    print_bn(3, HUD_Y + 2u, 10, &meta.pp, &shown_pp, first);
    print_bn(18, HUD_Y + 2u, 6, &meta.diamonds, &shown_dia, first);
    first = false;
    print_u16(27, HUD_Y + 2u, (uint16_t)(meta.prestiges + 1u));
    for (t = 0; t < BALL_TYPES; t++) owned = (uint16_t)(owned + w.owned[t]);
    print_u16(25, HUD_Y, run.stage);
    print_u16(6, HUD_Y + 1u, owned);
    print_u16(17, HUD_Y + 1u, w.nballs);
    SMS_printatXY(24, HUD_Y + 1u, autobuy ? "  AUTO" : "MANUAL");
}

/* Debug cheat (Up): free balls, cycling through the unlocked types. */
static uint8_t next_type = 0;

static void add_ball(void)
{
    uint8_t n;
    for (n = 0; n < BALL_TYPES; n++) {
        uint8_t t = next_type;
        next_type = (uint8_t)((next_type + 1u) % BALL_TYPES);
        if ((meta.unlocked >> t) & 1u) {
            (void)world_add_ball(&w, t);
            return;
        }
    }
}

/* Debug (Down): prestige now if allowed, let the bot spend PP and diamonds. */
static void debug_prestige(void)
{
    if (!meta_can_prestige(&run)) return;
    meta_prestige(&meta, &run, &w);
    (void)autoplay_meta(&meta);
    meta_reapply(&meta, &run, &w);
}

static void setup_world(void)
{
    world_init(&w, 1u);
    meta_init(&meta);
    meta_start_run(&meta, &run, &w);
}

void main(void)
{
    uint8_t acc = 0, frame = 0;
    uint16_t keys;
    bool ticked;

    SMS_VRAMmemsetW(0, 0x0000, 16384);
    gfx_init();
    setup_world();

    SMS_printatXY(0, HUD_Y, "CASH");
    SMS_printatXY(19, HUD_Y, "STAGE");
    SMS_printatXY(0, HUD_Y + 1u, "OWNED");
    SMS_printatXY(12, HUD_Y + 1u, "REAL");
    SMS_printatXY(0, HUD_Y + 2u, "PP");
    SMS_printatXY(14, HUD_Y + 2u, "DIA");
    SMS_printatXY(24, HUD_Y + 2u, "RUN");
    draw_all();

    for (;;) {
        SMS_waitForVBlank();
        SMS_copySpritestoSAT();         /* sprites prepared last frame */

        /* simulation: SIM_HZ ticks per second at FRAME_HZ frames per second */
        if (profiler) gfx_profile_colour(RGB(0,0,2));
        ticked = false;
        acc = (uint8_t)(acc + SIM_HZ);
        while (acc >= FRAME_HZ) {
            acc = (uint8_t)(acc - FRAME_HZ);
            world_step(&w);
            ticked = true;
            sim_ticks++;
            if (sim_ticks % 10u == 0u) {                           /* 5x per second */
                econ_collect(&run, &w);
                meta_bank(&meta, &run);
            }
            if (autobuy && sim_ticks % SIM_HZ == 0u) (void)autoplay_step(&run, &w, 4u);
        }
        if (w.field.alive == 0u) econ_next_stage(&run, &w);

        /* drawing */
        if (profiler) gfx_profile_colour(RGB(2,0,0));
        draw_dirty();
        draw_balls();
        /* HUD on a frame with no sim tick (1 in 6 on NTSC): spare time */
        frame++;
        if (!ticked && frame >= 20u) {
            draw_hud();
            frame = 0;
        }
        if (profiler) gfx_profile_colour(RGB(0,0,0));

        keys = SMS_getKeysPressed();
        if (keys & PORT_A_KEY_1) (void)autoplay_step(&run, &w, 1u);   /* buy the cheapest thing */
        if (keys & PORT_A_KEY_2) autobuy = !autobuy;
        if (keys & PORT_A_KEY_UP) {
            uint8_t k;
            for (k = 0; k < 10u; k++) add_ball();
        }
        if (keys & PORT_A_KEY_DOWN) debug_prestige();
        if (SMS_queryPauseRequested()) {
            SMS_resetPauseRequest();
            profiler = !profiler;
            if (!profiler) gfx_profile_colour(RGB(0,0,0));
        }
    }
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(0, 2, "Chris Franklyn", "Ball Breaker", "Incremental brick breaker");
