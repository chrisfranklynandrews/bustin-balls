/*
 * bustinballs-levels - level balance (design.md section 3 "Levels").
 *
 *   bustinballs-levels [-o level_balance.c] [-n seeds] [-q]
 *
 * Hand-made levels differ a lot: one pays a quarter of another, one clears
 * in a third of the time of another. For every hand-made level this finds
 * an HP scale and a pay scale relative to the procedural layout (the one
 * the economy is tuned on):
 *   1. HP scale: brick HP is multiplied until fixed loadouts clear the
 *      level in about the procedural layout's time (geometric mean over the
 *      loadouts). Clamped to 1/4..4; a level that a few one-hit balls take
 *      long to search through can't be fixed by HP and keeps some of its
 *      length.
 *   2. Pay scale: pay is multiplied so the level pays what the procedural
 *      layout pays per second of clearing, whatever time is left over.
 * Then every stage pays about the same per second, and no layout passes for
 * the wall. With -o it writes the table level_balance() reads (make does
 * this whenever the levels or the core change); it always prints a report.
 *
 * Pay and HP in the report are in stage 1 units (economy.c reward0/hp0,
 * cash bricks x5). Loadouts go from a few balls that kill a large brick in
 * one hit (search bound) to many balls that need dozens of hits (HP bound).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "world.h"
#include "levels.h"
#include "level_data.h"
#include "level_balance.h"
#include "field_build.h"
#include "economy.h"

/* The tool measures levels unscaled, and the table it writes isn't linked
   in (the Makefile leaves level_balance.o out). */
void level_balance(uint8_t lv, uint16_t *hp, uint16_t *pay) BB_BANKED
{
    (void)lv;
    *hp = LEVEL_SCALE_ONE;
    *pay = LEVEL_SCALE_ONE;
}

static World w;

typedef struct {
    const char *name;
    uint16_t owned[BALL_TYPES];
    uint16_t hits_large;          /* Basic hits to kill a large brick at HP scale 1 */
} Loadout;

static const Loadout loadouts[] = {
    { "3 basic, 1 hit",     { 3, 0, 0, 0 },       1 },
    { "30 basic, 1 hit",    { 30, 0, 0, 0 },      1 },
    { "12 basic, 2 hits",   { 12, 0, 0, 0 },      2 },
    { "40/4/4/4, 8 hits",   { 40, 4, 4, 4 },      8 },
    { "120/20/10/10, 40",   { 120, 20, 10, 10 }, 40 },
};
#define NLOAD (sizeof loadouts / sizeof loadouts[0])

#define HP_SCALE_MIN 0.25
#define HP_SCALE_MAX 4.0
#define PAY_SCALE_MIN (1.0 / 16.0)
#define PAY_SCALE_MAX 15.99

static unsigned seeds = 8;
static uint8_t nlevels;       /* hand-made; index nlevels is the procedural layout */

static void build(uint8_t lv)
{
    if (lv < nlevels) level_data_build(&w.field, lv);
    else level_load_test(&w.field, 0);
}

/* mean seconds to clear layout lv with loadout L, bricks at HP x hp_scale */
static double clear_time(uint8_t lv, const Loadout *L, double hp_scale)
{
    static const unsigned size_mult[BRICK_SIZES] = { 1, 2, 4 };   /* hp0 ratios */
    unsigned long i, max = 4ul * 3600ul * SIM_HZ;
    double sum = 0;
    unsigned k;
    uint8_t t, s;

    for (k = 0; k < seeds; k++) {
        world_init(&w, (uint16_t)(1u + k));
        build(lv);
        world_new_stage(&w);
        for (t = 0; t < BALL_TYPES; t++) {
            world_set_speed(&w, t, econ_speed_for(t, 4u));
            for (s = 0; s < BRICK_SIZES; s++) {
                double u = (double)HP_FULL / ((double)L->hits_large * size_mult[s] * hp_scale);
                if (t == BALL_HEAVY) u *= 3.0;
                if (u > HP_FULL) u = HP_FULL;
                if (u < 1.0) u = 1.0;
                world_set_damage(&w, t, s, (uint16_t)(u + 0.5));
            }
            world_set_owned(&w, t, L->owned[t]);
        }
        for (i = 0; i < max && w.field.alive; i++) world_step(&w);
        sum += (double)i / SIM_HZ;
    }
    return sum / seeds;
}

static double base_t[NLOAD];

/* log of the geometric mean time ratio to the procedural layout; t[] gets
   the times */
static double log_ratio(uint8_t lv, double hp_scale, double t[NLOAD])
{
    double acc = 0;
    unsigned k;
    for (k = 0; k < NLOAD; k++) {
        t[k] = clear_time(lv, &loadouts[k], hp_scale);
        acc += log(t[k] / base_t[k]);
    }
    return acc / NLOAD;
}

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

/* stage 1 pay and HP of layout lv */
static void weights(uint8_t lv, double *pay, double *hp, unsigned *dia)
{
    static const unsigned hp0[BRICK_SIZES] = { 4, 8, 16 }, rw0[BRICK_SIZES] = { 1, 2, 5 };
    uint8_t b;

    build(lv);
    *pay = 0; *hp = 0; *dia = 0;
    for (b = 0; b < w.field.count; b++) {
        uint8_t info = w.field.bricks[b].info, s = info & BI_SIZE_MASK;
        *pay += rw0[s] * ((info & BI_CASH) ? 5.0 : 1.0);
        *hp += hp0[s];
        if (info & BI_DIAMOND) (*dia)++;
    }
}

static uint16_t q12(double v) { return (uint16_t)(v * LEVEL_SCALE_ONE + 0.5); }

int main(int argc, char **argv)
{
    static uint16_t hp_q[255], pay_q[255];
    const char *out_path = NULL;
    double base_pay, base_hp, t[NLOAD], t0[NLOAD];
    unsigned i, k, base_dia, quiet = 0;
    uint8_t lv;

    for (i = 1; i < (unsigned)argc; i++) {
        if (!strcmp(argv[i], "-q")) quiet = 1;
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-o")) out_path = argv[++i];
        else if (i + 1 < (unsigned)argc && !strcmp(argv[i], "-n")) seeds = (unsigned)strtoul(argv[++i], NULL, 0);
    }
    if (seeds == 0) seeds = 1;
    nlevels = level_data_count();

    weights(nlevels, &base_pay, &base_hp, &base_dia);
    for (k = 0; k < NLOAD; k++) base_t[k] = clear_time(nlevels, &loadouts[k], 1.0);

    if (!quiet) {
        printf("Level balance vs the procedural layout P (%u seeds). Time x = clear time / P's,\n"
               "before -> after the HP scale. pay/s = pay per second / P's, after both scales.\n\n", seeds);
        printf("%-4s %6s %5s %5s %3s %6s %6s ", "lv", "bricks", "pay", "hp", "dia", "hp x", "pay x");
        for (k = 0; k < NLOAD; k++) printf("| %-17s ", loadouts[k].name);
        printf("| pay/s\n");
        printf("%-4s %6u %5.0f %5.0f %3u %6.2f %6.2f ", "P", w.field.count, base_pay, base_hp, base_dia, 1.0, 1.0);
        for (k = 0; k < NLOAD; k++) printf("| %6.1f s          ", base_t[k]);
        printf("| 1.00\n");
    }

    for (lv = 0; lv < nlevels; lv++) {
        double pay, hp, x = 0, f, x_prev = 0, f_prev, best_x, best_f, scale, pay_scale;
        unsigned dia, it;

        weights(lv, &pay, &hp, &dia);
        f = log_ratio(lv, 1.0, t0);
        best_x = 0; best_f = f;
        f_prev = f;
        /* secant search on log(time ratio) against log(HP scale) */
        for (it = 0; it < 8 && fabs(f) > 0.02; it++) {
            double slope = 0.7, nx;
            if (it > 0 && fabs(x - x_prev) > 1e-6) {
                slope = (f - f_prev) / (x - x_prev);
                if (slope < 0.1) slope = 0.1;
            }
            nx = clampd(x - f / slope, log(HP_SCALE_MIN), log(HP_SCALE_MAX));
            if (fabs(nx - x) < 1e-4) break;           /* pinned at a clamp */
            x_prev = x; f_prev = f;
            x = nx;
            f = log_ratio(lv, exp(x), t);
            if (fabs(f) < fabs(best_f)) { best_f = f; best_x = x; }
        }
        scale = exp(best_x);
        hp_q[lv] = q12(scale);
        scale = (double)hp_q[lv] / LEVEL_SCALE_ONE;   /* measure what the game uses */
        best_f = log_ratio(lv, scale, t);
        /* pay so pay per second matches P: P's pay times the time ratio left */
        pay_scale = clampd(base_pay / pay * exp(best_f), PAY_SCALE_MIN, PAY_SCALE_MAX);
        pay_q[lv] = q12(pay_scale);
        if (!quiet) {
            printf("%-4u %6u %5.0f %5.0f %3u %6.2f %6.2f ", lv + 1u, w.field.count, pay, hp, dia,
                   scale, (double)pay_q[lv] / LEVEL_SCALE_ONE);
            for (k = 0; k < NLOAD; k++) printf("| %4.2f -> %4.2f      ", t0[k] / base_t[k], t[k] / base_t[k]);
            printf("| %.2f\n", pay * pay_q[lv] / LEVEL_SCALE_ONE / base_pay / exp(best_f));
        }
    }

    if (out_path) {
        char tmp[512];
        FILE *out;
        snprintf(tmp, sizeof tmp, "%s.tmp", out_path);
        if (!(out = fopen(tmp, "wb"))) { fprintf(stderr, "%s: can't write\n", tmp); return 1; }
        fprintf(out, "/* Generated by src/pc/levels_main.c (make, `make pc-levels` for the report).\n"
                     "   Do not edit: see level_balance.h. Per hand-made level: HP scale, pay scale\n"
                     "   (Q4.12, %u = x1), measured against the procedural layout. */\n"
                     "#ifdef BB_SPARK_BANKED\n"
                      "#pragma codeseg BANK2\n"
                      "#pragma constseg BANK2\n"
                      "#endif\n"
                      "#include \"level_balance.h\"\n\n", LEVEL_SCALE_ONE);
        fprintf(out, "static const uint16_t scale[%u][2] = {\n", nlevels ? nlevels : 1u);
        for (lv = 0; lv < nlevels; lv++) fprintf(out, "    { %5uu, %5uu },   /* level %u */\n", hp_q[lv], pay_q[lv], lv + 1u);
        if (!nlevels) fprintf(out, "    { %uu, %uu },\n", LEVEL_SCALE_ONE, LEVEL_SCALE_ONE);
        fprintf(out, "};\n\n"
                     "void level_balance(uint8_t lv, uint16_t *hp, uint16_t *pay) BB_BANKED\n"
                     "{\n"
                     "    if (lv >= %uu) {\n"
                     "        *hp = LEVEL_SCALE_ONE;\n"
                     "        *pay = LEVEL_SCALE_ONE;\n"
                     "        return;\n"
                     "    }\n"
                     "    *hp = scale[lv][0];\n"
                     "    *pay = scale[lv][1];\n"
                     "}\n", nlevels);
        if (fclose(out) != 0) { fprintf(stderr, "%s: write failed\n", tmp); return 1; }
        remove(out_path);
        if (rename(tmp, out_path) != 0) { fprintf(stderr, "%s: can't rename\n", out_path); return 1; }
    }
    return 0;
}
