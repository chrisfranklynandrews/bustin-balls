/*
 * seek.c - Seeking ball steering (design.md section 2). Runs only on a wall
 * bounce or once every SEEK_PERIOD ticks per ball, so it lives in a ROM bank
 * on SMS (Makefile SMS_BANK1_SRC) to keep bank 0 free for per-frame code.
 */
#include "seek.h"

/*
 * Seeking: keep the target if it's alive, else pick a random live brick
 * (random start index, scan to the next live one), then turn to the angle
 * closest to the line to the target's centre. Angle choice: minimise the
 * cross product |dy * cos - dx * sin| over the 8 angles, on distances scaled
 * down by 16 so the products fit 16 bits (24 cells = 6144 units -> 384 * 116).
 */
void world_seek(World *w, Ball *b) BB_BANKED
{
    Field *f = &w->field;
    const Brick *t;
    uint16_t ax, ay, best_err = 0xFFFFu;
    int16_t dx, dy;
    uint8_t k, best = b->ang, size;

    if (!f->alive) return;
    if (b->tgt == BRICK_NONE || !(f->bricks[b->tgt].info & BI_ALIVE)) {
        uint8_t i = (uint8_t)((uint8_t)(rng_next(&w->rng) >> 8) % f->count);
        while (!(f->bricks[i].info & BI_ALIVE))
            if (++i >= f->count) i = 0;
        b->tgt = i;
    }
    t = &f->bricks[b->tgt];
    size = t->info & BI_SIZE_MASK;
    dx = (int16_t)((int16_t)(t->x * CELL_UNITS) + (int16_t)(brick_w(size) * (CELL_UNITS / 2)) - b->x);
    dy = (int16_t)((int16_t)(t->y * CELL_UNITS) + (int16_t)(brick_h(size) * (CELL_UNITS / 2)) - b->y);
    ax = (uint16_t)((dx < 0 ? -dx : dx) >> 4);
    ay = (uint16_t)((dy < 0 ? -dy : dy) >> 4);
    for (k = 0; k < BALL_ANGLES; k++) {
        uint16_t p = (uint16_t)(ay * ang_cos[k]);
        uint16_t q = (uint16_t)(ax * ang_sin[k]);
        uint16_t err = (uint16_t)(p > q ? p - q : q - p);
        if (err < best_err) { best_err = err; best = k; }
    }
    b->ang = best;
    world_set_velocity(w, b, dx < 0, dy < 0);
}
