/*
 * ballbreaker-bot - plays the game with the greedy autoplay, for tuning the
 * tables in src/core/economy.c and src/core/prestige.c.
 *
 *   ballbreaker-bot [-r runs] [-s seed] [-m max_minutes_per_run]
 *       Plays `runs` runs back to back from a fresh save. Prestiges when the
 *       PP earned per minute of the current run starts falling (a reasonable
 *       player's rule of thumb), then spends PP and diamonds and starts again.
 *       Goal: each run gets further, faster (design.md §1).
 *
 *   ballbreaker-bot -c [-h hours] [-s seed]
 *       Single first run from a fresh save (no prestige): the progression curve.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "autoplay.h"

static World w;
static Run r;
static Meta m;

/* economy fixed-point big number -> double, for the bot's statistics only */
static double fx(const BigNum *a)
{
    double v = (double)a->m;
    unsigned i;
    for (i = 0; i < a->e; i++) v *= 2.0;
    return v / 65536.0;
}

static double pp_at(uint16_t stage)
{
    BigNum p;
    prestige_points(stage, &p);
    return fx(&p);
}

static unsigned owned_total(void)
{
    uint8_t t;
    unsigned n = 0;
    for (t = 0; t < BALL_TYPES; t++) n += w.owned[t];
    return n;
}

/* one tick of play: sim, banking, stage changes, buying */
static void play_tick(unsigned long tick, unsigned long *stage_start, unsigned long *last_len)
{
    world_step(&w);
    if (tick % 10u == 0u) {
        econ_collect(&r, &w);
        meta_bank(&m, &r);
    }
    if (w.field.alive == 0u) {
        *last_len = tick - *stage_start;
        *stage_start = tick;
        econ_next_stage(&r, &w);
    }
    if (tick % SIM_HZ == 0u) autoplay_step(&r, &w, 32u);
}

static void curve(unsigned hours)
{
    static const unsigned cps[] = { 1, 2, 3, 5, 7, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 360, 480 };
    unsigned long tick, ticks = (unsigned long)hours * 3600ul * SIM_HZ, ss = 0, last = 0;
    unsigned cp = 0;
    uint8_t t;

    printf("First run from a fresh save (cap %u, Basic only). Speed/power levels: basic heavy poison seeking.\n",
           r.mods.ball_cap);
    printf("  min  stage  stage(s)         cash  balls    spd/pow per type                  PP if prestiged\n");
    for (tick = 1; tick <= ticks; tick++) {
        play_tick(tick, &ss, &last);
        if (cp < sizeof(cps) / sizeof(cps[0]) && tick == (unsigned long)cps[cp] * 60ul * SIM_HZ) {
            char cash[BN_FMT_LEN];
            unsigned long cur = tick - ss;
            econ_format(cash, &r.cash);
            printf("%5u  %5u  %8.1f  %11s  %5u    ", cps[cp], r.stage,
                   (double)(cur > last ? cur : last) / SIM_HZ, cash, owned_total());
            for (t = 0; t < BALL_TYPES; t++)
                printf("%3u/%-3u ", r.level[t][UPG_SPEED], r.level[t][UPG_POWER]);
            printf("  %.0f\n", pp_at(r.stage));
            cp++;
        }
    }
}

/*
 * Prestige rules (player models):
 *   stuck == 0 ("opt"): the theoretical best moment for PP = b^stage, which is
 *       when one stage takes ln(b) of the run so far (~9.5% for b = 1.1).
 *       Uses the mean of the last 3 stage times to smooth out noise.
 *   stuck > 0: prestige once a single stage takes longer than `stuck` seconds.
 */
static void runs(unsigned nruns, unsigned max_min, unsigned stuck)
{
    unsigned run;
    double total_min = 0;

    if (stuck) printf("%u runs from a fresh save. Prestige when a stage takes > %u s (min stage %u).\n",
                      nruns, stuck, PRESTIGE_MIN_STAGE);
    else printf("%u runs from a fresh save. Prestige at the PP-optimal point (stage time > 9.5%% of run).\n",
                nruns);
    printf("PU levels after spending: dmg cash head balls cap bulk; stars: basic heavy poison seeking\n\n");
    printf(" run    min  total h  stages      PP got  balls/cap  types  PU levels           stars        diamonds\n");
    for (run = 1; run <= nruns; run++) {
        unsigned long tick = 0, ss = 0, last = 0, max_ticks = (unsigned long)max_min * 60ul * SIM_HZ;
        unsigned long recent[3] = { 0, 0, 0 };
        unsigned nrecent = 0, prev_stage = r.stage;
        unsigned start_stage = r.stage, end_stage;
        double pp_got;
        char dia[BN_FMT_LEN];
        uint8_t i;

        for (;;) {
            tick++;
            play_tick(tick, &ss, &last);
            if (r.stage != prev_stage) {                 /* a stage just finished */
                recent[nrecent % 3u] = last;
                nrecent++;
                prev_stage = r.stage;
            }
            if (meta_can_prestige(&r)) {
                double cur = (double)(tick - ss);          /* stage in progress */
                if (stuck) {
                    if (cur > (double)stuck * SIM_HZ) break;
                } else if (nrecent >= 3u && tick >= 60ul * SIM_HZ && tick % SIM_HZ == 0u) {
                    double mean = (double)(recent[0] + recent[1] + recent[2]) / 3.0;
                    if (cur > mean) mean = cur;
                    if (mean > 0.0953 * (double)tick) break;  /* ln(1.1) */
                }
            }
            if (tick >= max_ticks && meta_can_prestige(&r)) break;
            if (tick >= 4 * max_ticks) break;   /* never reached the minimum stage: give up */
        }
        end_stage = r.stage;
        pp_got = pp_at(r.stage);
        total_min += (double)tick / SIM_HZ / 60.0;
        printf("%4u  %5.1f  %7.2f  %3u-%-3u  %9.0f  %4u/%-4u  %c%c%c%c  ",
               run, (double)tick / SIM_HZ / 60.0, total_min / 60.0, start_stage, end_stage,
               pp_got, owned_total(), r.mods.ball_cap,
               (m.unlocked & 1) ? 'B' : '-', (m.unlocked & 2) ? 'H' : '-',
               (m.unlocked & 4) ? 'P' : '-', (m.unlocked & 8) ? 'S' : '-');
        if (!meta_can_prestige(&r)) {
            printf("stuck below stage %u\n", PRESTIGE_MIN_STAGE);
            return;
        }
        (void)meta_end_run(&m, &r, &w);
        (void)autoplay_meta(&m);    /* shop between runs: everything applies to the next */
        meta_start_run(&m, &r, &w);
        for (i = 0; i < PU_COUNT; i++) printf("%-3u", m.level[i]);
        printf("  ");
        for (i = 0; i < BALL_TYPES; i++) printf("%-3u", m.stars[i]);
        econ_format(dia, &m.diamonds);
        printf("  %s\n", dia);
    }
}

int main(int argc, char **argv)
{
    unsigned hours = 2, seed = 1, nruns = 10, max_min = 120, stuck = 0, i;
    int curve_mode = 0;

    for (i = 1; i < (unsigned)argc; i++) {
        if (!strcmp(argv[i], "-c")) curve_mode = 1;
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-h")) hours = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-s")) seed = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-r")) nruns = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-m")) max_min = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-p")) stuck = (unsigned)strtoul(argv[++i], NULL, 0);
    }

    world_init(&w, (uint16_t)seed);
    meta_init(&m);
    meta_start_run(&m, &r, &w);
    if (curve_mode) curve(hours);
    else runs(nruns, max_min, stuck);
    printf("\nmeta checksum 0x%04X\n", meta_checksum(&m));
    return 0;
}
