/*
 * ballbreaker-calib - checks the hidden-ball model against full simulation.
 *
 * Built with -DMAX_BALLS=255 so the same core can simulate every owned ball.
 * For each scenario it runs the same layout twice:
 *   FULL : pool_cap 255 - every owned ball is a real ball
 *   POOL : pool_cap 12  - 12 real balls, the rest as hidden hits (as on SMS)
 * and compares total hits and stages cleared. Several seeds are averaged.
 *
 * Usage: ballbreaker-calib [-t seconds] [-n seeds]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world.h"
#include "levels.h"

static World w;

typedef struct {
    double hits;      /* real + hidden */
    double stages;
    double missed;    /* hidden hits lost to empty rays */
} Result;

static Result run(const uint16_t owned[BALL_TYPES], uint8_t pool_cap, unsigned seconds, uint16_t seed)
{
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };
    Result r;
    unsigned i, ticks = seconds * SIM_HZ, stages = 0;
    uint8_t t, s;

    world_init(&w, seed);
    level_load_test(&w.field, 0);
    world_set_pool_cap(&w, pool_cap);
    for (t = 0; t < BALL_TYPES; t++) {
        for (s = 0; s < BRICK_SIZES; s++) {
            uint16_t u = dmg_basic[s];
            if (t == BALL_HEAVY) u = (uint16_t)(u * 3u);
            world_set_damage(&w, t, s, u);
        }
        world_set_owned(&w, t, owned[t]);
    }
    for (i = 0; i < ticks; i++) {
        world_step(&w);
        if (w.field.alive == 0u) { level_load_test(&w.field, (uint8_t)(++stages)); world_new_stage(&w); }
    }
    r.hits = (double)(w.hits + w.agg_hits);
    r.stages = stages + (double)(w.field.count - w.field.alive) / w.field.count;
    r.missed = (double)w.agg_missed;
    if (getenv("CALIB_VERBOSE"))
        printf("    cap %3u: real balls %3u, real hits/ball/s %.3f, hidden hits %lu\n", pool_cap, w.nballs,
               (double)w.hits / w.nballs / seconds, (unsigned long)w.agg_hits);
    return r;
}

int main(int argc, char **argv)
{
    unsigned seconds = 1800, seeds = 5, i, k;
    static const uint16_t scenarios[][BALL_TYPES] = {
        { 12, 0, 0, 0 }, { 16, 0, 0, 0 }, { 32, 0, 0, 0 }, { 64, 0, 0, 0 }, { 128, 0, 0, 0 }, { 255, 0, 0, 0 },
        { 40, 10, 10, 4 }, { 150, 50, 30, 20 },
    };

    for (i = 1; i + 1 < (unsigned)argc; i += 2) {
        if (!strcmp(argv[i], "-t")) seconds = (unsigned)strtoul(argv[i + 1], NULL, 0);
        else if (!strcmp(argv[i], "-n")) seeds = (unsigned)strtoul(argv[i + 1], NULL, 0);
    }

    printf("Hidden-ball calibration: %u s per run, %u seeds, test layout\n\n", seconds, seeds);
    printf("%-22s %12s %12s %7s %9s %9s %7s %8s\n",
           "owned (b/h/p/s)", "hits FULL", "hits POOL", "ratio", "stg FULL", "stg POOL", "ratio", "missed");
    for (k = 0; k < sizeof(scenarios) / sizeof(scenarios[0]); k++) {
        const uint16_t *o = scenarios[k];
        Result full = { 0, 0, 0 }, pool = { 0, 0, 0 };
        char label[32];
        for (i = 0; i < seeds; i++) {
            Result a = run(o, 255u, seconds, (uint16_t)(100u + i));
            Result b = run(o, 12u, seconds, (uint16_t)(100u + i));
            full.hits += a.hits; full.stages += a.stages;
            pool.hits += b.hits; pool.stages += b.stages; pool.missed += b.missed;
        }
        snprintf(label, sizeof(label), "%u/%u/%u/%u", o[0], o[1], o[2], o[3]);
        printf("%-22s %12.0f %12.0f %7.3f %9.1f %9.1f %7.3f %8.0f\n", label,
               full.hits / seeds, pool.hits / seeds, pool.hits / full.hits,
               full.stages / seeds, pool.stages / seeds, pool.stages / full.stages,
               pool.missed / seeds);
    }
    return 0;
}
