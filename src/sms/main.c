/*
 * Master System front-end: the core simulation on a 192x192 playfield with
 * the HUD and run shop in the 8 tile columns on the right (panel.c) and a
 * pause menu over the playfield (menu.c).
 *
 *   D-pad, Button 1/2: run shop in the panel (panel.h)
 *   Pause:             open/close the menu (prestige, PP shop, diamond shop,
 *                      options, glossary; the debug ROM adds DEBUG)
 * Up to MAX_BALLS owned balls are all real; beyond that MAX_BALLS stay real
 * and the rest become hidden hits (Phase 3).
 *
 * Profiler (debug ROM, DEBUG page): BG colour 0 turns blue while the simulation runs and
 * red while drawing (visible in the playfield only; HUD and menu use palette
 * 1). Work starts at vblank, so any band visible at the top of the screen is
 * time spent past the vblank period.
 */
#include "SMSlib.h"
#include "core.h"
#include "levels.h"
#include "gfx.h"
#include "tiles.h"
#include "savegame.h"
#ifdef BB_DEBUG
#include "autoplay.h"
#endif
#include "game.h"
#include "panel.h"
#include "menu.h"
#include "sound.h"
#include "flash.h"
#include "tballs.h"

/* Display refresh: 60 Hz NTSC, 50 Hz PAL, measured by SMS_init at boot
   (design.md section 5). frame_hz is what main-loop timers count in. */
/* Max dirty bricks redrawn per frame, to bound VRAM time: 480 a second on
   both, since bricks change at the same rate per second (PAL frames have the
   spare time for 10). */
#define DIRTY_PER_FRAME (tv_pal ? 10u : 8u)
/* HUD values refresh every this many frames (on a spare frame). */
#define HUD_FRAMES 20u
/* Timed autosave (design.md section 6): at the first stage clear after
   AUTOSAVE_S, where the new stage hides the hitch, or after AUTOSAVE_MAX_S
   anyway (stuck on one stage). */
#define AUTOSAVE_S     30u
#define AUTOSAVE_MAX_S 120u
/* Minimum time the loading screen (title image) stays up, in seconds. */
#define LOADING_S 2u

World w;
Run   run;
Meta  meta;
#ifdef BB_DEBUG
bool  profiler = false;
bool  autobuy = false;
volatile uint8_t prof_mark;
#define PROFILE(c) do { if (profiler) gfx_profile_colour(c); } while (0)
#else
#define PROFILE(c) ((void)0)
#endif
bool  tv_pal = false;
uint8_t frame_hz = 60u;
static uint16_t sim_ticks;

uint16_t game_owned_total(void)
{
    uint16_t n = 0;
    uint8_t t;
    for (t = 0; t < BALL_TYPES; t++) n = (uint16_t)(n + w.owned[t]);
    return n;
}

#ifdef BB_DEBUG
void game_add_free_balls(uint8_t n)
{
    static uint8_t next_type = 0;
    uint8_t k;

    while (n--) {
        for (k = 0; k < BALL_TYPES; k++) {
            uint8_t t = next_type;
            next_type = (uint8_t)((next_type + 1u) % BALL_TYPES);
            if ((run.mods.unlocked >> t) & 1u) {
                (void)world_add_ball(&w, t);
                break;
            }
        }
    }
}
#endif

void game_redraw_field(void)
{
    w.field.redraw_all = true;
}

/* How a brick's cells are painted. */
enum { PAINT_NORMAL, PAINT_FLASH, PAINT_DEBRIS0, PAINT_DEBRIS1 };

static void paint_brick(const Brick *b, uint8_t mode)
{
    uint8_t size = b->info & BI_SIZE_MASK;
    uint8_t bw = brick_w(size), bh = brick_h(size);
    uint8_t i, j;
    uint16_t tile;

    for (j = 0; j < bh; j++) {
        for (i = 0; i < bw; i++) {
            if (mode == PAINT_FLASH) tile = gfx_flash_tile(b, i, j);
            else if (mode == PAINT_DEBRIS0) tile = gfx_debris_tile(b, i, j, 0u);
            else if (mode == PAINT_DEBRIS1) tile = gfx_debris_tile(b, i, j, 1u);
            else tile = (b->info & BI_ALIVE) ? gfx_brick_tile(b, i, j) : TILE_BLANK;
            SMS_setTileatXY(b->x + i, b->y + j, tile);
        }
    }
}

/*
 * Brick effects (design.md section 3): a live brick that changed (a new
 * crack, or poisoned) flashes white for FLASH_FRAMES; a destroyed brick shows
 * two debris frames of DEBRIS_LEN frames each, then goes blank. The core
 * only queues a brick when its look changes, so flashes mark new cracks, not
 * every hit. When the list is full, bricks are drawn without the effect.
 */
#define FX_MAX       12u
#define FLASH_FRAMES 3u
#define DEBRIS_LEN   4u
static uint8_t fx_idx[FX_MAX], fx_time[FX_MAX];
static uint8_t nfx;

/* Starts (or restarts) the effect timer for brick idx; false if full. */
static bool fx_start(uint8_t idx, uint8_t time)
{
    uint8_t k;

    for (k = 0; k < nfx; k++)
        if (fx_idx[k] == idx) break;
    if (k == nfx) {
        if (nfx == FX_MAX) return false;
        nfx++;
    }
    fx_idx[k] = idx;
    fx_time[k] = time;
    return true;
}

static void fx_tick(void)
{
    uint8_t k = 0;

    while (k < nfx) {
        const Brick *b = &w.field.bricks[fx_idx[k]];
        uint8_t t = --fx_time[k];
        if (!(b->info & BI_ALIVE) && t == DEBRIS_LEN) paint_brick(b, PAINT_DEBRIS1);
        if (t == 0u) {
            paint_brick(b, PAINT_NORMAL);
            nfx--;
            fx_idx[k] = fx_idx[nfx];
            fx_time[k] = fx_time[nfx];
        } else {
            k++;
        }
    }
}

static void draw_brick(uint8_t idx)
{
    const Brick *b = &w.field.bricks[idx];

    /* kill sounds come from simulate(), which sees every kill; this queue
       can drop bricks (overflow, new stage) */
    if (b->info & BI_ALIVE) {
        paint_brick(b, fx_start(idx, FLASH_FRAMES) ? PAINT_FLASH : PAINT_NORMAL);
        sound_play(SFX_HIT);
    } else {
        paint_brick(b, fx_start(idx, 2u * DEBRIS_LEN) ? PAINT_DEBRIS0 : PAINT_NORMAL);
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
 * Rows still to redraw in a sweep. A sweep starts when a full refresh is
 * requested (new stage, the dirty queue overflowed at high ball counts, or
 * the menu closed) and redraws SWEEP_ROWS rows per frame with the display
 * on - no blank frames. Bricks changed during the sweep are queued as
 * normal and drawn after it.
 */
#define SWEEP_ROWS 2u
static uint8_t sweep_row = GRID_H;

static void draw_dirty(void)
{
    uint8_t n = 0, idx;

    if (w.field.redraw_all) {
        field_dirty_reset(&w.field);
        sweep_row = 0;
        nfx = 0;                        /* the sweep draws every brick as it is */
        tball_reset(false);             /* and blanks the tile balls */
    }
    if (sweep_row < GRID_H) {
        for (n = 0; n < SWEEP_ROWS && sweep_row < GRID_H; n++) draw_row(sweep_row++);
        return;
    }
    fx_tick();
    while (n < DIRTY_PER_FRAME && field_take_dirty(&w.field, &idx)) {
        draw_brick(idx);
        n++;
    }
}

/*
 * The VDP shows at most 8 sprites per scanline and drops the ones later in
 * the sprite table. Starting the table at a different ball each frame
 * spreads the drop over all balls on a crowded line, so they flicker
 * instead of one ball vanishing (design.md section 7).
 */
/* Ball centre (units: 256 a cell, 32 a pixel) to its sprite's top-left
   pixel: x >> 5 as the high byte of x << 3, which SDCC does in a few adds
   instead of a shift loop. */
#define BALL_PX(v) ((uint8_t)((uint8_t)(((uint16_t)((uint16_t)(v) << 3)) >> 8) - 2u))

static void draw_balls(void)
{
    static uint8_t first = 0;
    const Ball *b, *end;
    uint8_t n = w.nballs;

    SMS_initSprites();
    if (n == 0u) return;
    if (++first >= n) first = 0;
    /* a pointer walk: indexing w.balls[i] multiplied by sizeof(Ball) each
       time (draw_balls was about 9,000 T-states for 12 balls) */
    b = &w.balls[first];
    end = &w.balls[n];
    do {
        /* Locals, not expressions in the call: SDCC 4.6.0 dropped the y
           load from SMS_addSprite(BALL_PX(b->x), BALL_PX(b->y), b->type)
           and passed a constant (docs/sdcc-bugs #4). Check the asm when
           touching this loop. */
        uint8_t px = BALL_PX(b->x), py = BALL_PX(b->y);
        SMS_addSprite_f(py, (uint16_t)((uint16_t)px << 8) | b->type);  /* tile = gfx_ball_sprite(type) */
        if (++b == end) b = w.balls;
    } while (--n);
}

/* Simulation for one frame: SIM_HZ ticks per second at frame_hz frames per
   second (NTSC: 5 ticks in 6 frames; PAL: one every frame). Returns true if
   at least one tick ran. */
static bool stage_cleared;             /* this frame: for the autosave */

/* Cash-brick kills not yet collected by the economy. */
static uint16_t cash_kills(void)
{
    const uint16_t *k = w.field.cash_kills;
    return (uint16_t)(k[0] + k[1] + k[2]);
}

static bool simulate(void)
{
    static uint8_t acc = 0;
    bool ticked = false;

    acc = (uint8_t)(acc + SIM_HZ);
    while (acc >= frame_hz) {
        uint8_t alive = w.field.alive;
        uint16_t dia = w.field.diamonds, cash = cash_kills();

        acc = (uint8_t)(acc - frame_hz);
        MARK(MK_WORLD);
        world_step(&w);
        MARK(MK_SIM);
        /* kill sounds from the counters: every kill, even ones the redraw
           queue drops (overflow, the last brick of a stage) */
        if (w.field.alive != alive) {
            sound_play(SFX_BREAK);
            if (w.field.diamonds != dia) sound_play(SFX_DIAMOND);
            else if (cash_kills() != cash) sound_play(SFX_CASH);
        }
        ticked = true;
        sim_ticks++;
        if (sim_ticks % 10u == 0u) {                           /* 5x per second */
            MARK(MK_ECON);
            econ_collect(&run, &w);
            meta_bank(&meta, &run);
            MARK(MK_SIM);
        }
#ifdef BB_DEBUG
        if (autobuy && sim_ticks % SIM_HZ == 0u && autoplay_step(&run, &w, 4u))
            panel_shop_dirty();
#endif
    }
    if (w.field.alive == 0u) {
        MARK(MK_STAGE);
        econ_next_stage(&run, &w);
        stage_cleared = true;
    }
    return ticked;
}

void main(void)
{
    uint8_t frame = 0, loaded;
    uint16_t pressed, held, keys, last_keys = 0, save_timer = 0;
    uint16_t save_min, save_max;
    bool ticked, pause, spare, tballs = false;

    /* SMS_init (crt0, before main) timed the VDP frame: PAL has 313 lines.
       Anything it can't tell apart stays NTSC, the reference. */
    tv_pal = SMS_VDPType() == VDP_PAL;
    frame_hz = tv_pal ? 50u : 60u;
    save_min = (uint16_t)(AUTOSAVE_S * frame_hz);
    save_max = (uint16_t)(AUTOSAVE_MAX_S * frame_hz);

    SMS_VRAMmemsetW(0, 0x0000, 16384);
    sound_init(tv_pal);                     /* first: the loading screen times itself by VBlanks */
    tiles_init();
    options_load();                         /* sound settings, kept apart from the saves */
    world_init(&w, 1u);
    meta_init(&meta);
    loaded = savegame_load();               /* restores meta, run and balls */
    if (loaded == SG_NONE) meta_start_run(&meta, &run, &w);
    tiles_loading_end((uint8_t)(LOADING_S * frame_hz));  /* the title stays up at least this long */
    panel_init();
    draw_all();
    /* Every boot opens on HELP: a new player, one back after a long time,
       or a save that came with the cart all need to be told Pause opens
       the menu. */
    if (loaded == SG_BETWEEN) menu_open_between();
    else menu_open_help();

    for (;;) {
        SMS_waitForVBlank();
        tball_vblank = sound_vblanks;
        MARK(MK_VBLANK);
        SMS_copySpritestoSAT();         /* sprites prepared last frame */
        if (flash_active) flash_frame();   /* palette writes while still in VBlank */

        PROFILE(RGB(0,0,2));
        MARK(MK_SIM);
        /* the game keeps running in the menu, except between runs */
        ticked = menu_between_runs() ? false : simulate();
        /* Spare time for the HUD and the fallback autosave. NTSC: the frame
           with no tick (1 in 6). PAL ticks every frame, but each frame is
           about 11,000 T longer than NTSC's, so it takes them on any frame;
           a big one can still overrun (design.md section 5). */
        spare = !ticked || tv_pal;

        PROFILE(RGB(2,0,0));
        MARK(MK_INPUT);
        /* Edges against our own last read, not SMSlib's: its previous-keys
           copy updates every VBlank, so when a frame overruns (busy late
           game, menu drawing) a press seen at one VBlank is gone by the next
           and SMS_getKeysPressed() never reports it. */
        keys = SMS_getKeysStatus();
        pressed = (uint16_t)(keys & ~last_keys);
        held = (uint16_t)(keys & last_keys);
        last_keys = keys;
        pause = SMS_queryPauseRequested();
        if (pause) SMS_resetPauseRequest();

        if (menu_is_open()) {
            save_timer = 0;             /* closing the menu saves */
            MARK(MK_MENU);
            if (pause) menu_close();
            else menu_frame(pressed);
        } else if (pause) {
            tball_reset(true);          /* the menu covers the field */
            menu_open();
            SMS_initSprites();          /* no balls over the menu */
        } else {
            MARK(MK_PANEL);
            panel_input(pressed, held);
            panel_frame();
            MARK(MK_DIRTY);
            draw_dirty();
            MARK(MK_BALLS);
            draw_balls();
            MARK(MK_END);
            tballs = true;
            /* a save takes about 3.5 frames: at a stage clear, or the
               fallback on a spare frame */
            if (save_timer < save_max) save_timer++;
            if ((stage_cleared && save_timer >= save_min)
                    || (save_timer >= save_max && spare)) {
                save_timer = 0;
                MARK(MK_SAVE);
                savegame_write(false);
                MARK(MK_END);
                spare = false;              /* the HUD update waits a frame */
            }
        }

        if (stage_cleared) sound_play(SFX_STAGE);
        stage_cleared = false;

        /* HUD values on a spare frame */
        frame++;
        if (spare && frame >= HUD_FRAMES) {
            MARK(MK_HUD);
            panel_update(false);
            MARK(MK_END);
            frame = 0;
        }

        /* Tile balls last: they use the time left before the next VBlank
           (tballs.c), so nothing after them can overrun the frame. */
        if (tballs) {
            MARK(MK_TBALLS);
            tball_frame(sweep_row >= GRID_H);   /* unseen during a redraw sweep */
            MARK(MK_END);
            tballs = false;
        }
        PROFILE(RGB(0,0,0));
    }
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1, 0, "Chris Franklyn", "Bustin' Balls", "Incremental brick breaker");
