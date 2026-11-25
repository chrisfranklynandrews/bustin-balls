/*
 * bustinballs-sim - headless PC simulator over the shared core.
 *
 * Usage: bustinballs-sim [-s seed] [-t seconds] [-b basic,heavy,poison,seeking]
 *   e.g. bustinballs-sim -t 600 -b 8,2,2,2
 *
 * Damage is a fixed placeholder (Basic: 4 hits per large brick, 8 per rect,
 * 16 per small; Heavy x3) until the Phase 4 economy drives it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "world.h"
#include "levels.h"

static World w;

int main(int argc, char **argv)
{
    unsigned seed = 1, seconds = 120;
    unsigned counts[BALL_TYPES] = { 8, 0, 0, 0 };
    static const uint16_t dmg_basic[BRICK_SIZES] = { 16384u, 8192u, 4096u };
    static const char *type_names[BALL_TYPES] = { "basic", "heavy", "poison", "seeking" };
    static const char *size_names[BRICK_SIZES] = { "large", "rect", "small" };
    unsigned long kills[BRICK_SIZES] = { 0 }, cash[BRICK_SIZES] = { 0 }, diamonds = 0;
    unsigned stages = 0, ticks, i, t, s, total_balls = 0;
    unsigned long stage_start = 0, longest_stage = 0;
    unsigned long tail_ticks = 0;   /* ticks spent with <= 5 bricks left (last-brick problem) */
    clock_t c0, c1;

    for (i = 1; i + 1 < (unsigned)argc; i += 2) {
        if (!strcmp(argv[i], "-s")) seed = (unsigned)strtoul(argv[i + 1], NULL, 0);
        else if (!strcmp(argv[i], "-t")) seconds = (unsigned)strtoul(argv[i + 1], NULL, 0);
        else if (!strcmp(argv[i], "-b")) {
            if (sscanf(argv[i + 1], "%u,%u,%u,%u", &counts[0], &counts[1], &counts[2], &counts[3]) < 1) {
                fprintf(stderr, "bad -b\n");
                return 1;
            }
        } else {
            fprintf(stderr, "usage: %s [-s seed] [-t seconds] [-b basic,heavy,poison,seeking]\n", argv[0]);
            return 1;
        }
    }

    world_init(&w, (uint16_t)seed);
    level_load_test(&w.field, 0);
    for (t = 0; t < BALL_TYPES; t++) {
        for (s = 0; s < BRICK_SIZES; s++) {
            uint16_t u = dmg_basic[s];
            if (t == BALL_HEAVY) u = (uint16_t)(u * 3u);
            world_set_damage(&w, (uint8_t)t, (uint8_t)s, u);
        }
        for (i = 0; i < counts[t]; i++) {
            if (world_add_ball(&w, (uint8_t)t)) total_balls++;
        }
    }

    ticks = seconds * SIM_HZ;
    c0 = clock();
    for (i = 0; i < ticks; i++) {
        world_step(&w);
        if (w.field.alive <= 5u) tail_ticks++;
        if (w.field.alive == 0u) {
            uint16_t k[BRICK_SIZES], ck[BRICK_SIZES], d;
            unsigned long len = w.tick - stage_start;
            field_collect_kills(&w.field, k, ck, &d);
            for (s = 0; s < BRICK_SIZES; s++) { kills[s] += k[s]; cash[s] += ck[s]; }
            diamonds += d;
            if (len > longest_stage) longest_stage = len;
            stage_start = w.tick;
            stages++;
            level_load_test(&w.field, (uint8_t)stages);
            world_new_stage(&w);
        }
    }
    c1 = clock();

    printf("Bustin' Balls sim  seed=%u  %u s (%u ticks)  balls=%u (", seed, seconds, ticks, total_balls);
    for (t = 0; t < BALL_TYPES; t++) printf("%s%s %u", t ? ", " : "", type_names[t], counts[t]);
    printf(")\n");
    printf("  hits:           %lu (%.1f/s)\n", (unsigned long)w.hits, (double)w.hits / seconds);
    printf("  stages cleared: %u", stages);
    if (stages) {
        printf("  (avg %.1f s, longest %.1f s)", (double)seconds / stages, (double)longest_stage / SIM_HZ);
    }
    printf("\n  last-5-bricks:  %.0f%% of all time", 100.0 * (double)tail_ticks / ticks);
    printf("\n  bricks left:    %u / %u in current stage\n", w.field.alive, w.field.count);
    for (s = 0; s < BRICK_SIZES; s++) {
        printf("  killed %-6s  %lu (cash %lu)\n", size_names[s], kills[s], cash[s]);
    }
    printf("  diamonds:       %lu\n", diamonds);
    printf("  checksum:       0x%04X\n", world_checksum(&w));
    printf("  PC time:        %.3f s\n", (double)(c1 - c0) / CLOCKS_PER_SEC);
    return 0;
}
