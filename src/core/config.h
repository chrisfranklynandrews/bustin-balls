/*
 * config.h - compile-time sizes for the shared core.
 * Units: positions are fixed point with 256 units per grid cell (8.8),
 * so a position's high byte is its cell index.
 */
#ifndef BB_CONFIG_H
#define BB_CONFIG_H

/* Playfield in logical cells. 32x20 = 256x160 px on SMS with a bottom HUD.
   (HUD position is still an open decision, see docs/design.md.) */
#define GRID_W 32u
#define GRID_H 20u

#define CELL_UNITS   256
#define FIELD_W_UNITS ((int16_t)(GRID_W * CELL_UNITS))
#define FIELD_H_UNITS ((int16_t)(GRID_H * CELL_UNITS))

/* Ball radius: 4x4 px ball on an 8 px cell = half a cell wide. */
#define BALL_R 64

/* Simulation ticks per second (both PAL and NTSC; NTSC skips 1 tick in 6 frames). */
#define SIM_HZ 50u

#define MAX_BRICKS 255u   /* brick index is a uint8_t; 0xFF means "no brick" */
/* Real (visible, simulated) ball pool. 12 on SMS: 17 real balls fill an NTSC
   frame with drawing (Phase 2), and hidden hits need room too at high ball
   counts (Phase 3). Owned balls beyond the pool become hidden hits.
   The PC calibration tool builds with -DMAX_BALLS=255 to simulate everything. */
#ifndef MAX_BALLS
#define MAX_BALLS  12u
#endif

/* Speeds are units per tick and must stay below one cell per tick per axis
   so collision can't skip a cell: max speed 255 * 116/128 = 231 < 256. */

#endif
