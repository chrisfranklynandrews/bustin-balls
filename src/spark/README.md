# Bustin' Balls — Spark build

Spark front-end for the game, beside `src/sms/`. The shared core in
`../../src/core` builds unchanged (see `docs/design.md` §8, "Spark port"
for the banking arrangement and the port decisions: 24×24 field, no tile
balls, single-slot saves, no Spark-only additions in v1).

## Build

Needs the franklyn-spark checkout as a sibling of this repo
(`C:\Programming\franklyn-spark`) and MSYS2 make + SDCC 4.6.0 on PATH —
the same tools as the SMS build. From this directory, in an MSYS2 shell:

```sh
make        # builds dist/bustin-balls-spark.spk (+ .noi symbols, .lines)
make clean
```

`make spark` from the repo root does the same when the sibling checkout
is present (and prints a skip message when it is not). If the SDK lives
elsewhere, point `ROOT` at its `spark-sdk/` directory:
`make ROOT=/path/to/spark-sdk` (or set it in the environment).

## Step 1: core check (current state)

`src/c/main.c` is headless: it zeroes `_DATA` (Spark's crt0 does not
clear RAM — see `src/asm/bsszero.s`), runs the seeded boot path
(`world_init` → `meta_init` → `meta_start_run`), 1000 `world_step` ticks
and `econ_collect`, then a save pack → unpack → repack round trip, and
parks in the VBlank loop. Results are published in RAM globals (symbols
in `dist/*.noi`, readable in Spark.Sre's debugger):

| Global | Expected |
|---|---|
| `g_bb_check_rng_1` | `0x3930` (`core_checksum(1, 1000)`, golden) |
| `g_bb_check_rng_2` | `0xA9C0` (`core_checksum(12345, 5000)`, golden) |
| `g_bb_mul_test` / `g_bb_div_test` | `0x242D2080` / `0x006C6144` (`src/asm/sdcc32.s` self-tests) |
| `g_bb_mul_failures` / `g_bb_div_failures` | `0` / `0` (edge-case vector sets) |
| `g_bb_world_checksum` / `g_bb_econ_checksum` | `0x9AFD` / `0xFAF1` (goldens in `test_boot_golden`, `tests/test_sim.c` — same seeded sequence on PC/Z80) |
| `g_bb_world_golden_ok` / `g_bb_econ_golden_ok` | `1` / `1` |
| `g_bb_save_valid`, `g_bb_save_unpack_ok`, `g_bb_save_econ_match`, `g_bb_save_meta_match`, `g_bb_done` | all `1` |

`g_bb_done` flips to 1 when the seeded run finishes (about 26 frames in;
the compute before the first VBlank wait overruns the early frames,
which is fine — nothing is displayed yet).

Banks: bank 0 = bignum/economy/levels/field_build/seek/autoplay,
bank 1 = prestige/save, bank 2 = world_setup/level data, bank 3 (fixed) =
world/field/rng/core + this front-end. Per-frame code stays fixed-bank,
as on SMS. `make lint` (tools/check-spark-banks.sh) ties these pragmas
to the SMS bank lists in the root Makefile.

Two constraints to know:

- **Bank 0 headroom.** `autoplay.c` (the debug bot, excluded from SMS
  release builds) is linked here because the SDK template compiles every
  `.c` in `C_SOURCE_DIRS`; it is unused by this front-end. Bank 0 was
  14,981 of 16,384 bytes at step 1 (about 1.4 KB free) — watch it before
  adding bank-0 code, or teach the template to exclude files.
- **Forbidden 32-bit operators.** Only `__mullong`/`__divulong` are
  replaced (`src/asm/sdcc32.s`). A `uint32_t %`, or signed 32-bit
  division/modulo, in code linked into this build pulls the matching
  SDCC helper from `_HOME` — which Spark cannot run. The build then
  fails loudly in `spark-bank-image.mjs`; add a replacement helper to
  `sdcc32.s` rather than working around it.

## Step 2: field and balls (current state)

The game now plays: after the boot checks, `gfx_init()` uploads the
palettes (SMS colours mapped to banks 0/1), a black gradient backdrop,
the packed brick/flash/debris/diamond tiles and the ball sprites
(`src/c/tile_data_packed.c`, generated from `src/sms/tile_data.c` by
`node tools/convert_spark_tiles.mjs` — rerun it after any `tilec.c`
change), and a new game starts at stage 1. Each frame: VBlank →
`gfx_draw_dirty()` (2-row sweep after a stage load, otherwise ≤8 dirty
bricks with hit-flash/debris effects) → `gfx_draw_balls()` (sprite DMA)
→ `simulate()` (5 ticks in 6 frames, `econ_collect` 5×/s, stage advance
on clear). Drawing precedes the simulation so every VRAM write lands in
the VBlank window (the display trails the sim by one frame).

Headless checks (in addition to the boot table above): `g_bb_stage`
reaches 2 (stage 1 clears), `g_bb_alive`/`g_bb_ticks` advance, and the
runner's dropped-VRAM-write count stays 0. Measured at 1 ball: CPU
~8% of a frame, VRAM work ≤47% into VBlank. No input yet (the HUD/shop
and pause menu are step 3); sound and saves are steps 4–5.
