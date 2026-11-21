/*
 * ballbreaker-bot - plays whole runs with the greedy autoplay and prints the
 * progression curve, for tuning the economy tables in src/core/economy.c.
 *
 * Usage: ballbreaker-bot [-h hours] [-s seed]
 * The goal (design.md §1): a satisfying ramp that slows to a crawl, which is
 * the point where a player would prestige.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "autoplay.h"

static World w;
static Run r;

static const unsigned checkpoints_min[] = {
    1, 2, 3, 5, 7, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 360, 480, 720, 960, 1440
};

static void print_row(unsigned minute, unsigned long stage_ticks)
{
    char cash[BN_FMT_LEN], pw[BN_FMT_LEN];
    uint8_t t;
    unsigned owned = 0;

    for (t = 0; t < BALL_TYPES; t++) owned += w.owned[t];
    econ_format(cash, &r.cash);
    econ_format(pw, &r.power[BALL_BASIC]);
    printf("%5u  %5u  %8.1f  %11s  %4u (%3u/%3u/%3u/%3u)  ", minute, r.stage,
           (double)stage_ticks / SIM_HZ, cash, owned,
           w.owned[0], w.owned[1], w.owned[2], w.owned[3]);
    for (t = 0; t < BALL_TYPES; t++)
        printf("%3u/%-3u ", r.level[t][UPG_SPEED], r.level[t][UPG_POWER]);
    printf(" %s\n", pw);
}

int main(int argc, char **argv)
{
    unsigned hours = 8, seed = 1, i, cp = 0;
    unsigned long tick, ticks, last_stage_tick = 0, last_stage_len = 0;

    for (i = 1; i + 1 < (unsigned)argc; i += 2) {
        if (!strcmp(argv[i], "-h")) hours = (unsigned)strtoul(argv[i + 1], NULL, 0);
        else if (!strcmp(argv[i], "-s")) seed = (unsigned)strtoul(argv[i + 1], NULL, 0);
    }

    world_init(&w, (uint16_t)seed);
    econ_new_run(&r, &w);
    ticks = (unsigned long)hours * 3600ul * SIM_HZ;

    printf("Greedy bot, seed %u, %u h. Speed/power levels per type: basic heavy poison seeking.\n", seed, hours);
    printf("  min  stage  stage(s)         cash  balls (b/h/p/s)       spd/pow per type                 basic dmg\n");
    for (tick = 1; tick <= ticks; tick++) {
        world_step(&w);
        if (tick % 10u == 0u) econ_collect(&r, &w);
        if (w.field.alive == 0u) {
            last_stage_len = tick - last_stage_tick;
            last_stage_tick = tick;
            econ_next_stage(&r, &w);
        }
        if (tick % SIM_HZ == 0u) autoplay_step(&r, &w, 32u);
        if (cp < sizeof(checkpoints_min) / sizeof(checkpoints_min[0])
            && tick == (unsigned long)checkpoints_min[cp] * 60ul * SIM_HZ) {
            /* report the length of the stage in progress if it's already longer */
            unsigned long cur = tick - last_stage_tick;
            print_row(checkpoints_min[cp], cur > last_stage_len ? cur : last_stage_len);
            cp++;
        }
    }
    printf("\nbricks destroyed %lu, diamonds %lu, checksum 0x%04X\n",
           (unsigned long)r.bricks_destroyed, (unsigned long)r.diamonds, econ_checksum(&r));
    return 0;
}
