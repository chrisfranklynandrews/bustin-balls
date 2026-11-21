/*
 * Master System front-end, Phase 2: the real core simulation on screen.
 *
 *   Button 1: add a ball (cycles Basic, Heavy, Poison, Seeking)
 *   Button 2: remove a ball (reverse order)
 *   Up/Down:  add/remove 10 balls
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

/* Display refresh. Emulicious defaults to NTSC; PAL detection comes later. */
#define FRAME_HZ 60u
/* Max dirty bricks redrawn per frame, to bound VRAM time. */
#define DIRTY_PER_FRAME 8u
#define HUD_Y 21u

static World w;
static uint8_t stage;
static bool profiler = true;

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

/* HUD layout (rows 21-22):  OWNED nnnnn  STAGE nnnnn
                              REAL  nnnnn  LEFT  nnnnn */
static void draw_hud(void)
{
    uint8_t t;
    uint16_t owned = 0;

    for (t = 0; t < BALL_TYPES; t++) owned = (uint16_t)(owned + w.owned[t]);
    print_u16(6, HUD_Y, owned);
    print_u16(19, HUD_Y, stage);
    print_u16(6, HUD_Y + 1u, w.nballs);
    print_u16(19, HUD_Y + 1u, w.field.alive);
}

/* Adding cycles through the types; removing walks the cycle backwards,
   so add-then-remove gets back to the same mix. */
static uint8_t next_type = 0;

static void add_ball(void)
{
    if (world_add_ball(&w, next_type)) next_type = (uint8_t)((next_type + 1u) % BALL_TYPES);
}

static void remove_ball(void)
{
    uint8_t n;

    for (n = 0; n < BALL_TYPES; n++) {
        next_type = (uint8_t)((next_type + BALL_TYPES - 1u) % BALL_TYPES);
        if (w.owned[next_type]) {
            world_set_owned(&w, next_type, (uint16_t)(w.owned[next_type] - 1u));
            return;
        }
    }
}

static void setup_world(void)
{
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };
    uint8_t t, s;

    world_init(&w, 1u);
    level_load_test(&w.field, 0);
    for (t = 0; t < BALL_TYPES; t++)
        for (s = 0; s < BRICK_SIZES; s++)
            world_set_damage(&w, t, s, t == BALL_HEAVY ? (uint16_t)(dmg_basic[s] * 3u) : dmg_basic[s]);
    for (t = 0; t < 4u; t++) add_ball();
}

void main(void)
{
    uint8_t acc = 0, frame = 0;
    uint16_t keys;

    SMS_VRAMmemsetW(0, 0x0000, 16384);
    gfx_init();
    setup_world();

    SMS_printatXY(0, HUD_Y, "OWNED");
    SMS_printatXY(13, HUD_Y, "STAGE");
    SMS_printatXY(0, HUD_Y + 1u, "REAL");
    SMS_printatXY(13, HUD_Y + 1u, "LEFT");
    SMS_printatXY(0, HUD_Y + 2u, "1:+1 2:-1 UP/DN:10 PAUSE:CPU");
    draw_all();

    for (;;) {
        SMS_waitForVBlank();
        SMS_copySpritestoSAT();         /* sprites prepared last frame */

        /* simulation: SIM_HZ ticks per second at FRAME_HZ frames per second */
        if (profiler) gfx_profile_colour(RGB(0,0,2));
        acc = (uint8_t)(acc + SIM_HZ);
        while (acc >= FRAME_HZ) {
            acc = (uint8_t)(acc - FRAME_HZ);
            world_step(&w);
        }
        if (w.field.alive == 0u) {
            stage++;
            level_load_test(&w.field, stage);
            world_new_stage(&w);
        }

        /* drawing */
        if (profiler) gfx_profile_colour(RGB(2,0,0));
        draw_dirty();
        draw_balls();
        if ((++frame & 15u) == 0u) draw_hud();
        if (profiler) gfx_profile_colour(RGB(0,0,0));

        keys = SMS_getKeysPressed();
        if (keys & PORT_A_KEY_1) add_ball();
        if (keys & PORT_A_KEY_2) remove_ball();
        if (keys & (PORT_A_KEY_UP | PORT_A_KEY_DOWN)) {
            uint8_t k;
            for (k = 0; k < 10u; k++) {
                if (keys & PORT_A_KEY_UP) add_ball();
                else remove_ball();
            }
        }
        if (SMS_queryPauseRequested()) {
            SMS_resetPauseRequest();
            profiler = !profiler;
            if (!profiler) gfx_profile_colour(RGB(0,0,0));
        }
    }
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(0, 2, "Chris Franklyn", "Ball Breaker", "Incremental brick breaker");
