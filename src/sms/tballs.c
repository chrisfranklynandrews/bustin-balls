/*
 * tballs.c - tile balls (design.md section 7 "Tile balls"). Bank 0: runs
 * every frame.
 *
 * Decoys: up to TB_DECOYS white 2x2 dots, one per hidden ball (owned minus
 * the real pool). A position in pixels, and per axis a speed: whole pixels
 * plus a fraction added to an 8-bit accumulator. A brick cell is
 * looked up only when the dot's leading pixel crosses into a new cell. The
 * dot sits at a quarter-tile position (2-pixel steps): tile TILE_TBALL_W +
 * sub, sub = row * 4 + column inside its 8x8 cell, drawn only on empty
 * cells. One name-table write when it moves within a cell, two when it
 * changes cell. Speed 1.2 .. 2.8 px a frame per axis, moved as whole
 * pixels once a frame (a fraction accumulates), so one brick check at most
 * per axis (3 one-pixel sub-steps cost 2,500-3,900 T a decoy). Only tb_active decoys move: the count is fitted every 16
 * frames to how many the time allowed, so they keep full speed (fewer
 * decoys, not slow ones; user). One that missed a frame catches up, up to
 * TB_CATCHUP frames.
 *
 * Tracers: hidden hits (World.trace, filled by the core; up to TB_NEW_TRACES
 * a frame, the rest dropped) show a white dot in the empty cell in front of the brick, on the
 * side it came from, then grey, then nothing. A ring, oldest overwritten.
 *
 * Cells: a cell a tile ball was drawn on can only stay empty or lose a
 * brick, never gain one, until the field is redrawn (a new stage), which
 * resets everything here. So blanking an old dot needs no check.
 *
 * Budget: everything stops at scanline TB_STOP_LINE, or at once if the
 * frame is already lost (a VBlank since the pass began): tile balls slow
 * down rather than make a frame overrun. The V counter (port 0x7E) counts
 * lines 0..191 as 0x00..0xBF, then in the vertical blank NTSC reads
 * 0xC0..0xDA and 0xD5..0xFF, PAL 0xC0..0xF2 and 0xBA..0xFF: so "stop" is
 * 160..0xBF. PAL's late blank (lines 243-248) also reads 0xBA..0xBF and
 * counts as no time, but a pass only gets to tile balls that early if it
 * took under about 13k T, and a PAL tick with hidden balls (the only time
 * there are tile balls) costs far more. Stopping at 0xB9 instead let heavy
 * passes reaching lines 186-191 start tile balls and overrun (NTSC 57 -> 55
 * passes a second, `make timing`).
 *
 * The per-frame work is Z80 assembly: SDCC's C for it cost 1,000-4,000 T per
 * decoy or tracer (Phase 10, `make timing`). Setup and spawning stay in C.
 */
#include <stddef.h>
#include "SMSlib.h"
#include "gfx.h"
#include "game.h"
#include "rng.h"
#include "sound.h"
#include "tballs.h"

#define TB_DECOYS     32u
#define TB_TRACERS    8u                /* a power of two; each lives 2 frames */
#define TB_NEW_TRACES 2u                /* new tracers a frame at most (PAL makes
                                           hidden hits every frame; 4 left the
                                           decoys almost no time) */
#define TB_NONE       0xFFu
#define TB_LEFT       1u                /* fl: moving left */
#define TB_UP         2u                /* fl: moving up */
/* in the asm: TB_STOP_LINE 160 (32 lines, about 7,300 T, before the frame
   ends) and TB_CATCHUP 2 (frames of missed movement made up) */

/* A decoy's record; the asm uses these offsets (checked below). */
typedef struct {
    uint8_t x, y;                       /* 0, 1: top-left pixel, 0..190 */
    uint8_t ax, ay;                     /* 2, 3: sub-pixel accumulators */
    uint8_t sx, sy;                     /* 4, 5: speed, 1/256 pixel a frame */
    uint8_t fl;                         /* 6: TB_LEFT, TB_UP; whole px a frame: x bits 2-3, y 4-5 */
    uint8_t cx, cy, sub;                /* 7, 8, 9: drawn at; cx TB_NONE: not drawn */
    uint8_t last;                       /* 10: tb_frame when last moved */
    uint8_t steps;                      /* 11: the asm's loop counter */
} Decoy;
_Static_assert(sizeof(Decoy) == 12u && offsetof(Decoy, fl) == 6u && offsetof(Decoy, cx) == 7u
               && offsetof(Decoy, last) == 10u, "Decoy layout (tb_decoys asm)");

/* A tracer: cx, cy, sub, age (0 free, 2 white, 1 grey). */
typedef struct {
    uint8_t cx, cy, sub, age;
} Tracer;
_Static_assert(sizeof(Tracer) == 4u && offsetof(Tracer, age) == 3u && TB_TRACERS == 8u,
               "Tracer layout and count (tb_age, tb_new asm)");
_Static_assert((TILE_TBALL_W >> 8) == 1u && (TILE_TBALL_G >> 8) == 1u
               && (TILE_TBALL_W & 0xFFu) == 12u && (TILE_TBALL_G & 0xFFu) == 28u,
               "tile-ball tiles (the asm writes 0x10C + sub, 0x11C + sub)");

/* shared with the asm, hence not static */
Decoy   tb_dec[TB_DECOYS];
Tracer  tb_tr[TB_TRACERS];
uint8_t tb_ndec;                        /* decoys spawned: one per hidden ball, up to TB_DECOYS */
uint8_t tb_active;                      /* how many of them move and show (fitted to the time) */
uint8_t tb_rr, tb_left, tb_next, tb_frame, tb_k, tb_nodraw;
const uint8_t  *tb_cells;               /* &w.field.cells[0][0] */
const uint16_t *tb_trace;               /* tb_pick, for the asm */
static uint16_t tb_pick[TB_NEW_TRACES];
uint8_t tball_vblank;                   /* sound_vblanks when this pass began (main.c) */
static Rng  tb_rng;
static bool seeded;
static uint16_t win_sum;                /* decoys moved this window, */
static uint8_t  win_n;                  /* over this many frames */
static uint8_t calm;                    /* windows in a row that moved them all */

void tb_decoys(void);
void tb_age(void);
void tb_new(void);
bool tb_has_time(void);

static void erase(Decoy *d)
{
    if (d->cx != TB_NONE) {
        SMS_setTileatXY(d->cx, d->cy, TILE_BLANK);
        d->cx = TB_NONE;
    }
}

/* A decoy in the empty bottom rows (levels keep them free), heading up. */
static void spawn(Decoy *d)
{
    uint16_t r = rng_next(&tb_rng);
    uint8_t lo = (uint8_t)r, hi = (uint8_t)(r >> 8);

    d->x = (uint8_t)(8u + (lo & 0x7Fu) + ((lo & 0x7Fu) >> 2));   /* 8 .. 166 */
    d->y = (uint8_t)(178u + (hi & 7u));                     /* rows 22-23 */
    r = rng_next(&tb_rng);
    /* 1.2 .. 2.8 px a frame per axis, like real balls: the whole pixels in
       fl bits 2-3 (x) and 4-5 (y), the fraction in sx, sy */
    {
        uint16_t vx = (uint16_t)(307u + ((uint8_t)r & 0xFFu) + (((uint8_t)r & 0x9Fu)));
        uint16_t vy = (uint16_t)(307u + ((uint8_t)(r >> 8) & 0xFFu) + (((uint8_t)(r >> 8) & 0x9Fu)));
        d->sx = (uint8_t)vx;
        d->sy = (uint8_t)vy;
        d->fl = (uint8_t)(TB_UP | ((r & 0x8000u) ? TB_LEFT : 0u)
                          | (uint8_t)((vx >> 8) << 2) | (uint8_t)((vy >> 8) << 4));
    }
    d->ax = d->ay = 0;
    d->cx = TB_NONE;
    d->last = tb_frame;
}

void tball_reset(bool blank)
{
    uint8_t i;

    /* the menu opening: blank the dots now, as it repaints its rows over
       several frames (a redraw sweep repaints every row anyway) */
    if (blank) {
        for (i = 0; i < tb_active; i++) erase(&tb_dec[i]);
        for (i = 0; i < TB_TRACERS; i++)
            if (tb_tr[i].age) SMS_setTileatXY(tb_tr[i].cx, tb_tr[i].cy, TILE_BLANK);
    }

    /* the field is being redrawn (or covered by the menu): forget what's
       drawn, and move any decoy the new layout put inside a brick to the
       bottom rows, which are always empty; the rest carry on */
    for (i = 0; i < tb_ndec; i++) {
        Decoy *d = &tb_dec[i];
        uint8_t x0 = d->x >> 3, y0 = d->y >> 3;
        uint8_t x1 = (uint8_t)(d->x + 1u) >> 3, y1 = (uint8_t)(d->y + 1u) >> 3;
        d->cx = TB_NONE;
        if (w.field.cells[y0][x0] != BRICK_NONE || w.field.cells[y0][x1] != BRICK_NONE
                || w.field.cells[y1][x0] != BRICK_NONE || w.field.cells[y1][x1] != BRICK_NONE)
            spawn(d);
    }
    for (i = 0; i < TB_TRACERS; i++) tb_tr[i].age = 0;
    w.ntrace = 0;
}

/* Show n decoys: the ones past n are blanked and stop. */
static void set_active(uint8_t n)
{
    while (tb_active > n) erase(&tb_dec[--tb_active]);
    while (tb_active < n) tb_dec[tb_active++].last = tb_frame;   /* no catch-up from idle */
    if (tb_rr >= tb_active) tb_rr = 0;
}

void tball_frame(bool draw)
{
    if (!seeded) {
        rng_seed(&tb_rng, 0x7B11u);
        tb_cells = &w.field.cells[0][0];
        tb_trace = tb_pick;
        seeded = true;
    }
    /* A pass that gets here late (a heavy frame) leaves at once: even this
       function's C would push it past the VBlank. */
    if (!tb_has_time()) {
        tb_frame++;
        w.ntrace = 0;
        return;
    }
    /* Every 16 frames: one decoy per hidden ball, up to TB_DECOYS, and of
       those only as many as the time allows: the average moved a frame
       over the last 16 (a decoy that misses a frame catches up the next),
       or 2 more after 2 windows in a row that moved them all (so the count
       doesn't flip back and forth, blinking decoys on and off). Fewer
       decoys at full speed rather than many slow ones (user). */
    if ((++tb_frame & 15u) == 0u) {
        uint16_t hidden = game_owned_total();
        uint8_t want;
        hidden = hidden > w.nballs ? (uint16_t)(hidden - w.nballs) : 0u;
        want = hidden > TB_DECOYS ? (uint8_t)TB_DECOYS : (uint8_t)hidden;
        if (tb_active > want) set_active(want);
        if (tb_ndec > want) tb_ndec = want;
        while (tb_ndec < want) spawn(&tb_dec[tb_ndec++]);
        if (win_n) {
            uint8_t avg = (uint8_t)(win_sum / win_n);
            if (avg < tb_active) {
                set_active(avg ? avg : 1u);
                calm = 0;
            } else if (++calm >= 2u) {
                uint8_t more = (uint8_t)(tb_active + 2u);
                set_active(more < tb_ndec ? more : tb_ndec);
                calm = 0;
            }
        } else if (tb_active == 0u) {
            set_active(tb_ndec < 4u ? tb_ndec : 4u);            /* a start */
        }
        win_sum = 0;
        win_n = 0;
    }
    if (!draw) {                        /* the field is being redrawn: keep them moving */
        w.ntrace = 0;
        tb_nodraw = 1;
        tb_decoys();
        tb_nodraw = 0;
        return;
    }
    tb_age();                           /* fade first, so new tracers start white */
    /* up to TB_NEW_TRACES of this tick's traces (one per ball type, in type
       order), starting at a different one each frame so every type shows */
    {
        uint8_t n = w.ntrace, s = 0, k;
        if (n > TB_NEW_TRACES) { s = (uint8_t)(tb_frame & 3u); while (s >= n) s = (uint8_t)(s - n); }
        tb_left = n > TB_NEW_TRACES ? (uint8_t)TB_NEW_TRACES : n;
        for (k = 0; k < tb_left; k++) {
            tb_pick[k] = w.trace[s];
            if (++s >= n) s = 0;
        }
        w.ntrace = 0;
    }
    tb_new();
    tb_decoys();
    {
        uint8_t done = (uint8_t)(tb_active - tb_left);   /* 0: no time at all, not counted */
        if (done) { win_sum = (uint16_t)(win_sum + done); win_n++; }
    }
}

/*
 * ---- Z80 assembly ----
 * tb_cellp: A = column, B = row -> HL = &cells[row][col]. Uses DE.
 * tb_vput:  C = column, B = row, DE = tile -> name-table write. Uses A, HL.
 *           The two control writes run with interrupts off (the VBlank
 *           handler reads the VDP status, which resets the address latch);
 *           data writes are 27+ T apart, safe during active display.
 * tb_time:  Z if there is time left (no VBlank since the pass began, and
 *           the V counter not in TB_STOP_LINE..0xBF). Uses A, HL.
 */
void tb_helpers(void) __naked
{
    __asm
tb_cellp::
    ld      l, b
    ld      h, #0
    add     hl, hl
    add     hl, hl
    add     hl, hl                  ; row * 8
    ld      d, h
    ld      e, l
    add     hl, hl                  ; row * 16
    add     hl, de                  ; row * 24
    ld      e, a
    ld      d, #0
    add     hl, de
    ld      de, (_tb_cells)
    add     hl, de
    ret
tb_vput::
    ld      l, b
    ld      h, #0
    add     hl, hl
    add     hl, hl
    add     hl, hl
    add     hl, hl
    add     hl, hl                  ; row * 32
    ld      a, l
    or      a, c
    ld      l, a
    add     hl, hl                  ; * 2 bytes an entry
    ld      a, l
    di
    out     (#0xBF), a
    ld      a, h
    or      a, #0x78                ; 0x3800 name table, write
    out     (#0xBF), a
    ei
    ld      a, e
    inc     hl
    dec     hl
    nop
    out     (#0xBE), a
    ld      a, d
    inc     hl
    dec     hl
    out     (#0xBE), a
    ret
tb_time::
    ld      a, (_sound_vblanks)
    ld      hl, #_tball_vblank
    cp      a, (hl)
    ret     nz                      ; a VBlank since the pass began
    in      a, (#0x7E)
    cp      a, #160                 ; TB_STOP_LINE
    jr      c, 1$
    cp      a, #0xC0                ; NZ here: no time (see the top of the file)
    ret     c
1$:
    xor     a, a
    ret
    __endasm;
}

/* tb_time for C: true if there is time left (sdcccall(1): result in A). */
bool tb_has_time(void) __naked
{
    __asm
    call    tb_time
    ld      a, #0
    ret     nz
    inc     a
    ret
    __endasm;
}

/* Fade the tracers: white (age 2) -> grey (1) -> blank (0). */
void tb_age(void) __naked
{
    __asm
    call    tb_time
    ret     nz
    push    ix
    ld      ix, #_tb_tr
    ld      a, #8                   ; TB_TRACERS
    ld      (_tb_left), a
1$:
    ld      a, 3 (ix)
    or      a, a
    jr      z, 5$
    dec     a
    ld      3 (ix), a
    ld      c, 0 (ix)
    ld      b, 1 (ix)
    ld      de, #0                  ; TILE_BLANK
    or      a, a
    jr      z, 3$
    ld      a, 2 (ix)
    add     a, #28                  ; TILE_TBALL_G & 0xFF
    ld      e, a
    inc     d
3$:
    call    tb_vput
5$:
    ld      de, #4
    add     ix, de
    ld      hl, #_tb_left
    dec     (hl)
    jr      nz, 1$
    pop     ix
    ret
    __endasm;
}

/*
 * The first tb_left hidden hits in tb_trace (cell | dir << 12, cell =
 * y * 24 + x): a white dot in each one's cell (empty: the ray walked through it), on the
 * side facing the brick (dir 0 right: column 3, 1 left: column 0, 2 down:
 * row 3, 3 up: row 0; the other coordinate alternates 1, 2), and a tracer
 * in the ring to fade it.
 */
void tb_new(void) __naked
{
    __asm
    ld      a, (_tb_left)
    or      a, a
    ret     z
    call    tb_time
    ret     nz
    ld      hl, (_tb_trace)
1$:
    ld      e, (hl)
    inc     hl
    ld      d, (hl)
    inc     hl
    push    hl
    ld      a, d
    rrca
    rrca
    rrca
    rrca
    and     a, #3
    ld      (_tb_k), a              ; dir, for now
    ld      a, d
    and     a, #3
    ld      h, a
    ld      l, e                    ; the cell, 0 .. 575
    ld      b, #0
    ld      de, #24
0$:
    or      a, a                    ; y = cell / 24 by subtraction (at most 23)
    sbc     hl, de
    jr      c, 6$
    inc     b
    jr      0$
6$:
    add     hl, de
    ld      c, l                    ; x
    ld      a, (_tb_k)
    ld      d, a                    ; dir
    ld      a, (_tb_next)           ; the free coordinate: 1 or 2, alternating
    and     a, #1
    inc     a
    ld      e, a
    ld      a, d
    cp      a, #2
    jr      nc, 3$
    ld      a, e                    ; dir 0/1: sy = 1 or 2, sx = 3 or 0
    add     a, a
    add     a, a
    ld      e, a
    ld      a, d
    or      a, a
    ld      a, #3
    jr      z, 2$
    xor     a, a
2$:
    add     a, e
    jr      5$
3$:
    cp      a, #2                   ; dir 2/3: sx = 1 or 2, sy = 3 or 0
    ld      a, #12
    jr      z, 4$
    xor     a, a
4$:
    add     a, e
5$:
    ld      e, a                    ; sub
    ld      a, (_tb_next)           ; the ring slot: tb_tr + tb_next * 4
    ld      l, a
    inc     a
    and     a, #7                   ; TB_TRACERS - 1
    ld      (_tb_next), a
    ld      h, #0
    add     hl, hl
    add     hl, hl
    push    de
    ld      de, #_tb_tr
    add     hl, de
    pop     de
    ld      (hl), c
    inc     hl
    ld      (hl), b
    inc     hl
    ld      (hl), e
    inc     hl
    ld      (hl), #2                ; age: white
    ld      a, e
    add     a, #12                  ; TILE_TBALL_W & 0xFF
    ld      e, a
    ld      d, #1
    call    tb_vput
    pop     hl
    ld      a, (_tb_left)
    dec     a
    ld      (_tb_left), a
    jr      nz, 1$
    ret
    __endasm;
}

/* Move and draw decoys round-robin from tb_rr until the time runs out. */
void tb_decoys(void) __naked
{
    __asm
    push    ix
    ld      a, (_tb_active)
    ld      (_tb_left), a
    or      a, a
    jp      z, 99$
    ld      a, (_tb_rr)
    ld      l, a
    ld      h, #0
    ld      d, h
    ld      e, l
    add     hl, hl
    add     hl, de                  ; rr * 3
    add     hl, hl
    add     hl, hl                  ; rr * 12
    ld      de, #_tb_dec
    add     hl, de
    push    hl
    pop     ix
10$:
    call    tb_time
    jp      nz, 99$
    call    20$
    ld      de, #12
    add     ix, de
    ld      a, (_tb_rr)
    inc     a
    ld      hl, #_tb_active
    cp      a, (hl)
    jr      c, 12$
    xor     a, a
    ld      ix, #_tb_dec
12$:
    ld      (_tb_rr), a
    ld      hl, #_tb_left
    dec     (hl)
    jr      nz, 10$
99$:
    pop     ix
    ret

    ; ---- one decoy at IX; C = moved ----
    ; Per axis and frame: n = whole pixels (the integer part of the speed plus the
    ; carry from the fraction, times the frames it missed, so 0 .. 6), then one
    ; move of n pixels. Less than a cell, so at most one cell boundary to
    ; check, for the leading pixel.
20$:
    ld      c, #0
    ld      a, (_tb_frame)          ; frames since it last moved, 1 .. TB_CATCHUP
    ld      b, a
    sub     a, 10 (ix)
    ld      10 (ix), b
    jr      nz, 21$
    inc     a
21$:
    cp      a, #3                   ; TB_CATCHUP + 1
    jr      c, 22$
    ld      a, #2
22$:
    ld      (_tb_k), a
    ; ---- x ----
    ld      b, a
    ld      a, 6 (ix)
    rrca
    rrca
    and     a, #3
    ld      e, a                    ; whole pixels a frame
    ld      d, #0
23$:
    ld      a, 2 (ix)
    add     a, 4 (ix)
    ld      2 (ix), a
    ld      a, d
    adc     a, e
    ld      d, a
    djnz    23$
    or      a, a
    jr      z, 30$                  ; n = 0
    bit     0, 6 (ix)
    jr      z, 25$
    ld      a, 0 (ix)               ; left: the leading pixel is x itself
    sub     a, d
    jr      c, 28$                  ; past the wall
    ld      e, a
    xor     a, 0 (ix)
    and     a, #0xF8
    jr      z, 24$                  ; same cell
    ld      a, e
    call    40$
    jr      nz, 28$
24$:
    ld      0 (ix), e
    ld      c, #1
    jr      30$
25$:
    ld      a, 0 (ix)               ; right: the leading pixel is x + 1
    add     a, d
    cp      a, #191
    jr      nc, 28$                 ; past the wall (x at most 190)
    ld      e, a
    inc     a
    ld      d, a                    ; new leading pixel
    ld      a, 0 (ix)
    inc     a
    xor     a, d
    and     a, #0xF8
    jr      z, 24$
    ld      a, d
    call    40$
    jr      z, 24$
28$:
    ld      a, 6 (ix)
    xor     a, #1
    ld      6 (ix), a
30$:
    ; ---- y ----
    ld      a, (_tb_k)
    ld      b, a
    ld      a, 6 (ix)
    rrca
    rrca
    rrca
    rrca
    and     a, #3
    ld      e, a
    ld      d, #0
33$:
    ld      a, 3 (ix)
    add     a, 5 (ix)
    ld      3 (ix), a
    ld      a, d
    adc     a, e
    ld      d, a
    djnz    33$
    or      a, a
    jr      z, 50$
    bit     1, 6 (ix)
    jr      z, 35$
    ld      a, 1 (ix)               ; up
    sub     a, d
    jr      c, 38$
    ld      e, a
    xor     a, 1 (ix)
    and     a, #0xF8
    jr      z, 34$
    ld      a, e
    call    45$
    jr      nz, 38$
34$:
    ld      1 (ix), e
    ld      c, #1
    jr      50$
35$:
    ld      a, 1 (ix)               ; down
    add     a, d
    cp      a, #191
    jr      nc, 38$
    ld      e, a
    inc     a
    ld      d, a
    ld      a, 1 (ix)
    inc     a
    xor     a, d
    and     a, #0xF8
    jr      z, 34$
    ld      a, d
    call    45$
    jr      z, 34$
38$:
    ld      a, 6 (ix)
    xor     a, #2
    ld      6 (ix), a
    jr      50$

    ; Z if the cell at pixel column A, row y >> 3 is empty
40$:
    rrca
    rrca
    rrca
    and     a, #0x1F
    ld      b, 1 (ix)
    srl     b
    srl     b
    srl     b
    push    de
    call    tb_cellp
    pop     de
    ld      a, (hl)
    inc     a
    ret
    ; Z if the cell at column x >> 3, pixel row A is empty
45$:
    rrca
    rrca
    rrca
    and     a, #0x1F
    ld      b, a
    ld      a, 0 (ix)
    rrca
    rrca
    rrca
    and     a, #0x1F
    push    de
    call    tb_cellp
    pop     de
    ld      a, (hl)
    inc     a
    ret

    ; ---- draw ----
50$:
    ld      a, (_tb_nodraw)
    or      a, a
    ret     nz                      ; the field is being redrawn
    ld      a, 7 (ix)
    cp      a, #0xFF
    jr      z, 51$                  ; not drawn yet
    ld      a, c
    or      a, a
    ret     z                       ; it did not move
51$:
    ld      a, 0 (ix)
    rrca
    rrca
    rrca
    and     a, #0x1F
    ld      c, a                    ; cx
    ld      a, 1 (ix)
    rrca
    rrca
    rrca
    and     a, #0x1F
    ld      b, a                    ; cy
    ld      a, 1 (ix)
    and     a, #6
    add     a, a                    ; ((y >> 1) & 3) * 4
    ld      e, a
    ld      a, 0 (ix)
    and     a, #6
    rrca                            ; (x >> 1) & 3
    add     a, e
    ld      e, a                    ; sub
    ld      a, 7 (ix)
    cp      a, c
    jr      nz, 53$
    ld      a, 8 (ix)
    cp      a, b
    jr      nz, 53$
    ld      a, 9 (ix)               ; same cell: redraw if the dot moved in it
    cp      a, e
    ret     z
    ld      9 (ix), e
    jr      56$
53$:
    ld      a, 7 (ix)               ; blank the old cell (it is still empty)
    cp      a, #0xFF
    jr      z, 54$
    push    bc
    push    de
    ld      c, a
    ld      b, 8 (ix)
    ld      de, #0
    call    tb_vput
    pop     de
    pop     bc
    ld      7 (ix), #0xFF
54$:
    ld      a, c                    ; the new cell, unless it holds a brick
    push    bc
    push    de
    call    tb_cellp
    pop     de
    pop     bc
    ld      a, (hl)
    inc     a
    ret     nz
    ld      7 (ix), c
    ld      8 (ix), b
    ld      9 (ix), e
56$:
    ld      a, e
    add     a, #12                  ; TILE_TBALL_W & 0xFF
    ld      e, a
    ld      d, #1
    jp      tb_vput
    __endasm;
}
