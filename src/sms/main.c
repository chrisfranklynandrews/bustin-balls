/*
 * Master System front-end: the core simulation on a 192x192 playfield with
 * the HUD in the 8 tile columns on the right. Debug controls for now:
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
 * drawing (visible in the playfield only; the HUD uses palette 1). Work starts
 * at vblank, so any band visible at the top of the screen is time spent past
 * the vblank period.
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

/*
 * Side HUD: tile columns 24-31, right of the 24x24-cell playfield. HUD tiles
 * use palette 1 (shared with the ball sprites) so bricks keep palette 0
 * (design.md section 7). Values are right-aligned.
 *
 *   row  1 CASH      row  2 value
 *   row  4 STAGE     row  5 value
 *   row  7 PP        row  8 value
 *   row 10 DIA       row 11 value
 *   row 13 BALLS     row 14 owned/cap
 *   rows 16-19 one per type: ball icon, BAS/HVY/PSN/SEK, count ("--" locked)
 *   row 21 RUN       row 22 value
 *   row 23 debug: AUTO/MAN and the real-ball count
 */
#define HUD_X 24u
#define HUD_W 8u
#define HUD_TYPES_Y 16u

/* Prints s right-aligned in a field of `width` columns ending at the panel's
   right edge, on row y. */
static void hud_right(uint8_t width, uint8_t y, const char *s)
{
    char buf[HUD_W + 1u];
    uint8_t n = 0, i;

    while (s[n] && n < width) n++;
    for (i = 0; i < (uint8_t)(width - n); i++) buf[i] = ' ';
    for (; i < width; i++) buf[i] = s[i - (uint8_t)(width - n)];
    buf[width] = '\0';
    SMS_printatXY((uint8_t)(HUD_X + HUD_W - width), y, buf);
}

/* Decimal digits of v into buf (no padding, NUL-terminated); returns the
   number of digits. */
static uint8_t u16_str(char *buf, uint16_t v)
{
    char tmp[5];
    uint8_t n = 0, i = 0;
    do {
        tmp[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n) buf[i++] = tmp[--n];
    buf[i] = '\0';
    return i;
}

static void hud_u16(uint8_t width, uint8_t y, uint16_t v)
{
    char buf[6];
    (void)u16_str(buf, v);
    hud_right(width, y, buf);
}

/* Prints a big number on row y, only if it changed since last time
   (formatting is slow). `shown` caches the last value. */
static void hud_bn(uint8_t y, const BigNum *v, BigNum *shown, bool force)
{
    char buf[BN_HUD_LEN];

    if (!force && bn_cmp(shown, v) == 0) return;
    econ_format_hud(buf, v);
    hud_right(HUD_W, y, buf);
    *shown = *v;
}

static const char * const type_name[BALL_TYPES] = { "BAS", "HVY", "PSN", "SEK" };

static void hud_labels(void)
{
    uint8_t t;

    SMS_printatXY(HUD_X, 1, "CASH");
    SMS_printatXY(HUD_X, 4, "STAGE");
    SMS_printatXY(HUD_X, 7, "PP");
    SMS_printatXY(HUD_X, 10, "DIA");
    SMS_printatXY(HUD_X, 13, "BALLS");
    SMS_printatXY(HUD_X, 21, "RUN");
    for (t = 0; t < BALL_TYPES; t++) {
        /* ball icon: the sprite's tile (256 + type) used as a background tile */
        SMS_setTileatXY(HUD_X, (uint8_t)(HUD_TYPES_Y + t),
                        (uint16_t)(256u + gfx_ball_sprite(t)) | TILE_USE_SPRITE_PALETTE);
        SMS_printatXY(HUD_X + 1u, (uint8_t)(HUD_TYPES_Y + t), type_name[t]);
    }
}

static void draw_hud(void)
{
    static BigNum shown_cash, shown_pp, shown_dia;
    static bool first = true;
    char buf[12];
    uint8_t t, n;
    uint16_t owned = 0;

    hud_bn(2, &run.cash, &shown_cash, first);
    hud_bn(8, &meta.pp, &shown_pp, first);
    hud_bn(11, &meta.diamonds, &shown_dia, first);
    first = false;
    hud_u16(HUD_W, 5, run.stage);
    hud_u16(HUD_W, 22, (uint16_t)(meta.prestiges + 1u));

    for (t = 0; t < BALL_TYPES; t++) {
        uint8_t y = (uint8_t)(HUD_TYPES_Y + t);
        owned = (uint16_t)(owned + w.owned[t]);
        if ((run.mods.unlocked >> t) & 1u) hud_u16(4, y, w.owned[t]);
        else hud_right(4, y, "--");
    }
    n = u16_str(buf, owned);
    buf[n++] = '/';
    (void)u16_str(&buf[n], run.mods.ball_cap);
    hud_right(HUD_W, 14, buf);

    SMS_printatXY(HUD_X, 23, autobuy ? "AUTO" : "MAN ");
    hud_u16(4, 23, w.nballs);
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

    hud_labels();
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
