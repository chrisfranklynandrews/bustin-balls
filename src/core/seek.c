/*
 * seek.c - Seeking ball steering (design.md section 2). Runs only on a wall
 * bounce or once every SEEK_PERIOD ticks per ball, so it lives in a ROM bank
 * on SMS (Makefile SMS_BANK1_SRC) to keep bank 0 free for per-frame code.
 */
#ifdef BB_SPARK_BANKED
/* Spark build: cartridge bank 0 (see src/spark/Makefile). */
#pragma codeseg BANK0
#pragma constseg BANK0
#endif
#include "seek.h"
#include "world_int.h"

/*
 * tan * 128 of the halfway angles between the 8 ball angles (28, 34, 40, 45,
 * 50, 56, 62 degrees). The target's angle is above halfway mark j when
 * ay * 128 > ax * tan_j, and the marks are in order, so a binary search over
 * them picks the closest of the 8 angles in 3 multiplies.
 */
static const uint8_t half_tan[BALL_ANGLES - 1u] = { 68u, 86u, 107u, 128u, 153u, 190u, 241u };

/*
 * Seeking: keep the target if it's alive, else pick a random live brick
 * (random start index, scan to the next live one; not uniform - a brick after
 * a long run of dead ones is likelier - which doesn't matter here), then turn
 * to the angle closest to the line to the target's centre. Distances are
 * scaled down by 32 so the products fit 16 bits (24 cells = 6144 units ->
 * 192; 192 * 241 and 192 * 128 both < 65536). Measured with `make z80-bench`.
 */
void world_seek(World *w, Ball *b) BB_BANKED
{
    Field *f = &w->field;
    const Brick *t;
    uint16_t ax, ay;
    int16_t dx, dy;
    uint8_t lo, hi, mid, size;

    if (!f->alive) return;
    if (b->tgt == BRICK_NONE || !(f->bricks[b->tgt].info & BI_ALIVE)) {
        /* start index by multiply-and-shift (no division routine on Z80) */
        uint8_t i = (uint8_t)(((uint16_t)(uint8_t)(rng_next(&w->rng) >> 8) * f->count) >> 8);
        while (!(f->bricks[i].info & BI_ALIVE))
            if (++i >= f->count) i = 0;
        b->tgt = i;
    }
    t = &f->bricks[b->tgt];
    size = t->info & BI_SIZE_MASK;
    dx = (int16_t)((int16_t)(t->x * CELL_UNITS) + (int16_t)(brick_w(size) * (CELL_UNITS / 2)) - b->x);
    dy = (int16_t)((int16_t)(t->y * CELL_UNITS) + (int16_t)(brick_h(size) * (CELL_UNITS / 2)) - b->y);
    ax = (uint16_t)((dx < 0 ? -dx : dx) >> 5);
    ay = (uint16_t)((uint16_t)((dy < 0 ? -dy : dy) >> 5) << 7);
    /* angle index = how many halfway marks the target's angle is above */
    lo = 0;
    hi = BALL_ANGLES - 1u;
    while (lo < hi) {
        mid = (uint8_t)((lo + hi) >> 1);
        if (ay > (uint16_t)(ax * half_tan[mid])) lo = (uint8_t)(mid + 1u);
        else hi = mid;
    }
    b->ang = lo;
    world_set_velocity(w, b, dx < 0, dy < 0);
}
